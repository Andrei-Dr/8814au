# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""iface.set_monitor_flags: fcsfail on and off moves the adapter's own gauge and not the vif's; a module whose
manifest does not read the flag refuses it before anything is sent."""
from ..kernel import net_iface, our_ifaces
from ._setup import VIF, a_vif, fcsfail_honored, gauges, listen_freq, monitor, rtaps, station

OP = 'iface.set_monitor_flags'
SAMPLE = {'max_frames': 200, 'wait_ms': 5000}


def _bad_fcs(ctx, ifname):
    """How many sampled frames on IFNAME carry a bad FCS, of how many."""
    frames = ctx.result('monitor.sample', dict(SAMPLE, ifname=ifname))['frames']
    return sum(1 for rt in rtaps(ctx, frames) if rt.get('fcs_ok') is False), len(frames)


def case_bad_fcs_frames_only_where_asked(ctx):
    """With fcsfail off on the adapter's interface and on for its vif, no CRC-bad frame reaches the interface
    while the vif asks for them, and the two gauges say so. (A module that does not honor the flag makes no
    claim about CRC-bad frames; the case needs one that does.)"""
    orig = monitor(ctx)
    ifname = ctx.ifname
    ctx.only_when(ctx.cap_net_raw, 'needs CAP_NET_RAW')
    ctx.only_when(fcsfail_honored(ctx), 'the module does not honor fcsfail')
    ctx.ok('iface.set_channel', {'ifname': ifname, 'freq': listen_freq(ctx, orig), 'width': 20})
    ctx.ok(OP, {'ifname': ifname, 'flags': []})
    phy = net_iface(ctx, ifname)['phy']
    ctx.require(not [n for n, i in our_ifaces(ctx).items() if i['phy'] == phy and n != ifname],
                'the adapter has a second interface already')
    ctx.defer(lambda: ctx.ok('iface.del', {'ifname': VIF}))
    ctx.ok('iface.add_monitor', {'adapter': phy, 'name': VIF, 'flags': ['fcsfail']})
    ctx.ok('link.set_state', {'ifname': VIF, 'up': True})
    g = gauges(ctx, ifname)
    ctx.expect(g == {'mon_fcsfail_if': 0, 'mon_fcsfail_vif': 1}, 'gauges %s' % g)
    bad, n = _bad_fcs(ctx, ifname)
    ctx.require(n, 'no frames heard on %s' % ifname)
    ctx.expect(bad == 0, '%d of %d frames on %s carry a bad FCS, which it did not ask for' % (bad, n, ifname))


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
    station(ctx)
    ctx.error(OP, {'ifname': ctx.ifname, 'flags': []}, 'wrong_state')


def case_unprivileged_is_refused(ctx):
    ctx.only_when(not ctx.cap_net_admin, 'runs without CAP_NET_ADMIN only')
    ctx.error(OP, {'ifname': ctx.need_iface(), 'flags': []}, 'permission')


def case_the_vif_needs_a_module_that_reads_fcsfail(ctx):
    ctx.only_when(not fcsfail_honored(ctx), 'the module honors fcsfail')
    _, _, vif = a_vif(ctx)
    ctx.error(OP, {'ifname': vif, 'flags': []}, 'unsupported')
