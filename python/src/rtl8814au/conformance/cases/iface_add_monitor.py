# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""iface.add_monitor: the vif appears in sysfs as a radiotap device of the adapter; a second one is busy."""
from ..kernel import ARPHRD_IEEE80211_RADIOTAP, net_iface, our_ifaces
from ._setup import VIF, fcsfail_honored, gauges

OP = 'iface.add_monitor'


def _adapter(ctx):
    ifname = ctx.need_iface()
    ctx.need_admin()
    phy = net_iface(ctx, ifname)['phy']
    vifs = [n for n, i in our_ifaces(ctx).items() if i['phy'] == phy and n != ifname]
    ctx.require(not vifs, 'the adapter has a second interface already: %s' % vifs)
    ctx.defer(lambda: ctx.ok('iface.del', {'ifname': VIF}))
    return ifname, phy


def case_add_then_repeat(ctx):
    ifname, phy = _adapter(ctx)
    env = ctx.ok(OP, {'adapter': phy, 'name': VIF})
    v = net_iface(ctx, VIF)
    ctx.expect(v is not None and v['type'] == ARPHRD_IEEE80211_RADIOTAP and v['phy'] == phy,
               'sysfs after the add: %r' % v)
    ctx.expect(env['result']['ifname'] == VIF and env['result']['iftype'] == 'monitor', 'result %r' % env['result'])
    ctx.expect(env['changed'] is True, 'changed %r' % env['changed'])
    again = ctx.ok(OP, {'adapter': phy, 'name': VIF})
    ctx.expect(again['changed'] is False, 'a repeat reports changed %r' % again['changed'])


def case_a_second_vif_is_busy(ctx):
    ifname, phy = _adapter(ctx)
    ctx.ok(OP, {'adapter': phy, 'name': VIF})
    ctx.defer(lambda: ctx.ok('iface.del', {'ifname': VIF + 'b'}))
    ctx.error(OP, {'adapter': phy, 'name': VIF + 'b'}, 'busy')
    ctx.expect(net_iface(ctx, VIF + 'b') is None, 'the refused vif exists in sysfs')


def case_with_fcsfail(ctx):
    ifname, phy = _adapter(ctx)
    if not fcsfail_honored(ctx):
        ctx.error(OP, {'adapter': phy, 'name': VIF, 'flags': ['fcsfail']}, 'unsupported')
        ctx.expect(net_iface(ctx, VIF) is None, 'a refused add created the vif')
        return
    ctx.ok(OP, {'adapter': phy, 'name': VIF, 'flags': ['fcsfail']})
    g = gauges(ctx, ifname)
    ctx.expect(g == {'mon_fcsfail_if': 0, 'mon_fcsfail_vif': 1}, 'gauges after a vif with fcsfail: %s' % g)


def case_missing_adapter(ctx):
    ctx.need_admin()
    ctx.error(OP, {'adapter': 'nosuchphy99', 'name': VIF}, 'not_found')


def case_unprivileged_is_refused(ctx):
    ctx.only_when(not ctx.cap_net_admin, 'runs without CAP_NET_ADMIN only')
    phy = net_iface(ctx, ctx.need_iface())['phy']
    ctx.error(OP, {'adapter': phy, 'name': VIF}, 'permission')
    ctx.expect(net_iface(ctx, VIF) is None, 'a refused add created the vif')


def case_an_existing_vif_with_other_flags_is_refused(ctx):
    """add_monitor of the vif that exists with other monitor flags is not a repeat: refused, the vif unchanged
    (its flags are set_monitor_flags' job)."""
    ctx.only_when(fcsfail_honored(ctx), 'the module does not honor fcsfail')
    ifname, phy = _adapter(ctx)
    ctx.ok(OP, {'adapter': phy, 'name': VIF})
    ctx.error(OP, {'adapter': phy, 'name': VIF, 'flags': ['fcsfail']}, 'invalid_argument')
    g = gauges(ctx, ifname)
    ctx.expect(g['mon_fcsfail_vif'] == 0, 'a refused add changed the vif: gauges %s' % g)
