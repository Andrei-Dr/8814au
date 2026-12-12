# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""api/params.json: every module parameter the source can build, with its documentation.

From the source (every .c/.h outside tools/): name, type, perm, array count
variable, the file and #if guard of the module_param line, and whether the
variable is read anywhere but in loadparam() (read_after_load: the only
parameters whose value can matter after the module is loaded; "perm 0644"
alone does not make one live).

From 8814au.conf, its one documentation line per parameter
("#   NAME=DEFAULT  TEXT", the form tools/param-docs-test checks): default,
the build option of a "(CONFIG_X)" text, the "(live)" marker, the text.

Fails closed: a module_param form it does not know, a parameter without its
conf line, or no loadparam() is an error.
"""
import re

import ctext


class FactsError(Exception):
    pass


CONF_LINE = re.compile(r'^#   ([A-Za-z0-9_]+)=(\S+)  (\S.*)$', re.M)
PARAM = re.compile(r'\bmodule_param(_named|_array_named|_array|_string|_cb)?\s*\(([^;]*?)\)\s*;', re.S)
LOADPARAM_FILE = 'os_dep/linux/os_intfs.c'

# Parameters whose value has a grammar the driver defines beside the parser:
# {parameter: (header, pattern define, length define)}. The pattern is an
# anchored POSIX extended regex of the syntax, taken whole into params.json
# ("pattern", "max_len") so the SDK checks a value before writing with the
# same words the C parser is tested against (tools/phydm-hold-test).
GRAMMARS = {'rtw_phydm_hold': ('include/rtw_phydm_hold.h', 'RTW_PHYDM_HOLD_PATTERN', 'RTW_PHYDM_HOLD_MAX_LEN')}


def _macro_value(text, name, rel):
    """The value of `#define NAME ...` as one logical line; FactsError when the file has no such define."""
    joined = re.sub(r'\\\n[ \t]*', ' ', text)
    m = re.search(r'^#define\s+%s\s+(\S[^\n]*?)\s*(?:/\*.*?\*/)?\s*$' % re.escape(name), joined, re.M)
    if not m:
        raise FactsError('%s: no #define %s: the grammar of the parameter has no source to carry' % (rel, name))
    return m.group(1)


def _macro_string(text, name, rel):
    """The string of `#define NAME`: its adjacent literals joined. No escape: the grammar spells its classes."""
    val = _macro_value(text, name, rel)
    literals = re.findall(r'"((?:[^"\\]|\\.)*)"', val)
    if re.sub(r'"(?:[^"\\]|\\.)*"', '', val).strip():
        raise FactsError('%s: #define %s is not a sequence of string literals: %s' % (rel, name, val))
    value = ''.join(literals)
    if '\\' in value:
        raise FactsError('%s: #define %s holds an escape (%s): the grammar must spell its classes' %
                         (rel, name, value))
    if not value.startswith('^') or not value.endswith('$'):
        raise FactsError('%s: #define %s is not anchored at both ends: %s' % (rel, name, value))
    return value


def _macro_int(text, name, rel):
    """The integer of `#define NAME`: a plain decimal, no expression."""
    val = _macro_value(text, name, rel)
    if not re.fullmatch(r'\d+', val):
        raise FactsError('%s: #define %s is not a plain integer: %s' % (rel, name, val))
    return int(val)


def _conf(root):
    docs = {}
    conf = ctext.read(root, '8814au.conf')
    for m in CONF_LINE.finditer(conf):
        name, default, text = m.group(1), m.group(2), m.group(3).strip()
        line = conf.count('\n', 0, m.start()) + 1
        live = False
        build = None
        while True:
            mm = re.match(r'\((CONFIG_[A-Z0-9_]+|live)\)\s*', text)
            if not mm:
                break
            if mm.group(1) == 'live':
                live = True
            else:
                build = mm.group(1)
            text = text[mm.end():]
        docs[name] = {'default': default, 'build_option': build, 'live': live, 'doc': text, 'line': line}
    return docs


def sources(root):
    """[(parameter, file, line)] of the 8814au.conf line each parameter's documentation is copied from."""
    return [(name, '8814au.conf', d['line']) for name, d in sorted(_conf(root).items(), key=lambda kv: kv[1]['line'])]


def _sites(root):
    sites = []
    texts = {}
    for rel in ctext.source_files(root):
        raw = ctext.read(root, rel)
        if 'module_param' not in raw:
            texts[rel] = None
            continue
        text = ctext.strip_comments(raw)
        texts[rel] = text
        guards = ctext.line_guards(text)
        for m in PARAM.finditer(text):
            kind = m.group(1) or ''
            args = [a.strip() for a in m.group(2).split(',')]
            if kind == '' and len(args) == 3:
                name, typ, perm, array = args[0], args[1], args[2], None
            elif kind == '_cb' and len(args) == 4:
                # module_param_cb(name, &ops, &var, perm): the type is the variable's, from its declaration
                name, var, perm, array = args[0], args[2].lstrip('&').strip(), args[3], None
                typ = _decl_type(text, var)
                if typ is None:
                    raise FactsError('%s: module_param_cb(%s): no declaration of %s of a type this generator knows'
                                     % (rel, name, var))
            elif kind == '_array' and len(args) == 4:
                name, typ, perm = args[0], args[1], args[3]
                cnt = args[2]
                if not re.fullmatch(r'&\s*[A-Za-z_]\w*|NULL', cnt):
                    raise FactsError('%s: module_param_array(%s): count %r is not &var or NULL' % (rel, name, cnt))
                array = {'count_var': None if cnt == 'NULL' else cnt.lstrip('&').strip()}
            else:
                raise FactsError('%s: module_param%s(%s) is a form this generator does not know' %
                                 (rel, kind, ', '.join(args)))
            if not re.fullmatch(r'0[0-7]{3}', perm):
                raise FactsError('%s: %s: perm %r is not an octal literal' % (rel, name, perm))
            line = ctext.line_of(text, m.start())
            sites.append({'name': name, 'type': typ, 'perm': perm, 'array': array, 'file': rel,
                          'guard': guards[line]})
    return sites


# C declaration -> the module_param type word of the same variable (include/linux/moduleparam.h's param_ops_*)
DECL_TYPES = ((r'char\s*\*', 'charp'), (r'unsigned\s+int|uint', 'uint'), (r'int', 'int'), (r'bool', 'bool'),
              (r'unsigned\s+short|ushort', 'ushort'), (r'short', 'short'), (r'unsigned\s+long|ulong', 'ulong'),
              (r'long', 'long'), (r'u8|unsigned\s+char|byte', 'byte'))


def _decl_type(text, var):
    for pat, word in DECL_TYPES:
        if re.search(r'^\s*(?:static\s+)?(?:const\s+)?(?:%s)\s*%s\s*(?:=|;)' % (pat, re.escape(var)), text, re.M):
            return word
    return None


def _read_after_load(root, names):
    """Names referenced outside their own declarations and loadparam()."""
    found = set()
    pat = re.compile(r'\b(%s)\b' % '|'.join(re.escape(n) for n in sorted(names)))
    lp_seen = False
    for rel in ctext.source_files(root):
        raw = ctext.read(root, rel)
        if not pat.search(raw):
            continue
        text = ctext.strip_comments(raw)
        skip = []
        if re.search(r'\bloadparam\s*\([^;{]*\)\s*\{', text):
            skip.append(ctext.function_span(text, 'loadparam'))
            lp_seen = True
        offset = 0
        for line in text.split('\n'):
            start = offset
            offset += len(line) + 1
            if any(a <= start < b for a, b in skip):
                continue
            s = line.strip()
            if re.match(r'(module_param\w*|MODULE_PARM_DESC)\s*\(', s) or s.startswith('extern '):
                continue
            for m in pat.finditer(line):
                n = m.group(1)
                # a definition at file scope: TYPE NAME [= ...]; or TYPE NAME[...] ...
                if re.match(r'(?:static\s+)?(?:const\s+)?(?:unsigned\s+)?[A-Za-z_]\w*\s*\*?\s*%s\s*(\[[^\]]*\])?\s*(=|;)'
                            % re.escape(n), s):
                    continue
                found.add(n)
    if not lp_seen:
        raise FactsError('no loadparam() in the source: read_after_load cannot be told apart')
    return found


def generate(root):
    sites = _sites(root)
    docs = _conf(root)
    names = [s['name'] for s in sites]
    dup = sorted(set(n for n in names if names.count(n) > 1))
    if dup:
        raise FactsError('module_param more than once: %s' % ' '.join(dup))
    missing = sorted(set(names) - set(docs))
    if missing:
        raise FactsError('no 8814au.conf line for: %s' % ' '.join(missing))
    extra = sorted(set(docs) - set(names))
    if extra:
        raise FactsError('8814au.conf documents what is not a parameter: %s' % ' '.join(extra))
    ral = _read_after_load(root, names)
    out = []
    for s in sorted(sites, key=lambda x: x['name']):
        d = docs[s['name']]
        out.append({
            'name': s['name'], 'type': s['type'], 'perm': s['perm'], 'array': s['array'],
            'file': s['file'], 'guard': s['guard'],
            'default': d['default'], 'build_option': d['build_option'], 'live': d['live'],
            'read_after_load': s['name'] in ral, 'pattern': None, 'max_len': None, 'doc': d['doc'],
        })
    _grammars(root, out)
    return {'module': module_name(root), 'count': len(out), 'params': out}


def _grammars(root, params):
    """Fill in pattern and max_len from the driver's own defines, fail closed."""
    by = dict((p['name'], p) for p in params)
    for name, (href, pattern_macro, cap_macro) in sorted(GRAMMARS.items()):
        p = by.get(name)
        if p is None:
            continue
        if p['type'] != 'charp':
            raise FactsError('%s: a grammar is declared for a %s parameter' % (name, p['type']))
        try:
            head = ctext.read(root, href)
        except OSError as e:
            raise FactsError('%s: %s names a grammar this source cannot give: %s' % (href, name, e))
        p['pattern'] = _macro_string(head, pattern_macro, href)
        p['max_len'] = _macro_int(head, cap_macro, href)


MAKEFILE = 'Makefile'
_SET = re.compile(r'^(?:export\s+)?([A-Za-z_][A-Za-z0-9_]*)\s*(:=|\?=|\+=|=)\s*(.*)$')
_IF = re.compile(r'^(ifeq|ifneq)\s*\(\s*([^,()]*(?:\([^()]*\)[^,()]*)*)\s*,\s*([^()]*(?:\([^()]*\)[^()]*)*)\s*\)$')
_IFDEF = re.compile(r'^(ifdef|ifndef)\s+([A-Za-z_][A-Za-z0-9_]*)$')
_REF = re.compile(r'\$\(([A-Za-z_][A-Za-z0-9_]*)\)')
_WATCH = ('MODULE_NAME', 'USER_MODULE_NAME')


def _expand(s, env):
    """S with every $(VAR) replaced from ENV, or None when one is not known or S holds another $ form."""
    unknown = []

    def sub(m):
        v = env.get(m.group(1))
        if v is None:
            unknown.append(m.group(1))
            return ''
        return v
    out = _REF.sub(sub, s.strip())
    return None if unknown or '$' in out else out


def _logical_lines(text):
    n, buf, start = 0, '', 0
    for n, line in enumerate(text.split('\n'), 1):
        if not buf:
            start = n
        if line.endswith('\\'):
            buf += line[:-1] + ' '
            continue
        yield start, buf + line
        buf = ''
    if buf:
        yield start, buf


def module_name(root):
    """{'name', 'override'}: the name the default build's module loads under (/sys/module/NAME) and the variable a
    builder may set to rename it (MODULE_NAME := $(VAR) under ifneq ($(VAR),); None when there is none).

    The Makefile is read as make would for the default build: its conditionals (ifeq/ifneq/ifdef/ifndef, else,
    else ifeq) are evaluated over the variables set before them, and MODULE_NAME is the last value an active branch
    gives it. Fails closed on more or fewer than one chip or one bus set to y, on a MODULE_NAME or USER_MODULE_NAME
    set under a condition this reader cannot evaluate, on unbalanced conditionals, and on no name."""
    text = ctext.read(root, MAKEFILE)
    chips = re.findall(r'^CONFIG_(RTL\w+)\s*=\s*y\s*$', text, re.M)
    buses = re.findall(r'^CONFIG_(\w+_HCI)\s*=\s*y\s*$', text, re.M)
    if len(chips) != 1 or len(buses) != 1:
        raise FactsError('%s: the default build sets %d chips (%s) and %d buses (%s) to y; exactly one of each is '
                         'needed' % (MAKEFILE, len(chips), ' '.join(chips), len(buses), ' '.join(buses)))
    env, override = {}, None
    stack = []  # per open conditional: [this branch active (True, False, None = unknown), an earlier branch taken]

    def evaluate(cond):
        m = _IF.match(cond)
        if m:
            a, b = _expand(m.group(2), env), _expand(m.group(3), env)
            return None if a is None or b is None else (a == b) == (m.group(1) == 'ifeq')
        m = _IFDEF.match(cond)
        if m:
            v = env.get(m.group(2))
            return None if v is None else bool(v) == (m.group(1) == 'ifdef')
        return None

    for n, line in _logical_lines(text):
        t = line.strip()
        if not t or t.startswith('#'):
            continue
        if re.match(r'^(ifeq|ifneq|ifdef|ifndef)\b', t):
            v = evaluate(t)
            stack.append([v, v])
            continue
        m = re.match(r'^else\b\s*(.*)$', t)
        if m:
            if not stack:
                raise FactsError('%s:%d: else outside a conditional' % (MAKEFILE, n))
            top = stack[-1]
            if top[1] is True:
                top[0] = False
            elif top[1] is None:
                top[0] = None
            else:
                v = evaluate(m.group(1)) if m.group(1) else True
                top[0], top[1] = v, v
            continue
        if re.match(r'^endif\b', t):
            if not stack:
                raise FactsError('%s:%d: endif outside a conditional' % (MAKEFILE, n))
            stack.pop()
            continue
        m = _SET.match(t)
        if not m:
            continue
        var, op, val = m.group(1), m.group(2), m.group(3)
        if var == 'MODULE_NAME':
            o = re.match(r'^\$\((\w+)\)$', val.strip())
            if o and len(stack) == 1 and re.match(r'^ifneq \(\$\(%s\),\s*\)$' % o.group(1), _cond_text(text, n)):
                override = o.group(1)
        if any(f[0] is False for f in stack):
            continue
        if any(f[0] is None for f in stack):
            if var in _WATCH:
                raise FactsError('%s:%d: %s is set under a condition this reader cannot evaluate' % (MAKEFILE, n, var))
            continue
        v = _expand(val, env)
        if op == '?=':
            if var not in env:
                env[var] = v
        elif op == '+=':
            env[var] = None if v is None or env.get(var) is None else (env[var] + ' ' + v).strip()
        else:
            env[var] = v
    if stack:
        raise FactsError('%s: %d conditionals are not closed' % (MAKEFILE, len(stack)))
    name = env.get('MODULE_NAME')
    if not name or not re.match(r'^[A-Za-z0-9_-]+$', name):
        raise FactsError('%s: the default build (%s, %s) gives MODULE_NAME %r, not a module name'
                         % (MAKEFILE, chips[0], buses[0], name))
    return {'name': name, 'override': override}


def _cond_text(text, n):
    """The conditional line that opens the innermost block around line N (1-based), stripped."""
    depth = 0
    lines = text.split('\n')
    for i in range(n - 2, -1, -1):
        t = lines[i].strip()
        if re.match(r'^endif\b', t):
            depth += 1
        elif re.match(r'^(ifeq|ifneq|ifdef|ifndef)\b', t):
            if depth == 0:
                return t
            depth -= 1
    return ''


STRUCTURAL = ('name', 'type', 'perm', 'array', 'file', 'guard', 'default', 'build_option', 'live',
              'read_after_load', 'pattern', 'max_len')


def structural(facts):
    """The part of params.json the API id hashes: everything but the doc text and the module's name. The name is
    where the SDK finds the module, not part of its surface: a build renamed by its Makefile keeps its id, and so
    the module sha the landing gates key on. The grammar fields are optional in the schema, so their absence is
    read as null: a facts document that omits them says the same structure as one that carries them as nulls."""
    return [{k: p.get(k) for k in STRUCTURAL} for p in facts['params']]
