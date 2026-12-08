# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""iface.set_channel: a monitor interface reads back the channel it was given; bad requests are refused."""
from ._setup import monitor

OP = 'iface.set_channel'


def _set(ctx, ifname, before, args):
    env = ctx.ok(OP, dict(args, ifname=ifname))
    info = ctx.result('iface.info', {'ifname': ifname})
    ctx.expect(env['result']['freq'] == args['freq'] and info['freq'] == args['freq'],
               'asked %s: result %s, iface.info %s' % (args, env['result'], info.get('freq')))
    ctx.expect(env['result']['width'] == args.get('width', 20), 'asked %s: width %s' % (args, env['result']['width']))
    ctx.expect(env['previous'].get('freq') == before.get('freq'),
               'previous %r, before %r' % (env['previous'], before.get('freq')))
    again = ctx.ok(OP, dict(args, ifname=ifname))
    ctx.expect(again['changed'] is False, 'a repeat of %s reports changed %r' % (args, again['changed']))
    return info


def case_2ghz_20mhz(ctx):
    monitor(ctx)
    ifname = ctx.ifname
    before = ctx.result('iface.info', {'ifname': ifname})
    freq = 2412 if before.get('freq') == 2437 else 2437
    _set(ctx, ifname, before, {'freq': freq, 'width': 20})


def case_5ghz_80mhz(ctx):
    monitor(ctx)
    ifname = ctx.ifname
    before = ctx.result('iface.info', {'ifname': ifname})
    _set(ctx, ifname, before, {'freq': 5180, 'width': 80, 'center_freq1': 5210})


def case_width_outside_the_schema_is_refused(ctx):
    ctx.error(OP, {'ifname': ctx.need_iface(), 'freq': 2437, 'width': 30}, 'invalid_argument')


def case_frequency_without_a_channel_is_refused(ctx):
    monitor(ctx)
    ctx.error(OP, {'ifname': ctx.ifname, 'freq': 2300}, 'invalid_argument')


def case_not_monitor_is_refused(ctx):
    ifname = ctx.need_iface()
    ctx.need_admin()
    info = ctx.result('iface.info', {'ifname': ifname})
    ctx.require(info['iftype'] != 'monitor', 'the interface is a monitor already')
    ctx.error(OP, {'ifname': ifname, 'freq': 2437}, 'unsupported')


def case_unprivileged_is_refused(ctx):
    ctx.require(not ctx.cap_net_admin, 'runs without CAP_NET_ADMIN only')
    ctx.error(OP, {'ifname': ctx.need_iface(), 'freq': 2437}, 'permission')
