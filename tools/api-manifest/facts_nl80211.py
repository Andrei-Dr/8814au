# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""api/nl80211.json: what the driver source offers cfg80211, with the #if guard of each item.

From os_dep/linux/ioctl_cfg80211.c:
- ops: the members of rtw_cfg80211_ops, in source order;
- interface_modes, software_iftypes, wiphy_flags, features: every token of
  each `wiphy->FIELD =, |=, &= ~ ...;` statement, with set or clear and the
  runtime `if`/`else` the statement sits under, if any;
- ciphers: rtw_cipher_suites[]; limits: every `wiphy->max_* = ...`;
- monitor_vif: how many monitor vifs an adapter takes, read from the refusal
  of one more in rtw_cfg80211_add_monitor_if() (a limit the wiphy does not
  advertise: its interface combinations are empty);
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
    'cfg80211_inform_bss_frame', 'cfg80211_inform_bss_frame_data', 'cfg80211_mgmt_tx_status',
    'cfg80211_michael_mic_failure', 'cfg80211_new_sta',
    'cfg80211_notify_new_peer_candidate', 'cfg80211_ready_on_channel', 'cfg80211_remain_on_channel_expired',
    'cfg80211_roamed', 'cfg80211_rx_action', 'cfg80211_rx_mgmt', 'cfg80211_scan_done',
    'cfg80211_sched_scan_results', 'cfg80211_send_disassoc', 'cfg80211_send_rx_assoc', 'cfg80211_stop_iface',
    'cfg80211_vendor_event',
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


def _runtime(text, start):
    """The innermost runtime if/else around the statement at START, or None."""
    for ctrl in ctext.enclosing(text, start):
        if ctrl == 'else' or ctrl.startswith(('if', 'else if')):
            return ctrl
    return None


def _cipher_selectors(root):
    """{WLAN_CIPHER_SUITE_X: 'oo-oo-oo:t'} for each suite the driver source #defines itself (the kernel's
    include/linux/ieee80211.h defines the others): the value is OUI << 8 | suite type (IEEE 802.11-2020, Table 9-180)."""
    out = {}
    for rel in ctext.source_files(root):
        raw = ctext.read(root, rel)
        if 'WLAN_CIPHER_SUITE_' not in raw:
            continue
        for m in re.finditer(r'^\s*#\s*define\s+(WLAN_CIPHER_SUITE_\w+)\s+0x([0-9a-fA-F]{8})\b', raw, re.M):
            v = int(m.group(2), 16)
            sel = '%02x-%02x-%02x:%d' % (v >> 24, (v >> 16) & 0xff, (v >> 8) & 0xff, v & 0xff)
            if out.setdefault(m.group(1), sel) != sel:
                raise FactsError('%s: %s is defined twice with different values' % (rel, m.group(1)))
    return out


MONITOR_VIF = 'rtw_cfg80211_add_monitor_if'


def _monitor_vif(text, g):
    """How many monitor vifs an adapter takes, from the driver's refusal of one more: rtw_cfg80211_add_monitor_if()
    keeps one vif pointer per adapter (pmon_ndev) and refuses an add while it is set. None when the source has no
    such function (no vif); any other way of limiting them fails closed until this reader learns it."""
    try:
        a, b = ctext.function_span(text, MONITOR_VIF)
    except ctext.CError:
        return None
    # the pointer read plainly or through an RCU or once accessor:
    # if (p->pmon_ndev), if (rcu_access_pointer(p->pmon_ndev))
    m = re.search(r'\bif\s*\(\s*(?:(?:rcu_access_pointer|rcu_dereference\w*|READ_ONCE)\s*\(\s*\w+\s*->\s*pmon_ndev\s*\)'
                  r'|\w+\s*->\s*pmon_ndev)\s*\)\s*\{[^{}]*?\bret\s*=\s*-(E[A-Z]+)\s*;[^{}]*?\bgoto\b', text[a:b])
    if not m:
        raise FactsError('%s: %s() limits the monitor vifs in a form this reader does not know' % (CFG, MONITOR_VIF))
    return {'max_per_adapter': 1, 'refusal': m.group(1), 'guard': g(a + m.start())}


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

    selectors = _cipher_selectors(root)
    a, b = _initializer(text, r'const\s+u32', 'rtw_cipher_suites')
    ciphers = []
    off = a
    for line in text[a:b].split('\n'):
        if not line.strip().startswith('#'):
            for m in re.finditer(r'\b\w+\b', line):
                if not m.group(0).startswith('WLAN_CIPHER_SUITE_'):
                    raise FactsError('%s: %s in rtw_cipher_suites is not a WLAN_CIPHER_SUITE_*' % (CFG, m.group(0)))
                ciphers.append({'name': m.group(0), 'guard': g(off + m.start()),
                                'selector': selectors.get(m.group(0))})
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
    monitor_vif = _monitor_vif(text, g)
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
        'monitor_vif': monitor_vif,
        'monitor_flags_read': sorted(read),
        'events': [events[k] for k in sorted(events)],
    }


def structural(facts):
    """All of nl80211.json is structure: it has no doc text."""
    return facts
