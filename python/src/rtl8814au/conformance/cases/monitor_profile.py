# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""monitor.profile: what is absent says so, flags follow the manifest, and `active` is never a guess."""
from ._setup import fcsfail_honored

OP = 'monitor.profile'
IGNORED = ('plcpfail', 'control', 'otherbss', 'cook')


def case_absent_things_say_absent(ctx):
    r = ctx.result(OP, {'ifname': ctx.need_iface()})
    ctx.expect((r['tx_status'], r['tsft']) == ('absent', 'absent'), 'tx_status %r tsft %r' % (r['tx_status'], r['tsft']))


def case_flags_follow_the_manifest(ctx):
    f = ctx.result(OP, {'ifname': ctx.need_iface()})['flags']
    if ctx.read('sys/module/8814au/parameters/rtw_api') is None:
        # a module that does not say which manifest it was built from: no flag verdict can be proven
        odd = dict((k, f.get(k)) for k in ('fcsfail',) + IGNORED if f.get(k) != 'unknown')
        ctx.expect(not odd, 'the module has no rtw_api, yet these flags are not unknown: %s' % odd)
        return
    want = 'honored' if fcsfail_honored(ctx) else 'accepted_ignored'
    ctx.expect(f.get('fcsfail') == want, 'fcsfail %r, the manifest says %s' % (f.get('fcsfail'), want))
    for flag in IGNORED:
        ctx.expect(f.get(flag) == 'accepted_ignored', '%s %r: the driver reads no such flag' % (flag, f.get(flag)))


def case_active_is_never_a_guess(ctx):
    ifname = ctx.need_iface()
    active = ctx.result(OP, {'ifname': ifname})['active']
    names = [c['name'] for c in ctx.result('counters.read', {'ifname': ifname})['counters']]
    for k, gauge in (('fcsfail_if', 'mon_fcsfail_if'), ('fcsfail_vif', 'mon_fcsfail_vif')):
        v = active.get(k)
        if gauge not in names:
            ctx.expect(v == 'unknown', '%s is %r without the %s gauge' % (k, v, gauge))
        else:
            ctx.expect(v in (True, False), '%s is %r with the %s gauge' % (k, v, gauge))


def case_radiotap_fields_are_declared_once(ctx):
    rx = ctx.result(OP, {'ifname': ctx.need_iface()})['radiotap_rx']
    always, never = rx.get('always', []), rx.get('never', [])
    cond = [c['field'] for c in rx.get('conditional', [])]
    every = always + never + cond
    ctx.expect(always and len(every) == len(set(every)), 'radiotap_rx %r' % rx)
    ctx.expect('freq' in always, 'freq is not declared always present: %r' % rx)
