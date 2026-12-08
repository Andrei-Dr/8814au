# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""iface.set_monitor_flags: fcsfail on and off moves the adapter's own gauge and not the vif's; a module whose
manifest does not read the flag refuses it before anything is sent."""
from ._setup import fcsfail_honored, gauges, monitor

OP = 'iface.set_monitor_flags'


def case_fcsfail_on_then_off(ctx):
    monitor(ctx)
    ifname = ctx.ifname
    if not fcsfail_honored(ctx):
        ctx.error(OP, {'ifname': ifname, 'flags': ['fcsfail']}, 'unsupported')
        return
    ctx.defer(lambda: ctx.ok(OP, {'ifname': ifname, 'flags': []}))
    vif = gauges(ctx, ifname)['mon_fcsfail_vif']
    for flags, want in ((['fcsfail'], 1), ([], 0)):
        env = ctx.ok(OP, {'ifname': ifname, 'flags': flags})
        g = gauges(ctx, ifname)
        ctx.expect(env['result']['flags'] == flags, 'asked %s, result %s' % (flags, env['result']['flags']))
        ctx.expect(g == {'mon_fcsfail_if': want, 'mon_fcsfail_vif': vif}, 'asked %s: gauges %s' % (flags, g))
        active = env['result']['active'].get('fcsfail_if')
        ctx.expect(active is bool(want), 'asked %s: active.fcsfail_if %r' % (flags, active))
        again = ctx.ok(OP, {'ifname': ifname, 'flags': flags})
        ctx.expect(again['changed'] is False, 'a repeat of %s reports changed %r' % (flags, again['changed']))


def case_unknown_flag_is_refused(ctx):
    ctx.error(OP, {'ifname': ctx.need_iface(), 'flags': ['cook']}, 'invalid_argument')


def case_not_monitor_is_refused(ctx):
    ifname = ctx.need_iface()
    ctx.need_admin()
    ctx.require(ctx.result('iface.info', {'ifname': ifname})['iftype'] != 'monitor', 'the interface is a monitor')
    ctx.error(OP, {'ifname': ifname, 'flags': []}, 'unsupported')


def case_unprivileged_is_refused(ctx):
    ctx.require(not ctx.cap_net_admin, 'runs without CAP_NET_ADMIN only')
    ctx.error(OP, {'ifname': ctx.need_iface(), 'flags': []}, 'permission')
