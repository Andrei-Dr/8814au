# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""iface.del: a monitor vif leaves sysfs; deleting it again changes nothing (the op is idempotent)."""
from ..kernel import net_iface, our_ifaces
from ._setup import VIF

OP = 'iface.del'


def case_delete_a_vif_twice(ctx):
    ifname = ctx.need_iface()
    ctx.need_admin()
    phy = net_iface(ctx, ifname)['phy']
    ctx.require(not [n for n, i in our_ifaces(ctx).items() if i['phy'] == phy and n != ifname],
                'the adapter has a second interface already')
    ctx.defer(lambda: ctx.ok(OP, {'ifname': VIF}))
    ctx.ok('iface.add_monitor', {'adapter': phy, 'name': VIF})
    env = ctx.ok(OP, {'ifname': VIF})
    ctx.expect(net_iface(ctx, VIF) is None, 'the vif is still in sysfs')
    ctx.expect(env['result'] == {'ifname': VIF, 'deleted': True} and env['changed'] is True,
               'result %r changed %r' % (env['result'], env['changed']))
    again = ctx.ok(OP, {'ifname': VIF})
    ctx.expect(again['result']['deleted'] is False and again['changed'] is False,
               'a repeat: result %r changed %r' % (again['result'], again['changed']))


def case_unprivileged_is_refused(ctx):
    ifname = ctx.need_iface()
    ctx.only_when(not ctx.cap_net_admin, 'runs without CAP_NET_ADMIN only')
    ctx.error(OP, {'ifname': ifname}, 'permission')
    ctx.expect(net_iface(ctx, ifname) is not None, 'a refused delete removed the interface')
