# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""iface.set_type: the sysfs device type follows (radiotap for monitor), a repeat changes nothing."""
from ..kernel import ARPHRD_IEEE80211_RADIOTAP, net_iface
from ._setup import a_vif

OP = 'iface.set_type'


def case_to_monitor_and_back(ctx):
    ifname = ctx.need_iface()
    ctx.need_admin()
    orig = ctx.result('iface.info', {'ifname': ifname})

    def restore():
        cur = ctx.result('iface.info', {'ifname': ifname})
        if cur['iftype'] != orig['iftype']:
            ctx.ok('link.set_state', {'ifname': ifname, 'up': False})
            ctx.ok(OP, {'ifname': ifname, 'iftype': orig['iftype']})
        ctx.ok('link.set_state', {'ifname': ifname, 'up': orig['up']})

    ctx.defer(restore)
    ctx.ok('link.set_state', {'ifname': ifname, 'up': False})
    target = 'station' if orig['iftype'] == 'monitor' else 'monitor'
    for want, was in ((target, orig['iftype']), (orig['iftype'], target)):
        env = ctx.ok(OP, {'ifname': ifname, 'iftype': want})
        radiotap = net_iface(ctx, ifname)['type'] == ARPHRD_IEEE80211_RADIOTAP
        ctx.expect(env['result']['iftype'] == want and radiotap == (want == 'monitor'),
                   'asked %s: result %s, sysfs radiotap %s' % (want, env['result']['iftype'], radiotap))
        ctx.expect(env['changed'] is True and env['previous'] == {'iftype': was},
                   '%s: changed %r, previous %r' % (want, env['changed'], env['previous']))
        again = ctx.ok(OP, {'ifname': ifname, 'iftype': want})
        ctx.expect(again['changed'] is False, 'a repeat of %s reports changed %r' % (want, again['changed']))


def case_unknown_type_is_refused(ctx):
    ctx.error(OP, {'ifname': ctx.need_iface(), 'iftype': 'mesh'}, 'invalid_argument')


def case_unprivileged_is_refused(ctx):
    ifname = ctx.need_iface()
    ctx.only_when(not ctx.cap_net_admin, 'runs without CAP_NET_ADMIN only')
    before = net_iface(ctx, ifname)['type']
    ctx.error(OP, {'ifname': ifname, 'iftype': 'monitor'}, 'permission')
    ctx.expect(net_iface(ctx, ifname)['type'] == before, 'a refused call changed the type')


def case_missing_interface(ctx):
    ctx.need_admin()
    ctx.error(OP, {'ifname': 'nosuchif99', 'iftype': 'monitor'}, 'not_found')


def case_the_monitor_vif_keeps_its_type(ctx):
    _, _, vif = a_vif(ctx)
    ctx.error(OP, {'ifname': vif, 'iftype': 'station'}, 'invalid_argument')
    ctx.expect(net_iface(ctx, vif)['type'] == ARPHRD_IEEE80211_RADIOTAP, 'a refused call changed %s' % vif)
