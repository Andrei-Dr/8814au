# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""monitor.inject: what it says it sent stands in the kernel's own counters: 20 probe requests sent with no_ack
move /sys/class/net/IF/statistics/tx_packets by at least 20 and leave tx_dropped alone; refusals send nothing."""
from ._setup import listen_freq, monitor, station

OP = 'monitor.inject'
# one probe request: broadcast RA, TA and BSSID 02:00:00:00:00:01, no body and no FCS (the hardware appends one)
PROBE = '40003c00' + 'ff' * 6 + '020000000001' * 2 + '0000'
N = 20
ARGS = {'frames': [PROBE], 'count': N, 'tx': {'no_ack': True}}


def _stat(ctx, ifname, name):
    """One of the netdev statistics, read from the kernel's own file (not through an op: the SDK has no counter
    for what a monitor transmits). None when the kernel has no such file."""
    v = ctx.read('sys/class/net/%s/statistics/%s' % (ifname, name))
    return None if v is None else int(v)


def _tx(ctx, ifname):
    """(tx_packets, tx_dropped) of IFNAME from the kernel's files."""
    tx, drop = _stat(ctx, ifname, 'tx_packets'), _stat(ctx, ifname, 'tx_dropped')
    ctx.require(tx is not None and drop is not None, 'the kernel has no statistics for %s' % ifname)
    return tx, drop


def _on_channel(ctx):
    """The interface as a monitor on a channel of its own, with CAP_NET_RAW asked for."""
    orig = monitor(ctx)
    ctx.only_when(ctx.cap_net_raw, 'needs CAP_NET_RAW')
    ctx.ok('iface.set_channel', {'ifname': ctx.ifname, 'freq': listen_freq(ctx, orig), 'width': 20})
    return ctx.ifname


def case_twenty_probes_show_in_the_interfaces_own_counters(ctx):
    """The plan goes out: sent is the whole plan, no frame was refused by the kernel, the interface's tx_packets
    moved by at least the plan, and tx_dropped did not move (nothing the driver took died on its way). A plan
    of 20 frames with no pacing is under the transmit ring: path answers send, and qdisc_bypass says what the
    kernel did with that option."""
    ifname = _on_channel(ctx)
    before = _tx(ctx, ifname)
    r = ctx.result(OP, dict(ARGS, ifname=ifname))
    after = _tx(ctx, ifname)
    ctx.expect(r['sent'] == N, 'sent %d of a plan of %d: %r' % (r['sent'], N, r))
    ctx.expect(r['errors'] == 0, 'the kernel refused %d frames (first_errno %r)' % (r['errors'], r['first_errno']))
    ctx.expect(after[0] - before[0] >= N, 'tx_packets moved %d, %d frames sent' % (after[0] - before[0], r['sent']))
    ctx.expect(after[1] == before[1], 'tx_dropped moved %d: the driver dropped what it had accepted'
               % (after[1] - before[1]))
    ctx.expect(r['path'] == 'send', 'a plan of %d frames sends one per frame, path says %r' % (N, r['path']))
    ctx.expect(isinstance(r['qdisc_bypass'], bool), 'qdisc_bypass is not a bool: %r' % (r['qdisc_bypass'],))


def case_a_plan_of_64_frames_rides_the_transmit_ring(ctx):
    """An unpaced plan of 64 frames goes out through the kernel's mapped transmit ring: path answers ring,
    the kernel took every frame, and the interface's own tx_packets moved by at least the plan."""
    ifname = _on_channel(ctx)
    before = _tx(ctx, ifname)
    r = ctx.result(OP, {'ifname': ifname, 'frames': [PROBE], 'count': 64, 'tx': {'no_ack': True}})
    after = _tx(ctx, ifname)
    ctx.expect(r['path'] == 'ring', 'a plan of 64 frames did not ride the transmit ring: path %r' % (r['path'],))
    ctx.expect(r['sent'] == 64 and r['errors'] == 0, 'the kernel refused the plan: %r' % (r,))
    ctx.expect(after[0] - before[0] >= 64, 'tx_packets moved %d for 64 frames sent'
               % (after[0] - before[0]))


def case_a_dry_run_sends_nothing(ctx):
    """The dry run answers the bytes it would send and the kernel's counters do not move."""
    ifname = _on_channel(ctx)
    before = _tx(ctx, ifname)
    env = ctx.ok(OP, {'ifname': ifname, 'frames': [PROBE]}, dry_run=True)
    ctx.expect(env['result'] is None and env['dry_run'] is True, 'not a dry-run answer: %r' % env)
    want = env['would_send'][0]
    ctx.expect(want['radiotap_hex'] and want['frame_hex'] == PROBE, 'would_send %r' % want)
    ctx.expect(want['tx']['no_ack'] is False and want['frames'] == 1, 'would_send %r' % want)
    ctx.expect(_tx(ctx, ifname) == before, 'the dry run moved the kernel counters')


def case_a_station_interface_is_refused(ctx):
    station(ctx)
    env = ctx.error(OP, {'ifname': ctx.ifname, 'frames': [PROBE]}, 'wrong_state')
    ctx.expect('iface.set_type' in (env['error'].get('hint') or ''), 'the hint does not name iface.set_type: %r'
               % env['error'].get('hint'))


def case_a_legacy_rate_of_the_band_is_refused_naming_it(ctx):
    """7000 kb/s is not one of the 12 legacy rates (1, 2, 5.5, 11, 6, 9, 12, 18, 24, 36, 48, 54 Mb/s): refused
    before anything is sent, the message naming the value."""
    _on_channel(ctx)
    env = ctx.error(OP, {'ifname': ctx.ifname, 'frames': [PROBE], 'tx': {'rate_kbps': 7000}}, 'invalid_argument')
    ctx.expect('7000' in env['error']['message'], 'the message does not name 7000: %r' % env['error']['message'])


def case_a_wider_mcs_than_the_channel_is_refused(ctx):
    """A 40 MHz MCS on the 20 MHz channel the case tuned: refused before anything is sent."""
    _on_channel(ctx)
    env = ctx.error(OP, {'ifname': ctx.ifname, 'frames': [PROBE],
                         'tx': {'mcs': {'index': 0, 'bw': 40}}}, 'invalid_argument')
    ctx.expect('40' in env['error']['message'], 'the message does not name 40: %r' % env['error']['message'])


def case_unprivileged_is_refused(ctx):
    ctx.only_when(not ctx.cap_net_raw, 'runs without CAP_NET_RAW only')
    ctx.error(OP, {'ifname': ctx.need_iface(), 'frames': [PROBE]}, 'permission')
