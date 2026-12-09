# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""monitor.profile: what is absent says so, flags follow the manifest, and `active` is never a guess."""
from ...manifest import load
from ..kernel import SYS_MOD

OP = 'monitor.profile'


def case_tsft_and_tx_status_follow_the_radiotap_facts(ctx):
    """tsft is present only when the driver's radiotap builder fills TSFT, tx_status only when the driver sends
    per-frame TX status reports (api/radiotap.json rx.fields and tx.status_reports, generated from its source)."""
    r = ctx.result(OP, {'ifname': ctx.need_iface()})
    if not _proven(ctx, load()):
        # this SDK's radiotap facts do not describe a module of no rtw_api or another MAJOR
        ctx.expect((r['tsft'], r['tx_status'], r['radiotap_rx'], r['radiotap_tx']) == ('unknown', 'unknown', None, None),
                   'the module proves no manifest of this MAJOR, yet tsft %r, tx_status %r' % (r['tsft'], r['tx_status']))
        return
    rt = load().radiotap
    fills = any(x['field'] == 'tsft' for x in rt['rx']['fields'])
    ctx.expect(r['tsft'] == ('present' if fills else 'absent'), 'tsft %r, the radiotap facts %s it'
               % (r['tsft'], 'fill' if fills else 'never fill'))
    reports = rt['tx'].get('status_reports')
    ctx.expect(reports is not None, 'api/radiotap.json has no tx.status_reports fact')
    ctx.expect(r['tx_status'] == ('present' if reports else 'absent'), 'tx_status %r, the facts list %r'
               % (r['tx_status'], reports))


def _proven(ctx, m):
    """The loaded module proves the manifest it was built from: its rtw_api has the SDK manifest's MAJOR."""
    mod = ctx.read(SYS_MOD + '/parameters/rtw_api')
    return mod is not None and mod.split('.')[0] == m.rtw_api.split('.')[0]


def case_flags_follow_the_manifest(ctx):
    """One verdict per nl80211 monitor flag (the catalog's MonitorFlag), except active (its own case): honored when
    the build reads it (monitor_flags_read) and the module proves that build, accepted_ignored when it does not
    read it, unknown when the module names no manifest."""
    m = load()
    f = ctx.result(OP, {'ifname': ctx.need_iface()})['flags']
    names = [n for n in m.schemas['MonitorFlag']['enum'] if n != 'active']
    ctx.expect(sorted(f) == sorted(m.schemas['MonitorFlag']['enum']), 'flags %s, MonitorFlag %s'
               % (sorted(f), m.schemas['MonitorFlag']['enum']))
    if not _proven(ctx, m):
        # a module that does not name the manifest it was built from (no rtw_api, or another MAJOR's): no flag
        # verdict can be proven
        odd = dict((k, f.get(k)) for k in names if f.get(k) != 'unknown')
        ctx.expect(not odd, 'the module proves no manifest of this MAJOR, yet these flags are not unknown: %s' % odd)
        return
    read = set(m.nl80211.get('monitor_flags_read', []))
    for flag in names:
        want = 'honored' if flag.upper() in read else 'accepted_ignored'
        ctx.expect(f.get(flag) == want, '%s %r, the manifest says %s (it reads %s)'
                   % (flag, f.get(flag), want, sorted(read) or 'none'))


def case_active_is_never_a_guess(ctx):
    ifname = ctx.need_iface()
    active = ctx.result(OP, {'ifname': ifname})['active']
    names = [c['name'] for c in ctx.result('counters.read', {'ifname': ifname})['counters']]
    for k, gauge in sorted(load().catalog['x-gauges'].items()):
        v = active.get(k)
        if gauge not in names:
            ctx.expect(v == 'unknown', '%s is %r without the %s gauge' % (k, v, gauge))
        else:
            ctx.expect(v in (True, False), '%s is %r with the %s gauge' % (k, v, gauge))


def case_radiotap_fields_are_declared_once(ctx):
    rx = ctx.result(OP, {'ifname': ctx.need_iface()})['radiotap_rx']
    if not _proven(ctx, load()):
        ctx.expect(rx is None, 'the module proves no manifest of this MAJOR, yet radiotap_rx %r' % (rx,))
        return
    always, never = rx.get('always', []), rx.get('never', [])
    cond = [c['field'] for c in rx.get('conditional', [])]
    every = always + never + cond
    ctx.expect(always and len(every) == len(set(every)), 'radiotap_rx %r' % rx)
    ctx.expect('freq' in always, 'freq is not declared always present: %r' % rx)
