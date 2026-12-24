#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0
"""
Audit of the driver's deferred-execution objects against its teardown.

Every timer, work, delayed work, tasklet and NAPI context the driver sets up
lives in memory the driver frees (the adapter, its HAL data, the station pool,
the device object, the module). One that is still pending when that memory
goes runs in freed memory, after the module text may be gone too. This audit
finds every setup site in core/, hal/ (phydm included), os_dep/ and include/
and requires a stop:

  timer   a _shutdown_timer() of the same member path in the call tree of the
          final teardown (rtw_shutdown_all_timer(), rtw_stainfo_shutdown_all());
          for phydm's timers that, or an odm_cancel_timer() in the call tree of
          odm_cancel_all_timers() when the final teardown reaches it; for a
          module global, a _shutdown_timer() reached from module exit
          (rtw_drv_halt()); for an object with its own lifetime (OWN_LIFETIME),
          a synchronous cancel on the disconnect path;
  work, delayed work, tasklet, NAPI
          a synchronous stop of the same member path (cancel_work_sync,
          cancel_delayed_work_sync, tasklet_kill, napi_disable plus
          netif_napi_del) in a function the USB disconnect reaches
          (rtw_dev_remove(), the rmmod path, through netdev unregister's
          ndo_stop and cfg80211 leave ops).

An interface stop is not a teardown: suspend, power save and ndo_stop cancel
the transfers and the same URBs are used again afterwards. There the audit
requires the order: _rtw_write_port_cancel() sets DF_TX_BIT first, and
usb_write_port_cancel() waits out the xmit tasklet before it kills the
bulk-out URBs, so a run that tested RTW_CANNOT_TX before the stop cannot
submit a transfer after the kill.

It also requires that the disconnect reaches rtw_free_drv_sw() and the final
teardown, that rtw_free_drv_sw() calls rtw_shutdown_all_timer() before it frees
anything, that _rtw_free_sta_priv() shuts the stations down before the pool
goes, that a station's timers and works are set up once with the pool
(_rtw_init_sta_priv()), never again at an allocation, and kept out of the
allocation's memset (rtw_stainfo_zero()), and that every stop's #if guards are
implied by its setup's: a stop compiled out where its setup is compiled in is a
failure.

The same for a station entry's spinlocks, which a late holder of the entry may
hold while it is handed out again: every lock rtw_stainfo_setup_deferred() sets
up is kept out of the allocation's memset under the same expression, and
nothing reached from rtw_alloc_stainfo() sets up a lock or a queue (which has
one).

The group entry is zeroed a second way: started over in place
(rtw_bcmc_sta_restart(), rtw_stainfo_zero_in_place()), with its timers
possibly armed and its locks possibly held. Every zeroing function reached
from rtw_alloc_stainfo() or from rtw_bcmc_sta_restart() is held to the same:
each timer, work and lock above is on what it keeps (its own KEEP() lines,
and the list of rtw_stainfo_keep() when the count it hands rtw_zero_keep()
comes from there), nothing reached from the restart sets one up again, and no
reuse zeroes a kept member by hand.

A spinlock has no size on a kernel built for one CPU, and then has the offset
of the member after it. Each zeroing function therefore leaves the zeroing to
rtw_zero_keep() (include/rtw_zero_keep.h, tested in tools/sta-info-test), which
takes such a list, and does no memset of its own.

Matching is by member path, resolved through the declared types: the setup
&pmlmepriv->assoc_timer and the stop &padapter->mlmepriv.assoc_timer are both
mlme_priv.assoc_timer. A path the audit cannot resolve is a failure.

Limits: the call graph is textual (function pointers through member
assignments, the kernel's calls through KERNEL_CALLS); #if guards on call
sites and macros defined from other macros are not followed; the tree is taken
as a USB driver (other_bus()); works, tasklets and NAPI are checked for a stop
on the disconnect path, not for its order against the frees.

  audit.py [tree]            list every object and its stop; exit 1 on a gap
  audit.py --selftest [tree] the negative tests: each mutation must fail, for its reason
"""
import bisect
import os
import re
import shutil
import subprocess
import sys
import tempfile

FINAL = ('rtw_shutdown_all_timer', 'rtw_stainfo_shutdown_all')
ROOT = 'rtw_dev_remove'
# frees that the final timer shutdown must come before, in rtw_free_drv_sw()
FREES = ('free_mlme_ext_priv', 'rtw_free_cmd_priv', 'rtw_free_evt_priv', 'rtw_free_mlme_priv',
         '_rtw_free_xmit_priv', '_rtw_free_sta_priv', '_rtw_free_recv_priv', 'rtw_free_pwrctrl_priv',
         'rtw_hal_free_data')

# accessor macros: name -> the type they return a pointer to
ACCESSORS = {
    'adapter_to_dvobj': 'dvobj_priv', 'adapter_to_pwrctl': 'pwrctrl_priv', 'dvobj_to_pwrctl': 'pwrctrl_priv',
    'adapter_to_rfctl': 'rf_ctl_t', 'dvobj_to_rfctl': 'rf_ctl_t', 'GET_HAL_DATA': 'hal_com_data',
    'GET_BEAMFORM_INFO': 'beamforming_info', 'adapter_to_led': 'led_priv', 'GET_PDM_ODM': 'dm_struct',
    'adapter_wdev_data': 'rtw_wdev_priv', 'GET_PRIMARY_ADAPTER': '_ADAPTER',
    'dvobj_get_primary_adapter': '_ADAPTER', 'adapter_to_macidctl': 'macid_ctl_t',
}

# setup primitives: name -> (kind, index of the object argument)
SETUPS = {
    'rtw_init_timer': ('timer', 0), '_init_timer': ('timer', 0), 'timer_setup': ('timer', 0),
    'init_timer': ('timer', 0), 'odm_initialize_timer': ('timer', 1),
    '_init_workitem': ('work', 0), 'INIT_WORK': ('work', 0), 'INIT_DELAYED_WORK': ('dwork', 0),
    'wiphy_work_init': ('work', 0), 'tasklet_init': ('tasklet', 0), 'tasklet_setup': ('tasklet', 0),
    'netif_napi_add': ('napi', 1), 'netif_napi_add_weight': ('napi', 1),
}
# functions and macros that ARE the primitives (their bodies are not setup sites)
WRAPPERS = {'rtw_init_timer', '_init_timer', 'odm_initialize_timer', '_init_workitem', 'odm_schedule_work_item',
            'odm_initialize_work_item', '_shutdown_timer', '_cancel_timer', '_cancel_timer_ex',
            '_cancel_workitem_sync', 'odm_cancel_timer', 'odm_release_timer', 'odm_set_timer'}
# synchronous stops per kind: name -> index of the object argument
STOPS = {
    'timer': {'_shutdown_timer': 0},
    'work': {'_cancel_workitem_sync': 0, 'cancel_work_sync': 0, 'wiphy_work_cancel': 1, 'flush_work': 0},
    'dwork': {'cancel_delayed_work_sync': 0},
    'tasklet': {'tasklet_kill': 0},
    'napi': {'napi_disable': 0},
}
PHYDM_CANCEL = ('odm_cancel_timer', 1)
# calls made by the kernel on the driver's behalf: caller -> member names whose assigned functions it runs
LEAVE_OPS = ('ndo_stop', 'disconnect', 'stop_ap', 'leave_mesh', 'leave_ibss')
KERNEL_CALLS = {'unregister_netdev': LEAVE_OPS, 'unregister_netdevice': LEAVE_OPS}
# module exit: the stop of module-global objects
MODULE_EXIT = 'rtw_drv_halt'
# the tree is a USB driver: definitions under another bus's #if (other_bus()) are not this build's
# objects that are not in the adapter, the HAL data, the station pool or the device object: allocated and freed
# on their own, so their stop belongs to their own free (any synchronous stop on the disconnect path)
OWN_LIFETIME = {
    ('timer', 'rtw_mesh_path.timer'): 'a mesh path is freed on its own (rtw_mesh_pathtbl.c)',
}
CANCELS = {'_cancel_timer_ex', '_shutdown_timer', 'del_timer_sync', 'timer_delete_sync'}
KEYWORDS = {'if', 'for', 'while', 'switch', 'return', 'sizeof', 'defined', 'do', 'else', 'case', 'typeof',
            '__builtin_offsetof', 'offsetof', 'container_of', 'LIST_CONTAINOR'}

SRC_DIRS = ('core', 'hal', 'os_dep', 'include')
SKIP_FILES = ('osdep_service_bsd.h', 'osdep_service_xp.h', 'osdep_service_ce.h')


def other_bus(atom):
    """An #if atom that holds only for another bus than USB."""
    if atom == '!CONFIG_USB_HCI':
        return True
    if atom.startswith('!'):
        return False
    names = re.findall(r'CONFIG_\w+?_HCI\b', atom)
    return bool(names) and 'CONFIG_USB_HCI' not in names


_BRACES = re.compile(r'[;{}]')
_FUNC = re.compile(r'^[A-Za-z_][^;{}#=]*?\(?\s*\b(\w+)\s*\)?\s*\(([^;{}]*)\)\s*\{', re.M)


_BLANK = re.compile(r'[^\n]')
_TOKEN = re.compile(r'/\*.*?(?:\*/|\Z)|//[^\n]*|(["\'])((?:\\.|(?!\1)[^\\])*)(?:\1|\Z)', re.S)


def strip_comments(text):
    """Comments and string contents blanked, line structure kept."""
    def repl(m):
        if m.group(1):
            return m.group(1) + _BLANK.sub(' ', m.group(2)) + m.group(1)
        return _BLANK.sub(' ', m.group(0))
    return _TOKEN.sub(repl, text)


def norm_cond(c):
    c = re.sub(r'\s+', ' ', c).strip()
    c = re.sub(r'^\((.*)\)$', r'\1', c) if c.count('(') == 1 else c
    return c


def cond_atoms(expr):
    """Top-level && terms of a #if expression, each normalized to X / !X / (expr)."""
    expr = norm_cond(expr)
    parts, depth, cur = [], 0, ''
    i = 0
    while i < len(expr):
        ch = expr[i]
        depth += ch == '('
        depth -= ch == ')'
        if depth == 0 and expr.startswith('&&', i):
            parts.append(cur)
            cur = ''
            i += 2
            continue
        cur += ch
        i += 1
    parts.append(cur)
    atoms = []
    for p in parts:
        p = p.strip()
        m = re.fullmatch(r'(!?)\s*defined\s*\(?\s*(\w+)\s*\)?', p)
        if m:
            atoms.append(m.group(1) + m.group(2))
        elif re.fullmatch(r'\w+', p):
            atoms.append(p)
        else:
            atoms.append('(' + norm_cond(p) + ')')
    return atoms


def negate(atoms):
    if len(atoms) == 1 and re.fullmatch(r'!?\w+', atoms[0]):
        a = atoms[0]
        return [a[1:] if a.startswith('!') else '!' + a]
    return ['!(' + ' && '.join(atoms) + ')']


def guard_lines(text):
    """Per line, the list of #if atoms in force (include guards dropped)."""
    lines = text.split('\n')
    stack = []          # frames: [atoms in force for this branch, atoms of earlier branches]
    out = []
    i = 0
    while i < len(lines):
        line = lines[i]
        full = line
        while full.endswith('\\') and i + 1 < len(lines):
            i += 1
            full = full[:-1] + ' ' + lines[i]
            out.append(None)
        m = re.match(r'\s*#\s*(if|ifdef|ifndef|elif|else|endif)\b(.*)', full)
        if m:
            d, rest = m.group(1), m.group(2).strip()
            if d == 'ifdef':
                stack.append([[rest.split()[0]], [[rest.split()[0]]]])
            elif d == 'ifndef':
                a = rest.split()[0]
                inc_guard = re.fullmatch(r'_*\w*_H_*\w*', a) and a.upper() == a and a.endswith(('_H', '_H_', '_H__'))
                stack.append([[] if inc_guard else ['!' + a], [['!' + a]]])
            elif d == 'if':
                at = cond_atoms(rest)
                stack.append([at, [at]])
            elif d == 'elif' and stack:
                at = cond_atoms(rest)
                prev = [x for a in stack[-1][1] for x in negate(a)]
                stack[-1] = [prev + at, stack[-1][1] + [at]]
            elif d == 'else' and stack:
                stack[-1] = [[x for a in stack[-1][1] for x in negate(a)], stack[-1][1]]
            elif d == 'endif' and stack:
                stack.pop()
        out.append([a for f in stack for a in f[0]])
        i += 1
    # continuation lines carry the guards of the line they belong to
    last = []
    for k, g in enumerate(out):
        if g is None:
            out[k] = last
        else:
            last = g
    return out


class Tree:
    def __init__(self, root):
        self.root = root
        self.files = {}         # rel path -> stripped text
        self.guards = {}        # rel path -> per-line atoms
        self.funcs = {}         # name -> list of (file, start line, end line, body text)
        self.macros = {}        # name -> (file, line, body)
        self.members = {}       # struct -> {member: type}
        self.typedefs = {}      # alias -> struct
        self.assigned = {}      # member -> set of functions assigned to it
        self.file_atoms = {}    # rel path -> atoms the Makefile builds it under
        self.load()

    def load(self):
        for d in SRC_DIRS:
            for dp, _, fns in os.walk(os.path.join(self.root, d)):
                for fn in fns:
                    if not fn.endswith(('.c', '.h')) or fn in SKIP_FILES:
                        continue
                    p = os.path.join(dp, fn)
                    rel = os.path.relpath(p, self.root)
                    with open(p, errors='replace') as f:
                        t = strip_comments(f.read())
                    self.files[rel] = t
                    self.guards[rel] = guard_lines(t)
        mk = os.path.join(self.root, 'Makefile')
        if os.path.exists(mk):
            for m in re.finditer(r'^\$\(MODULE_NAME\)-\$\((CONFIG_\w+)\)\s*\+=\s*([\w/]+)\.o', open(mk).read(), re.M):
                self.file_atoms[m.group(2) + '.c'] = [m.group(1)]
        for rel, t in self.files.items():
            self.parse_types(self.this_bus(rel, t))
            self.parse_funcs(rel, t)
            self.parse_macros(rel, t)
        for rel, t in self.files.items():
            for m in re.finditer(r'(?:\.|->)\s*(\w+)\s*=\s*&?\s*\(?\s*(\w+)\s*\)?\s*[;,]', t):
                if m.group(2) in self.funcs:
                    self.assigned.setdefault(m.group(1), set()).add(m.group(2))

    def this_bus(self, rel, t):
        """t with the lines under another bus's #if blanked."""
        lines = t.split('\n')
        g = self.guards[rel]
        return '\n'.join('' if k < len(g) and any(other_bus(a) for a in g[k]) else ln
                         for k, ln in enumerate(lines))

    def parse_types(self, t):
        for m in re.finditer(r'typedef\s+struct\s+(\w+)\s+([\w\s,*]+);', t):
            for alias in m.group(2).split(','):
                self.typedefs[alias.strip().lstrip('*').strip()] = m.group(1)
        for m in re.finditer(r'typedef\s+(?:struct|union)\s+(\w+)?\s*\{', t):
            body, end = self.block(t, m.end() - 1)
            tail = re.match(r'\s*([\w\s,*]+);', t[end:])
            name = m.group(1) or (tail.group(1).split(',')[0].strip() if tail else None)
            if name:
                self.add_members(name, body)
                if tail:
                    for alias in tail.group(1).split(','):
                        self.typedefs[alias.strip().lstrip('*').strip()] = name
        for m in re.finditer(r'(?<!typedef )\b(?:struct|union)\s+(\w+)\s*\{', t):
            body, _ = self.block(t, m.end() - 1)
            self.add_members(m.group(1), body)
        for m in re.finditer(r'typedef\s+(?:struct\s+)?(\w+)\s+(\w+)\s*;', t):
            self.typedefs.setdefault(m.group(2), m.group(1))
        for m in re.finditer(r'#define\s+(\w+)\s+(?:struct\s+)?(\w+)\s*$', t, re.M):
            self.typedefs.setdefault(m.group(1), m.group(2))

    @staticmethod
    def block(t, open_idx):
        depth, i = 0, open_idx
        while i < len(t):
            depth += t[i] == '{'
            depth -= t[i] == '}'
            if depth == 0:
                return t[open_idx + 1:i], i + 1
            i += 1
        return t[open_idx + 1:], len(t)

    def add_members(self, sname, body):
        mem = self.members.setdefault(sname, {})
        flat = re.sub(r'\{[^{}]*\}', ';', body)
        for decl in flat.split(';'):
            decl = re.sub(r'#.*', '', decl).strip()
            m = re.match(r'(?:const\s+|volatile\s+)*(?:struct\s+|union\s+|enum\s+)?(\w+)[\s*]+(\w+)\s*(\[[^\]]*\])*\s*$',
                         decl.replace('\n', ' '))
            if m:
                mem[m.group(2)] = m.group(1)

    def parse_funcs(self, rel, t):
        # A definition has no ";", "{" or "}" between its start and its "{": every "{" is
        # looked at with the text since the last of the three, so the pattern never scans a
        # run of text that cannot hold one (an X-macro table took ten seconds that way).
        nl = [m.start() for m in re.finditer(r'\n', t)]
        seg = 0
        for b in _BRACES.finditer(t):
            p = b.start()
            if t[p] == '{':
                m = _FUNC.search(t, seg, p + 1)
                name = m.group(1) if m else None
                if m and name not in KEYWORDS:
                    body, end = self.block(t, m.end() - 1)
                    sl = bisect.bisect_left(nl, m.start()) + 1
                    el = bisect.bisect_left(nl, end) + 1
                    self.funcs.setdefault(name, []).append((rel, sl, el, t[m.start():end]))
            seg = p + 1

    def parse_macros(self, rel, t):
        for m in re.finditer(r'^\s*#\s*define\s+(\w+)\(([^)]*)\)((?:[^\n]*\\\n)*[^\n]*)', t, re.M):
            sl = t.count('\n', 0, m.start()) + 1
            self.macros[m.group(1)] = (rel, sl, m.group(3))

    def atoms(self, rel, line):
        g = self.guards[rel][line - 1] if line - 1 < len(self.guards[rel]) else []
        return set(g) | set(self.file_atoms.get(rel, []))

    # ---- call graph
    def callees(self, name):
        out = set()
        for (_, _, _, body) in self.funcs.get(name, []):
            hdr_end = body.find('{')
            b = body[hdr_end:]
            for m in re.finditer(r'(?:(\.|->)\s*)?\b(\w+)\s*\(', b):
                n = m.group(2)
                if n in KEYWORDS:
                    continue
                if m.group(1):
                    out |= self.assigned.get(n, set())
                    continue
                if n in self.funcs or n in self.macros:
                    out.add(n)
                else:
                    fp = re.search(r'\b' + re.escape(n) + r'\s*=\s*[^;]*?(?:\.|->)\s*(\w+)\s*;', b)
                    if fp:
                        out |= self.assigned.get(fp.group(1), set())
                for mem in KERNEL_CALLS.get(n, ()):
                    out |= self.assigned.get(mem, set())
        if name in self.macros:
            for m in re.finditer(r'(?:(\.|->)\s*)?\b(\w+)\s*\(', self.macros[name][2]):
                n = m.group(2)
                if m.group(1):
                    out |= self.assigned.get(n, set())
                elif n in self.funcs or n in self.macros:
                    out.add(n)
        out.discard(name)
        return out

    def reach(self, start):
        seen, todo = {start}, [start]
        while todo:
            for c in self.callees(todo.pop()):
                if c not in seen:
                    seen.add(c)
                    todo.append(c)
        return seen

    # ---- member paths
    def resolve_type(self, ty):
        seen = set()
        while ty in self.typedefs and ty not in seen and ty not in self.members:
            seen.add(ty)
            ty = self.typedefs[ty]
        return ty

    def var_type(self, var, ctx):
        """Type of var as declared in ctx (a function's text) or globally."""
        pat = r'(?:struct\s+|union\s+)?(\w+)\s*\*?\s*\b' + re.escape(var) + r'\b\s*(?:=|;|,|\)|\[)'
        for m in re.finditer(pat, ctx):
            ty = m.group(1)
            if ty in ('return', 'if', 'else', 'sizeof', var):
                continue
            return self.resolve_type(ty)
        for t in self.files.values():
            m = re.search(r'^\s*(?:static\s+)?(?:struct\s+)?(\w+)\s+' + re.escape(var) + r'\s*[;=]', t, re.M)
            if m:
                return 'global'
        return None

    def member_path(self, expr, ctx):
        """'type.field' for an object expression such as &(pmlmepriv->assoc_timer)."""
        e = re.sub(r'\s+', '', expr)
        e = re.sub(r'^\(\w+\*?\)', '', e)       # a cast
        while e.startswith('&') or (e.startswith('(') and e.endswith(')')):
            e = e[1:] if e.startswith('&') else e[1:-1]
        e = re.sub(r'\[[^\]]*\]', '', e)
        m = re.match(r'(\w+)\(([^()]*(?:\([^()]*\))*[^()]*)\)((?:->|\.)\w+(?:(?:->|\.)\w+)*)$', e)
        if m:   # accessor(x)->a.b
            ty = ACCESSORS.get(m.group(1))
            if not ty:
                return None, 'unknown accessor %s()' % m.group(1)
            chain = re.split(r'->|\.', m.group(3))[1:]
        else:
            parts = re.split(r'->|\.', e)
            if len(parts) == 1:
                if not re.fullmatch(r'\w+', parts[0]):
                    return None, 'cannot parse ' + expr
                init = re.search(r'\b' + re.escape(parts[0]) + r'\s*=\s*(&[^;]+);', ctx)
                if init:
                    return self.member_path(init.group(1), ctx)
                return 'global.' + parts[0], None
            ty = self.var_type(parts[0], ctx)
            if ty is None:
                return None, 'type of %s not found' % parts[0]
            chain = parts[1:]
        for mem in chain[:-1]:
            nxt = self.members.get(self.resolve_type(ty), {}).get(mem)
            if nxt is None:
                return None, 'no member %s in %s' % (mem, ty)
            ty = self.resolve_type(nxt)
        return '%s.%s' % (self.resolve_type(ty), chain[-1]), None

    def calls_in(self, text, names):
        """(name, argument list, offset) for each call of names in text."""
        for m in re.finditer(r'\b(' + '|'.join(map(re.escape, names)) + r')\s*\(', text):
            depth, i, args, cur = 1, m.end(), [], ''
            while i < len(text) and depth:
                ch = text[i]
                if ch in '([':
                    depth += 1
                elif ch in ')]':
                    depth -= 1
                if depth == 1 and ch == ',':
                    args.append(cur)
                    cur = ''
                elif depth:
                    cur += ch
                i += 1
            args.append(cur)
            yield m.group(1), [a.strip() for a in args], m.start()

    def func_at(self, rel, line):
        for name, defs in self.funcs.items():
            for (r, sl, el, body) in defs:
                if r == rel and sl <= line <= el:
                    return name, body
        return None, ''


def audit(root, quiet=False):
    t = Tree(root)
    fails = []
    out = []

    def fail(msg):
        fails.append(msg)

    # ---- the final teardown is on the disconnect path, and runs before the frees
    if ROOT not in t.funcs:
        fail('%s() not found' % ROOT)
    reach_root = t.reach(ROOT)
    if 'rtw_free_drv_sw' not in reach_root:
        fail('rtw_free_drv_sw() is not reached from %s()' % ROOT)
    reach_final = set()
    for f in FINAL:
        if f not in reach_root:
            fail('%s() is not reached from %s()' % (f, ROOT))
        else:
            reach_final |= t.reach(f)
    body = t.funcs.get('rtw_free_drv_sw', [(None, 0, 0, '')])[0][3]
    first_free = min([m.start() for m in re.finditer(r'\b(' + '|'.join(FREES) + r')\s*\(', body)] or [len(body)])
    call = re.search(r'\brtw_shutdown_all_timer\s*\(', body)
    if not call:
        fail('rtw_free_drv_sw() does not call rtw_shutdown_all_timer()')
    elif call.start() > first_free:
        fail('rtw_free_drv_sw() frees before rtw_shutdown_all_timer()')
    if 'rtw_stainfo_shutdown_all' not in t.reach('rtw_shutdown_all_timer'):
        fail('rtw_shutdown_all_timer() does not reach rtw_stainfo_shutdown_all()')
    sbody = t.funcs.get('_rtw_free_sta_priv', [(None, 0, 0, '')])[0][3]
    s1 = re.search(r'\brtw_stainfo_shutdown_all\s*\(', sbody)
    s2 = re.search(r'\brtw_vmfree\s*\(\s*pstapriv->pallocated_stainfo_buf', sbody)
    if not s1 or not s2 or s1.start() > s2.start():
        fail('_rtw_free_sta_priv() does not shut the stations down before it frees the pool')
    # ---- an interface stop (suspend, power save, ndo_stop) refuses new transfers, waits out the xmit tasklet and
    # only then kills the bulk-out URBs: a run that passed RTW_CANNOT_TX before the refusal submits after the kill
    cbody = t.funcs.get('_rtw_write_port_cancel', [(None, 0, 0, '')])[0][3]
    c1 = re.search(r'\bRTW_DISABLE_FUNC\s*\([^;]*\bDF_TX_BIT\b', cbody)
    c2 = re.search(r'\b_write_port_cancel\s*\(\s*pintfhdl\s*\)', cbody)
    if not c1 or not c2 or c1.start() > c2.start():
        fail('_rtw_write_port_cancel() does not set DF_TX_BIT before it cancels the transfers')
    wbody = t.funcs.get('usb_write_port_cancel', [(None, 0, 0, '')])[0][3]
    w1 = re.search(r'\btasklet_kill\s*\(\s*&[^;]*\bxmit_tasklet\b', wbody)
    w2 = re.search(r'\busb_write_port_kill\s*\(', wbody)
    if not w1 or not w2 or w1.start() > w2.start():
        fail('usb_write_port_cancel() does not wait out the xmit tasklet before it kills the bulk-out URBs')
    phydm_final = 'odm_cancel_all_timers' in reach_final
    phydm_cancel_scope = t.reach('odm_cancel_all_timers') | {'odm_cancel_all_timers'}
    reach_exit = t.reach(MODULE_EXIT) if MODULE_EXIT in t.funcs else set()

    # ---- stop sites: (kind, member path) -> [(file, line, function, primitive)]
    prims = {}
    for kind, d in STOPS.items():
        for p, i in d.items():
            prims.setdefault(p, []).append((kind, i))
    for p in CANCELS:
        prims.setdefault(p, []).append(('timercancel', 0))
    prims.setdefault(PHYDM_CANCEL[0], []).append(('phydm', PHYDM_CANCEL[1]))
    stops = {}
    napi_del = set()
    for name, defs in t.funcs.items():
        if name in WRAPPERS:
            continue
        for (rel, sl, el, fbody) in defs:
            for prim, args, off in t.calls_in(fbody, list(prims) + ['netif_napi_del']):
                line = sl + fbody.count('\n', 0, off)
                if prim == 'netif_napi_del':
                    key, _ = t.member_path(args[0], fbody)
                    if key and name in reach_root:
                        napi_del.add(key)
                    continue
                for kind, idx in prims[prim]:
                    if idx < len(args):
                        key, _ = t.member_path(args[idx], fbody)
                        if key:
                            stops.setdefault((kind, key), []).append((rel, line, name, prim))

    def rule(kind, key, rel):
        """(stop kind to look up, functions it must be in, label) for an object."""
        if kind == 'timer' and key.startswith('global.'):
            return 'timer', reach_exit, 'shutdown at module exit'
        if (kind, key) in OWN_LIFETIME:
            return 'timercancel', reach_root, 'its own free: ' + OWN_LIFETIME[(kind, key)]
        if kind == 'timer' and rel.startswith('hal/phydm/'):
            return None, None, None     # shutdown in the final teardown, else phydm's cancel (below)
        if kind == 'timer':
            return 'timer', reach_final, 'shutdown'
        return kind, reach_root, None

    # ---- station objects: set up once per pool entry and never zeroed by a reuse. Two reuses zero
    # an entry: an allocation (rtw_alloc_stainfo()) and the group entry's restart in place
    # (rtw_bcmc_sta_restart()). Each zeroing function reached from either keeps its own KEEP() lines
    # and, when the count it hands rtw_zero_keep() comes from rtw_stainfo_keep(), the list there.
    def squeeze(e):
        return re.sub(r'\s+', '', e).lstrip('&')
    sta_once = t.reach('_rtw_init_sta_priv')
    sta_alloc = t.reach('rtw_alloc_stainfo') | {'rtw_alloc_stainfo'}
    sta_restart = (t.reach('rtw_bcmc_sta_restart') | {'rtw_bcmc_sta_restart'}) if 'rtw_bcmc_sta_restart' in t.funcs else set()
    sta_reuse = sta_alloc | sta_restart

    def own_keeps(fn):
        ks, ex = set(), set()
        for (_, _, _, body) in t.funcs.get(fn, []):
            for (_, args, _) in t.calls_in(body, ['KEEP']):
                k, _ = t.member_path(args[0], body)
                if k:
                    ks.add(k)
                ex.add(squeeze(args[0]))
        return ks, ex
    common_k, common_ex = own_keeps('rtw_stainfo_keep')

    def takes_common(body):
        for (_, args, _) in t.calls_in(body, ['rtw_zero_keep']):
            cnt = re.sub(r'\s+', '', args[-1])
            if 'rtw_stainfo_keep(' in cnt:
                return True
            if re.fullmatch(r'\w+', cnt) and re.search(r'\b' + cnt + r'\s*=\s*rtw_stainfo_keep\s*\(', body):
                return True
        return False
    zeros = {}      # zeroing function -> (members it keeps, their expressions, which memset it is)
    for fn in sorted(sta_reuse - {'rtw_zero_keep'}):
        for (_, _, _, body) in t.funcs.get(fn, []):
            if not list(t.calls_in(body, ['rtw_zero_keep'])):
                continue
            ks, ex = own_keeps(fn)
            if takes_common(body):
                ks, ex = ks | common_k, ex | common_ex
            what = 'allocation memset' if fn in sta_alloc else 'memset of the restart in place'
            zeros[fn] = (ks, ex, what)
    if 'rtw_stainfo_zero' not in zeros or not zeros['rtw_stainfo_zero'][0]:
        fail('rtw_stainfo_zero() not found or keeps nothing')
    if sta_restart and not any(fn in sta_restart and fn not in sta_alloc for fn in zeros):
        fail('rtw_bcmc_sta_restart() reaches no zeroing of its own (rtw_stainfo_zero_in_place())')
    for fn in sorted(sta_reuse):
        for (rel, sl, el, fbody) in t.funcs.get(fn, []):
            if re.search(r'memset\s*\([^;]*sizeof\s*\(\s*struct\s+sta_info\s*\)', fbody):
                fail('%s() (reached from %s) zeroes a whole sta_info'
                     % (fn, 'rtw_alloc_stainfo()' if fn in sta_alloc else 'rtw_bcmc_sta_restart()'))
    STA_TYPES = ('sta_info', 'recv_reorder_ctrl')

    # ---- station locks: set up once with the pool, kept by every zeroing, never set up at a reuse
    sta_locks = 0
    for (rel, sl, _, dbody) in t.funcs.get('rtw_stainfo_setup_deferred', []):
        for (_, args, _) in t.calls_in(dbody, ['_rtw_spinlock_init']):
            sta_locks += 1
            for fn, (_, ex, what) in sorted(zeros.items()):
                if squeeze(args[0]) not in ex:
                    fail('%s rtw_stainfo_setup_deferred() %s: %s() does not keep its lock out of the %s'
                         % (rel, squeeze(args[0]), fn, what))
    if not sta_locks:
        fail('rtw_stainfo_setup_deferred() sets up no lock of the station entry')
    for fn in sorted(sta_reuse):
        for (rel, sl, _, fbody) in t.funcs.get(fn, []):
            for (prim, args, _) in t.calls_in(fbody, ['_rtw_spinlock_init', '_rtw_init_queue']):
                fail('%s %s() %s(%s): %s' % (rel, fn, prim, squeeze(args[0]), 'sets up a lock at every station allocation'
                                            if fn in sta_alloc else 'sets up a lock again at the restart in place'))

    # ---- the zeroing itself: the walk the host tests hold (include/rtw_zero_keep.h), which takes a member of no size
    for fn in sorted(set(zeros) | ({'rtw_stainfo_zero', 'rtw_stainfo_zero_in_place'} & set(t.funcs))):
        for (rel, sl, _, zbody) in t.funcs.get(fn, []):
            if not list(t.calls_in(zbody, ['rtw_zero_keep'])) or list(t.calls_in(zbody, ['_rtw_memset', 'memset'])):
                fail('%s %s(): zeroes the entry by hand, not through rtw_zero_keep()' % (rel, fn))
    # ... and no reuse zeroes a kept member by hand, before or after the walk
    kept_all = set()
    for (ks, _, _) in zeros.values():
        kept_all |= ks
    for fn in sorted(sta_reuse):
        for (rel, sl, _, fbody) in t.funcs.get(fn, []):
            for (_, args, _) in t.calls_in(fbody, ['_rtw_memset', 'memset']):
                k, _ = t.member_path(args[0], fbody)
                if k in kept_all and k.split('.')[0] in STA_TYPES:
                    fail('%s %s(): %s zeroed by hand at a %s' % (rel, fn, k, 'station allocation'
                                                                 if fn in sta_alloc else 'restart in place'))

    # ---- setup sites
    seen = set()
    for rel in sorted(t.files):
        text = t.files[rel]
        for prim, args, off in t.calls_in(text, list(SETUPS)):
            line = text.count('\n', 0, off) + 1
            fname, fbody = t.func_at(rel, line)
            if fname in WRAPPERS or fname is None and rel.endswith('.h'):
                continue
            if re.match(r'\s*#\s*define', text.split('\n')[line - 1]):
                continue
            kind, idx = SETUPS[prim]
            if idx >= len(args):
                continue
            key, err = t.member_path(args[idx], fbody)
            site = '%s:%d' % (rel, line)
            if not key:
                fail('%s %s: %s' % (site, args[idx], err))
                out.append((kind, args[idx], site, 'UNRESOLVED: ' + err))
                continue
            if (kind, key, site) in seen:
                continue
            seen.add((kind, key, site))
            init_atoms = t.atoms(rel, line)
            if key.split('.')[0] in STA_TYPES and kind in ('timer', 'work', 'dwork'):
                if fname in sta_alloc:
                    fail('%s %s: set up again at every station allocation (%s())' % (site, key, fname))
                elif fname in sta_restart:
                    fail('%s %s: set up again at the restart in place (%s())' % (site, key, fname))
                elif fname not in sta_once:
                    fail('%s %s: not set up with the station pool (_rtw_init_sta_priv())' % (site, key))
                for zfn, (ks, _, what) in sorted(zeros.items()):
                    if key not in ks:
                        fail('%s %s: %s() does not keep it out of the %s' % (site, key, zfn, what))
            skind, scope, label = rule(kind, key, rel)
            if skind is None:   # phydm timer
                cands = [(c, 'shutdown') for c in stops.get(('timer', key), []) if c[2] in reach_final]
                if phydm_final:
                    cands += [(c, 'cancel, in odm_cancel_all_timers()') for c in stops.get(('phydm', key), [])
                              if c[2] in phydm_cancel_scope]
            else:
                cands = [(c, label or c[3]) for c in stops.get((skind, key), []) if c[2] in scope]
                if kind == 'napi' and key not in napi_del:
                    cands = []
            ok, mism = None, None
            for (srel, sline, sfn, sprim), lab in cands:
                extra = t.atoms(srel, sline) - init_atoms
                if extra:
                    mism = mism or (srel, sline, extra)
                    continue
                ok = '%s() %s:%d [%s]' % (sfn, srel, sline, lab)
                break
            if ok is None and mism:
                fail('%s %s: its stop at %s:%d is compiled only with %s' %
                     (site, key, mism[0], mism[1], ' && '.join(sorted(mism[2]))))
                ok = 'GUARD MISMATCH'
            elif ok is None:
                fail('%s %s %s: no stop on the teardown' % (site, kind, key))
                ok = 'NOTHING'
            out.append((kind, key, site, ok))

    if not quiet:
        print('%-7s %-52s %-36s %s' % ('KIND', 'OBJECT', 'SET UP AT', 'STOPPED BY'))
        for row in out:
            print('%-7s %-52s %-36s %s' % row)
        for f in fails:
            print('FAIL ' + f)
        print('%d objects, %s' % (len(out), 'PASS' if not fails else 'FAIL'))
    return fails


# (what the mutation does, file, pattern, replacement); EXPECT holds the failure each must cause
MUTANTS = [
    ('the signal timer shutdown of rtw_shutdown_all_timer() deleted', 'os_dep/linux/os_intfs.c',
     r'(static void rtw_shutdown_all_timer[\s\S]*?)\n[^\n]*_shutdown_timer\(&padapter->recvpriv\.signal_stat_timer\);', r'\1'),
    ('the call of rtw_shutdown_all_timer() in rtw_free_drv_sw() deleted', 'os_dep/linux/os_intfs.c',
     r'(u8 rtw_free_drv_sw\(_adapter \*padapter\)\n\{\n)\trtw_shutdown_all_timer\(padapter\);\n', r'\1'),
    ('rtw_shutdown_all_timer() moved after the frees', 'os_dep/linux/os_intfs.c',
     r'(u8 rtw_free_drv_sw\(_adapter \*padapter\)\n\{\n)\trtw_shutdown_all_timer\(padapter\);\n([\s\S]*?\trtw_hal_free_data\(padapter\);\n)',
     r'\1\2\trtw_shutdown_all_timer(padapter);\n'),
    ('the scan-deny shutdown put under a guard its setup lacks', 'os_dep/linux/os_intfs.c',
     r'(static void rtw_shutdown_all_timer[\s\S]*?)#ifdef CONFIG_SET_SCAN_DENY_TIMER\n',
     r'\1#if defined(CONFIG_SET_SCAN_DENY_TIMER) && defined(CONFIG_SOMETHING_ELSE)\n'),
    ('the station reorder timer shutdown deleted', 'core/rtw_sta_mgt.c',
     r'\n[^\n]*_shutdown_timer\(&psta->recvreorder_ctrl\[tid\]\.reordering_ctrl_timer\);', ''),
    ('every cancel of the RX URB retry work deleted', 'os_dep/linux/usb_ops_linux.c',
     r'cancel_delayed_work_sync\(&(?:padapter->recvpriv\.|precvpriv->)rx_urb_retry_work\);', r'(void)0;'),
    ('every cancel of the RX URB retry work deleted', 'hal/hal_hci/hal_usb.c',
     r'cancel_delayed_work_sync\(&precvpriv->rx_urb_retry_work\);', r'(void)0;'),
    ('the recv tasklet kill before the receive buffers go deleted', 'hal/hal_hci/hal_usb.c',
     r'\n\ttasklet_kill\(&precvpriv->recv_tasklet\);', ''),
    ('the LED blink timer shutdowns deleted (DeInitLed only cancels)', 'os_dep/linux/os_intfs.c',
     r'\n\t\t_shutdown_timer\(&ledpriv->SwLed\d\.BlinkTimer\);', ''),
    ('the module-exit stop of the BT MP timer deleted', 'os_dep/linux/usb_intf.c',
     r'\n\thal_btcoex_shutdown_timer\(\);', ''),
    ('the ADDBA timer set up again at every station allocation', 'core/rtw_sta_mgt.c',
     r'(\t\t/\* the station\'s timers and TX queue work were set up with the pool: rtw_stainfo_zero\(\) \*/\n)',
     r'\1\t\trtw_init_timer(&psta->addba_retry_timer, psta->padapter, addba_timer_hdl, psta);\n'),
    ('the reorder timers left in the allocation memset', 'core/rtw_sta_mgt.c',
     r'\n\t\tKEEP\(psta->recvreorder_ctrl\[i\]\.reordering_ctrl_timer\);', ''),
    ('a whole-station memset put back in the allocation', 'core/rtw_sta_mgt.c',
     r'(void _rtw_init_stainfo\(struct sta_info \*psta\)\n\{\n)\trtw_stainfo_zero\(psta\);',
     r'\1\t_rtw_memset((u8 *)psta, 0, sizeof(struct sta_info));'),
    ('the reorder queue locks left in the allocation memset', 'core/rtw_sta_mgt.c',
     r'\n\t\tKEEP\(psta->recvreorder_ctrl\[i\]\.pending_recvframe_queue\.lock\);', ''),
    ('the defrag queue set up again, lock and all, at every station allocation', 'core/rtw_recv.c',
     r'_rtw_init_listhead\(&psta_recvpriv->defrag_q\.queue\);', r'_rtw_init_queue(&psta_recvpriv->defrag_q);'),
    ('the station entry zeroed by a walk of its own', 'core/rtw_sta_mgt.c',
     r'rtw_zero_keep\(psta, sizeof\(\*psta\), keep, (?:n|rtw_stainfo_keep\(psta, keep, STA_KEEP_MAX\))\);',
     r'_rtw_memset(base, 0, keep[0].off);'),
    ('the ADDBA timer zeroed at the group entry\'s restart in place', 'core/rtw_sta_mgt.c',
     r'(\tKEEP\(psta->sta_xmitpriv\.tx_key_gen\);\n#undef KEEP\n)',
     r'\1\t_rtw_memset(&psta->addba_retry_timer, 0, sizeof(psta->addba_retry_timer));\n'),
    ('the xmit tasklet kill of an interface stop deleted', 'os_dep/linux/usb_ops_linux.c',
     r'(void usb_write_port_cancel\([\s\S]*?)\n\ttasklet_kill\(&padapter->xmitpriv\.xmit_tasklet\);', r'\1'),
    ('the xmit tasklet kill of an interface stop moved after the URB kill', 'os_dep/linux/usb_ops_linux.c',
     r'(void usb_write_port_cancel\([\s\S]*?)(\n\ttasklet_kill\(&padapter->xmitpriv\.xmit_tasklet\);)(\n\tusb_write_port_kill\(padapter, false\);)',
     r'\1\3\2'),
    ('an interface stop that refuses new transfers only after it canceled them', 'core/rtw_io.c',
     r'(\n\tRTW_DISABLE_FUNC\(adapter, DF_TX_BIT\);\n)(\n\tif \(_write_port_cancel\)\n\t\t_write_port_cancel\(pintfhdl\);\n)',
     r'\2\1'),
]


# the failure each mutant must cause (a substring of one FAIL line)
EXPECT = {
    'the signal timer shutdown of rtw_shutdown_all_timer() deleted': 'recv_priv.signal_stat_timer: no stop',
    'the call of rtw_shutdown_all_timer() in rtw_free_drv_sw() deleted': 'does not call rtw_shutdown_all_timer',
    'rtw_shutdown_all_timer() moved after the frees': 'frees before rtw_shutdown_all_timer',
    'the scan-deny shutdown put under a guard its setup lacks': 'set_scan_deny_timer: its stop at',
    'the station reorder timer shutdown deleted': 'reordering_ctrl_timer: no stop',
    'every cancel of the RX URB retry work deleted': 'rx_urb_retry_work: no stop',
    'the recv tasklet kill before the receive buffers go deleted': 'recv_tasklet: its stop at',
    'the LED blink timer shutdowns deleted (DeInitLed only cancels)': 'BlinkTimer: no stop',
    'the module-exit stop of the BT MP timer deleted': 'GLBtcBtMpOperTimer: no stop',
    'the ADDBA timer set up again at every station allocation': 'set up again at every station allocation',
    'the reorder timers left in the allocation memset': 'does not keep it out of the allocation memset',
    'a whole-station memset put back in the allocation': 'zeroes a whole sta_info',
    'the reorder queue locks left in the allocation memset': 'does not keep its lock out of the allocation memset',
    'the defrag queue set up again, lock and all, at every station allocation': 'sets up a lock at every station allocation',
    'the station entry zeroed by a walk of its own': 'not through rtw_zero_keep()',
    'the ADDBA timer zeroed at the group entry\'s restart in place': 'sta_info.addba_retry_timer zeroed by hand at a restart in place',
    'the xmit tasklet kill of an interface stop deleted': 'does not wait out the xmit tasklet',
    'the xmit tasklet kill of an interface stop moved after the URB kill': 'does not wait out the xmit tasklet',
    'an interface stop that refuses new transfers only after it canceled them': 'does not set DF_TX_BIT before',
}


def selftest(root):
    fails = audit(root, quiet=True)
    print('unmodified tree: %s' % ('PASS' if not fails else 'FAIL (expected PASS): ' + fails[0]))
    good = not fails
    groups = {}
    for desc, rel, pat, rep in MUTANTS:
        groups.setdefault(desc, []).append((rel, pat, rep))
    for desc, edits in groups.items():
        tmp = tempfile.mkdtemp(prefix='timer-audit-')
        try:
            for d in SRC_DIRS:
                shutil.copytree(os.path.join(root, d), os.path.join(tmp, d))
            if os.path.exists(os.path.join(root, 'Makefile')):
                shutil.copy(os.path.join(root, 'Makefile'), tmp)
            applied = True
            for rel, pat, rep in edits:
                p = os.path.join(tmp, rel)
                s = open(p).read()
                s2, n = re.subn(pat, rep, s, count=0 if ('every' in desc or 'shutdowns' in desc) else 1)
                applied &= n > 0
                open(p, 'w').write(s2)
            res = audit(tmp, quiet=True) if applied else None
        finally:
            shutil.rmtree(tmp)
        want = EXPECT[desc]
        if res is None:
            verdict = 'NOT APPLIED (the pattern no longer matches)'
        elif not res:
            verdict = 'MISSED'
        elif not any(want in f for f in res):
            verdict = 'FAILED FOR ANOTHER REASON: ' + res[0]
        else:
            verdict = 'caught (%s)' % want
        print('mutant "%s": %s' % (desc, verdict))
        good &= verdict.startswith('caught')
    print('selftest %s' % ('PASS' if good else 'FAIL'))
    return good


if __name__ == '__main__':
    args = sys.argv[1:]
    if args and args[0] == '--selftest':
        sys.exit(0 if selftest(args[1] if len(args) > 1 else '../..') else 1)
    sys.exit(1 if audit(args[0] if args else '../..') else 0)
