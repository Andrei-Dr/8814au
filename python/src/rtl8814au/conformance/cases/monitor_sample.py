# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""monitor.sample: real frames have the v1 frame shape, the channel they were heard on, and exactly the
radiotap fields monitor.profile declares; every sample accounts for itself in its capture report."""
import re
import time
import zlib

from ._setup import alone_in_monitor, listen_freq, monitor, rtaps, station

OP = 'monitor.sample'
ARGS = {'max_frames': 64, 'wait_ms': 3000}
# fields whose absence must read null: a 0 there would be a value the header never carried
NEVER_ZERO = ('freq', 'signal_dbm')
TIMED = 100


def _accounted(ctx, r, payload):
    """The sample's own capture report adds up: accounting exact, kernel_stored = frames_returned + frames_unread,
    frames_returned = the frames given, malformed = the frames without radiotap (rtap_error one word), and with
    payload off every frame with a body is cut to its radiotap header (cap_len == rtap.it_len < len) and counted
    in cut."""
    c, frames = r['capture'], r['frames']
    ctx.expect(c['accounting'] == 'exact', 'accounting %s: %s' % (c['accounting'], c))
    ctx.expect(c['kernel_stored'] == c['frames_returned'] + c['frames_unread'],
               'kernel_stored %d != frames_returned %d + frames_unread %d'
               % (c['kernel_stored'], c['frames_returned'], c['frames_unread']))
    ctx.expect(c['frames_returned'] == len(frames), 'frames_returned %d, %d frames given'
               % (c['frames_returned'], len(frames)))
    bad = [f for f in frames if f.get('rtap') is None]
    ctx.expect(c['malformed'] == len(bad), 'malformed %d, %d frames without radiotap' % (c['malformed'], len(bad)))
    words = [f.get('rtap_error') for f in bad if not re.match(r'^[a-z_]+$', f.get('rtap_error') or '')]
    ctx.expect(not words, 'rtap_error is not one word: %r' % (words[0] if words else None))
    if not payload:
        whole = [f for f in frames if f.get('rtap') and f['cap_len'] > f['rtap']['it_len']]
        ctx.expect(not whole, 'payload off, yet %d frames carry more than their radiotap header' % len(whole))
        bodies = [f for f in frames if f['len'] > f['cap_len']]
        ctx.expect(c['cut'] == len(bodies), 'cut %d, %d frames cut to their radiotap header' % (c['cut'], len(bodies)))


def _frames(ctx, ifname, **kw):
    r = ctx.result(OP, dict(ARGS, ifname=ifname, **kw))
    _accounted(ctx, r, kw.get('payload', False))
    ctx.require(r['frames'], 'no frames heard in %d ms' % ARGS['wait_ms'])
    return r['frames']


def _sampling(ctx):
    orig = monitor(ctx)
    ctx.only_when(ctx.cap_net_raw, 'needs CAP_NET_RAW')
    ctx.ok('iface.set_channel', {'ifname': ctx.ifname, 'freq': listen_freq(ctx, orig), 'width': 20})
    return ctx.ifname


def case_frame_shape(ctx):
    ifname = _sampling(ctx)
    for f in _frames(ctx, ifname):
        ctx.expect(isinstance(f['ts_ns'], int) and f['ts_ns'] > 0 and f['ts_source'] == 'kernel-rx',
                   'ts %r %r' % (f.get('ts_ns'), f.get('ts_source')))
        ctx.expect(not set(f) & {'rtap_raw', 'dot11', 'fcs_len'}, 'payload keys without payload: %s' % sorted(f))


def case_payload(ctx):
    """The raw bytes agree with the parsed header: the length field, and for a frame that carries its FCS the
    CRC-32 of the frame against fcs_ok (computed here, independent of the reader)."""
    ifname = _sampling(ctx)
    frames = _frames(ctx, ifname, payload=True)
    for f, rt in zip(frames, rtaps(ctx, frames)):
        ctx.expect(f['fcs_len'] in (0, 4), 'fcs_len %r' % f['fcs_len'])
        raw, dot11 = bytes.fromhex(f['rtap_raw']), bytes.fromhex(f['dot11'])
        ctx.expect(len(raw) >= 8 and raw[2] | raw[3] << 8 == len(raw), 'radiotap length field and bytes disagree')
        ctx.expect(len(dot11) >= 10, 'an 802.11 frame of %d bytes' % len(dot11))
        if f['fcs_len'] == 4 and f['cap_len'] == f['len']:
            good = zlib.crc32(dot11[:-4]) == int.from_bytes(dot11[-4:], 'little')
            ctx.expect(rt.get('fcs_ok') is good, 'CRC-32 says %s, fcs_ok %r' % (good, rt.get('fcs_ok')))


def case_every_frame_carries_the_channel(ctx):
    ifname = _sampling(ctx)
    alone_in_monitor(ctx)
    freq = ctx.result('iface.info', {'ifname': ifname})['freq']
    bad = [rt.get('freq') for rt in rtaps(ctx, _frames(ctx, ifname)) if rt.get('freq') != freq]
    ctx.expect(freq and not bad, 'iface.info freq %r; frames with another freq: %s' % (freq, bad[:10]))


def case_declared_fields_and_only_those(ctx):
    ifname = _sampling(ctx)
    rx = ctx.result('monitor.profile', {'ifname': ifname})['radiotap_rx']
    for rt in rtaps(ctx, _frames(ctx, ifname)):
        missing = [k for k in rx.get('always', []) if rt.get(k) is None]
        present = [k for k in rx.get('never', []) if rt.get(k) is not None]
        zeros = [k for k in NEVER_ZERO if rt.get(k) == 0]
        ctx.expect(not missing and not present and not zeros,
                   'declared always but missing %s, declared never but present %s, 0 for absent %s'
                   % (missing, present, zeros))


def case_timing_100_frames(ctx):
    """Wall and process CPU time of one 100-frame sample: a timing line with a budget, not a CPU row. Wall is the
    capture's own duration_ms; CPU is this process's time around the call. The budget comes from the run
    (--sample-budget-ms), set from the first measured run on the box."""
    ifname = _sampling(ctx)
    c0 = time.process_time()
    r = ctx.result(OP, {'ifname': ifname, 'max_frames': TIMED, 'wait_ms': 10000})
    cpu = (time.process_time() - c0) * 1000.0
    frames, wall = r['frames'], r['capture']['duration_ms']
    ctx.require(len(frames) == TIMED, 'heard %d of %d frames in 10 s: no timing' % (len(frames), TIMED))
    line = '%d frames: wall %d ms, cpu %.1f ms' % (TIMED, wall, cpu)
    budget = getattr(ctx.args, 'sample_budget_ms', None)
    ctx.require(budget is not None, 'no --sample-budget-ms: %s (reported, not checked)' % line)
    ctx.expect(wall <= budget, '%s, budget %d ms' % (line, budget))


def case_not_monitor_is_refused(ctx):
    ctx.only_when(ctx.cap_net_raw, 'needs CAP_NET_RAW')
    station(ctx)
    ctx.error(OP, dict(ARGS, ifname=ctx.ifname), 'wrong_state')


def case_a_monitor_that_is_down_is_refused(ctx):
    """A monitor whose link is down hears nothing: wrong_state before anything is opened, the hint naming
    link.set_state."""
    ctx.only_when(ctx.cap_net_raw, 'needs CAP_NET_RAW')
    monitor(ctx)
    ctx.ok('link.set_state', {'ifname': ctx.ifname, 'up': False})
    env = ctx.error(OP, dict(ARGS, ifname=ctx.ifname), 'wrong_state')
    ctx.expect('link.set_state' in (env['error'].get('hint') or ''), 'hint %r' % env['error'].get('hint'))


def case_unprivileged_is_refused(ctx):
    ctx.only_when(not ctx.cap_net_raw, 'runs without CAP_NET_RAW only')
    ctx.error(OP, dict(ARGS, ifname=ctx.need_iface()), 'permission')
