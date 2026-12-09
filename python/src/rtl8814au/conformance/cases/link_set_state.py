# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""link.set_state: IFF_UP in sysfs follows, a repeat changes nothing, and a dry run sends nothing."""
from ..kernel import net_iface

OP = 'link.set_state'


def case_down_then_up(ctx):
    ifname = ctx.need_iface()
    ctx.need_admin()
    before = net_iface(ctx, ifname)['up']
    ctx.defer(lambda: ctx.ok(OP, {'ifname': ifname, 'up': before}))
    for up in (not before, before):
        env = ctx.ok(OP, {'ifname': ifname, 'up': up})
        now = net_iface(ctx, ifname)['up']
        ctx.expect(env['result']['up'] is up and now is up, 'asked up=%s: result %s, sysfs %s'
                   % (up, env['result']['up'], now))
        ctx.expect(env['changed'] is True and env['previous'] == {'up': not up},
                   'up=%s: changed %r, previous %r' % (up, env['changed'], env['previous']))
        again = ctx.ok(OP, {'ifname': ifname, 'up': up})
        ctx.expect(again['changed'] is False, 'a repeat of up=%s reports changed %r' % (up, again['changed']))


def case_refused_without_allow(ctx):
    ifname = ctx.need_iface()
    before = net_iface(ctx, ifname)['up']
    ctx.error(OP, {'ifname': ifname, 'up': not before}, 'invalid_argument', allow=())
    ctx.expect(net_iface(ctx, ifname)['up'] is before, 'a call refused for want of allow changed the link')


def case_dry_run_sends_nothing(ctx):
    ifname = ctx.need_iface()
    ctx.need_admin()
    before = net_iface(ctx, ifname)['up']
    ctx.defer(lambda: ctx.ok(OP, {'ifname': ifname, 'up': before}))
    env = ctx.ok(OP, {'ifname': ifname, 'up': not before}, dry_run=True)
    ctx.expect(env.get('dry_run') is True and env.get('would_send'), 'dry run envelope %r' % env)
    ctx.expect(net_iface(ctx, ifname)['up'] is before, 'a dry run changed the link')


def case_unprivileged_is_refused(ctx):
    ifname = ctx.need_iface()
    ctx.only_when(not ctx.cap_net_admin, 'runs without CAP_NET_ADMIN only')
    before = net_iface(ctx, ifname)['up']
    ctx.error(OP, {'ifname': ifname, 'up': not before}, 'permission')
    ctx.expect(net_iface(ctx, ifname)['up'] is before, 'a refused call changed the link')


def case_missing_interface(ctx):
    ctx.need_admin()
    ctx.error(OP, {'ifname': 'nosuchif99', 'up': True}, 'not_found')
