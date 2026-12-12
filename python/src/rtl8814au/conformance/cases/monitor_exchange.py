# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""monitor.exchange on the kernel itself: one probe request out of the monitor interface and the window after
it, answered in the shape the catalog promises. The finding this case exists to record is the cheap one:
whether this radio hands back the frame it sent (self_rx). The kernel's own tx counters say the send is real;
whether the echo is heard is a property of the radio and is written down as it comes, not assumed."""
from ._setup import listen_freq, monitor, station

OP = 'monitor.exchange'
# one probe request: broadcast RA, TA and BSSID 02:00:00:00:00:01, no body and no FCS (the hardware appends one)
PROBE = '40003c00' + 'ff' * 6 + '020000000001' * 2 + '0000'
WINDOW_MS = 200
ARGS = {'frames': [PROBE], 'window_ms': WINDOW_MS}


def _tx_packets(ctx, ifname):
    """tx_packets of IFNAME from the kernel's own file (not through an op: the SDK has no counter for what a
    monitor transmits), or None when the kernel has no such file."""
    v = ctx.read('sys/class/net/%s/statistics/tx_packets' % ifname)
    return None if v is None else int(v)


def _on_channel(ctx):
    """The interface as a monitor on a channel of its own, with CAP_NET_RAW asked for."""
    orig = monitor(ctx)
    ctx.only_when(ctx.cap_net_raw, 'needs CAP_NET_RAW')
    ctx.ok('iface.set_channel', {'ifname': ctx.ifname, 'freq': listen_freq(ctx, orig), 'width': 20})
    return ctx.ifname


def case_one_probe_and_the_window_answer_the_shape_of_the_op(ctx):
    """sent is one, the lists and the self_rx report are what the schema says they are; no answer is required
    (whether anything answers our probe is the air's business) and none of what came back is an echo."""
    ifname = _on_channel(ctx)
    before = _tx_packets(ctx, ifname)
    r = ctx.result(OP, dict(ARGS, ifname=ifname))
    ctx.expect(before is not None, 'the kernel has no statistics for %s' % ifname)
    ctx.expect(r['sent'] == 1 and r['errors'] == 0, 'the probe did not go out: %r' % r)
    ctx.expect(_tx_packets(ctx, ifname) > before, 'tx_packets did not move: the send is not in the kernel\'s counters')
    ctx.expect(isinstance(r['answers'], list), 'answers is %r' % (r['answers'],))
    for a in r['answers']:
        ctx.expect(set(('ts_ns', 'delta_ns', 'frame')) <= set(a), 'an answer is not ts_ns, delta_ns, frame: %r' % (a,))
        ctx.expect(a['frame']['ts_ns'] == a['ts_ns'], 'the answer and its frame disagree on the time: %r' % (a,))
    rx = r['self_rx']
    ctx.expect(isinstance(rx['heard'], bool) and rx['count'] >= 0, 'self_rx is %r' % (rx,))
    ctx.expect((rx['first_ts_ns'] is None) == (not rx['heard']), 'self_rx contradicts itself: %r' % (rx,))


def case_self_rx_is_recorded(ctx):
    """The cheap question the next card turns on: does this radio hear the frame it sent? Written into the row
    as it comes, on whatever channel the monitor sits, with what answered; the skip is the finding, not a
    failure to run."""
    ifname = _on_channel(ctx)
    r = ctx.result(OP, dict(ARGS, ifname=ifname))
    rx = r['self_rx']
    ctx.require(False, 'self_rx: heard=%s count=%d first_ts_ns=%s; answers=%d of the window of %d ms'
                % (rx['heard'], rx['count'], rx['first_ts_ns'], len(r['answers']), WINDOW_MS))


def case_a_dry_run_sends_nothing_and_opens_nothing(ctx):
    """The dry run answers the plan it would send and the kernel's tx_packets do not move."""
    ifname = _on_channel(ctx)
    before = _tx_packets(ctx, ifname)
    env = ctx.ok(OP, {'ifname': ifname, 'frames': [PROBE]}, dry_run=True)
    ctx.expect(env['result'] is None and env['dry_run'] is True, 'not a dry-run answer: %r' % env)
    want = env['would_send'][0]
    ctx.expect(want['frame_hex'] == PROBE and want['window_ms'] == 200, 'would_send %r' % want)
    ctx.expect(want['match'] == {} and want['max_answers'] == 64, 'would_send defaults %r' % want)
    ctx.expect(_tx_packets(ctx, ifname) == before, 'the dry run moved the kernel counters')


def case_a_match_rule_that_is_not_one_is_refused_before_sending(ctx):
    """foo is not a rule key: refused before the window opens and before a byte goes out."""
    ifname = _on_channel(ctx)
    before = _tx_packets(ctx, ifname)
    env = ctx.error(OP, dict(ARGS, ifname=ifname, match={'foo': 1}), 'invalid_argument')
    ctx.expect('foo' in env['error']['message'], 'the message does not name foo: %r' % env['error']['message'])
    ctx.expect(_tx_packets(ctx, ifname) == before, 'a refused rule still sent a frame')


def case_a_station_interface_is_refused(ctx):
    station(ctx)
    env = ctx.error(OP, {'ifname': ctx.ifname, 'frames': [PROBE]}, 'wrong_state')
    ctx.expect('iface.set_type' in (env['error'].get('hint') or ''), 'the hint does not name iface.set_type: %r'
               % env['error'].get('hint'))


def case_unprivileged_is_refused(ctx):
    ctx.only_when(not ctx.cap_net_raw, 'runs without CAP_NET_RAW only')
    ctx.error(OP, {'ifname': ctx.need_iface(), 'frames': [PROBE]}, 'permission')
