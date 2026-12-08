# SPDX-License-Identifier: GPL-2.0
"""api/nl80211.json: what the driver source offers cfg80211, with the #if guard of each item.

From os_dep/linux/ioctl_cfg80211.c:
- ops: the members of rtw_cfg80211_ops, in source order;
- interface_modes, software_iftypes, wiphy_flags, features: every token of
  each `wiphy->FIELD =, |=, &= ~ ...;` statement, with set or clear and the
  runtime `if`/`else` the statement sits under, if any;
- ciphers: rtw_cipher_suites[]; limits: every `wiphy->max_* = ...`;
- ext_features: wiphy_ext_feature_set() calls.
From every source file:
- monitor_flags_read: the MONITOR_FLAG_X names the source tests whose
  NL80211_MNTR_FLAG_X is a uAPI monitor flag (api/vendor/nl80211.names.json);
- events: the cfg80211 functions that send user space an event, with their
  call sites' guards. Every cfg80211_* call must be classified as an event or
  not one below: a new call fails the generator until it is.
"""
import re

import ctext


class FactsError(Exception):
    pass


CFG = 'os_dep/linux/ioctl_cfg80211.c'

# cfg80211 functions that raise an nl80211 event (or report a result to user space)
EVENTS = frozenset((
    'cfg80211_action_tx_status', 'cfg80211_ch_switch_notify', 'cfg80211_ch_switch_started_notify',
    'cfg80211_connect_result', 'cfg80211_connect_timeout', 'cfg80211_del_sta', 'cfg80211_disconnected',
    'cfg80211_external_auth_request', 'cfg80211_ft_event', 'cfg80211_ibss_joined', 'cfg80211_inform_bss',
    'cfg80211_inform_bss_frame', 'cfg80211_mgmt_tx_status', 'cfg80211_michael_mic_failure', 'cfg80211_new_sta',
    'cfg80211_notify_new_peer_candidate', 'cfg80211_ready_on_channel', 'cfg80211_remain_on_channel_expired',
    'cfg80211_roamed', 'cfg80211_rx_action', 'cfg80211_rx_mgmt', 'cfg80211_scan_done',
    'cfg80211_sched_scan_results', 'cfg80211_send_disassoc', 'cfg80211_send_rx_assoc', 'cfg80211_vendor_event',
))
# cfg80211 helpers that send nothing to user space by themselves
NOT_EVENTS = frozenset((
    'cfg80211_chandef_valid', 'cfg80211_check_station_change', 'cfg80211_get_bss', 'cfg80211_put_bss',
    'cfg80211_register_netdevice', 'cfg80211_unregister_netdevice', 'cfg80211_unregister_wdev',
    'cfg80211_unlink_bss', 'cfg80211_vendor_cmd_alloc_reply_skb', 'cfg80211_vendor_cmd_reply',
    'cfg80211_vendor_event_alloc',
))

FIELDS = {
    'interface_modes': r'NL80211_IFTYPE_\w+',
    'software_iftypes': r'NL80211_IFTYPE_\w+',
    'flags': r'[A-Z][A-Z0-9_]+',
    'features': r'NL80211_FEATURE_\w+',
}


def _initializer(text, decl, name):
    m = re.search(r'%s\s+%s\s*(?:\[\s*\])?\s*=\s*\{' % (decl, re.escape(name)), text)
    if not m:
        raise FactsError('%s: no initializer of %s' % (CFG, name))
    end = text.find('};', m.end())
    return m.end(), end


_COND = re.compile(r'(?:\}\s*)?((?:else\s+)?if\s*\(.*\)|else)\s*\{?')


def _runtime(text, start):
    """The runtime if/else the statement at START sits under (braced block or one-line body), or None."""
    before = text[:start].split('\n')[:-1]
    for line in reversed(before):
        s = line.strip()
        if not s or s.startswith('#'):
            continue
        m = _COND.fullmatch(s)
        if m and not s.endswith('{'):
            return ' '.join(m.group(1).split())
        break
    depth = 0
    for i in range(start - 1, -1, -1):
        c = text[i]
        if c == '}':
            depth += 1
        elif c == '{':
            if depth == 0:
                ls = text.rfind('\n', 0, i) + 1
                m = _COND.fullmatch(text[ls:i + 1].strip())
                return ' '.join(m.group(1).split()) if m else None
            depth -= 1
    return None


def generate(root, names):
    raw = ctext.read(root, CFG)
    text = ctext.strip_comments(raw)
    guards = ctext.line_guards(text)

    def g(off):
        return guards[ctext.line_of(text, off)]

    a, b = _initializer(text, r'struct\s+cfg80211_ops', 'rtw_cfg80211_ops')
    ops = []
    for m in re.finditer(r'\.(\w+)\s*=\s*(\w+)\s*,', text[a:b]):
        ops.append({'member': m.group(1), 'function': m.group(2), 'guard': g(a + m.start())})
    if not ops:
        raise FactsError('%s: rtw_cfg80211_ops has no members' % CFG)

    a, b = _initializer(text, r'const\s+u32', 'rtw_cipher_suites')
    ciphers = []
    off = a
    for line in text[a:b].split('\n'):
        if not line.strip().startswith('#'):
            for m in re.finditer(r'\b\w+\b', line):
                if not m.group(0).startswith('WLAN_CIPHER_SUITE_'):
                    raise FactsError('%s: %s in rtw_cipher_suites is not a WLAN_CIPHER_SUITE_*' % (CFG, m.group(0)))
                ciphers.append({'name': m.group(0), 'guard': g(off + m.start())})
        off += len(line) + 1

    out = {'interface_modes': [], 'software_iftypes': [], 'flags': [], 'features': []}
    limits = []
    for m in re.finditer(r'\bwiphy->(\w+)\s*(\|=|&=|=)\s*([^;]*);', text):
        field, op, rhs = m.group(1), m.group(2), m.group(3)
        runtime = _runtime(text, m.start())
        if field.startswith('max_'):
            limits.append({'field': field, 'value': ' '.join(rhs.split()), 'guard': g(m.start()), 'runtime': runtime})
            continue
        if field not in FIELDS:
            continue
        kind = 'clear' if op == '&=' else 'set'
        rhs_off = m.start(3)
        for line in rhs.split('\n'):
            if not line.strip().startswith('#'):
                for t in re.finditer(r'\b[A-Za-z_]\w*\b', line):
                    tok = t.group(0)
                    if tok in ('BIT',):
                        continue
                    if not re.fullmatch(FIELDS[field], tok):
                        raise FactsError('%s: wiphy->%s takes %s, not a token this reader knows' % (CFG, field, tok))
                    out[field].append({'name': tok, 'guard': g(rhs_off + t.start()), 'op': kind, 'runtime': runtime})
                if re.search(r'[^\w\s|~()]', re.sub(r'\b0\b', '', line)):
                    raise FactsError('%s: wiphy->%s: %r is not a list of bits' % (CFG, field, line.strip()))
            rhs_off += len(line) + 1
    ext = []
    for m in re.finditer(r'\bwiphy_ext_feature_set\s*\(\s*\w+\s*,\s*(\w+)\s*\)', text):
        ext.append({'name': m.group(1), 'guard': g(m.start())})

    mntr = set(n[len('NL80211_MNTR_FLAG_'):] for n, _ in names.get('nl80211_mntr_flags', [])
               if n.startswith('NL80211_MNTR_FLAG_'))
    if not mntr:
        raise FactsError('the vendored names have no nl80211_mntr_flags')
    read = set()
    events = {}
    for rel in ctext.source_files(root):
        r = ctext.read(root, rel)
        if 'MONITOR_FLAG_' not in r and 'cfg80211_' not in r:
            continue
        t = ctext.strip_comments(r)
        gl = None
        for m in re.finditer(r'\bMONITOR_FLAG_(\w+)', t):
            if m.group(1) in mntr:
                read.add(m.group(1))
        for m in re.finditer(r'\b(cfg80211_\w+)\s*\(', t):
            fn = m.group(1)
            if fn.startswith('cfg80211_rtw_') or fn in NOT_EVENTS:
                continue
            if fn not in EVENTS:
                raise FactsError('%s: %s is not classified as an event or not one (facts_nl80211.EVENTS)' % (rel, fn))
            if gl is None:
                gl = ctext.line_guards(t)
            e = events.setdefault(fn, {'function': fn, 'sites': 0, 'guards': []})
            e['sites'] += 1
            gg = gl[ctext.line_of(t, m.start())]
            if gg not in e['guards']:
                e['guards'].append(gg)
    return {
        'ops': ops,
        'interface_modes': out['interface_modes'],
        'software_iftypes': out['software_iftypes'],
        'wiphy_flags': out['flags'],
        'features': out['features'],
        'ext_features': ext,
        'ciphers': ciphers,
        'limits': limits,
        'monitor_flags_read': sorted(read),
        'events': [events[k] for k in sorted(events)],
    }


def structural(facts):
    """All of nl80211.json is structure: it has no doc text."""
    return facts
