# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""monitor.sample: real frames have the v1 frame shape, the channel they were heard on, and exactly the
radiotap fields monitor.profile declares."""
from ._setup import alone_in_monitor, monitor

OP = 'monitor.sample'
ARGS = {'max_frames': 64, 'timeout_ms': 3000}


def _frames(ctx, ifname, **kw):
    r = ctx.result(OP, dict(ARGS, ifname=ifname, **kw))
    ctx.require(r['frames'], 'no frames heard in %d ms' % ARGS['timeout_ms'])
    return r['frames']


def _sampling(ctx):
    monitor(ctx)
    ctx.require(ctx.cap_net_raw, 'needs CAP_NET_RAW')
    ctx.ok('iface.set_channel', {'ifname': ctx.ifname, 'freq': 2437, 'width': 20})
    return ctx.ifname


def case_frame_shape(ctx):
    ifname = _sampling(ctx)
    for f in _frames(ctx, ifname):
        ctx.expect(isinstance(f['ts_ns'], int) and f['ts_ns'] > 0 and f['ts_source'] == 'kernel-rx',
                   'ts %r %r' % (f.get('ts_ns'), f.get('ts_source')))
        ctx.expect(not set(f) & {'rtap_raw', 'dot11', 'fcs_len'}, 'payload keys without payload: %s' % sorted(f))


def case_payload(ctx):
    ifname = _sampling(ctx)
    for f in _frames(ctx, ifname, payload=True):
        ctx.expect(f['fcs_len'] in (0, 4), 'fcs_len %r' % f['fcs_len'])
        raw, dot11 = bytes.fromhex(f['rtap_raw']), bytes.fromhex(f['dot11'])
        ctx.expect(len(raw) >= 8 and raw[2] | raw[3] << 8 == len(raw), 'radiotap length field and bytes disagree')
        ctx.expect(len(dot11) >= 10, 'an 802.11 frame of %d bytes' % len(dot11))


def case_every_frame_carries_the_channel(ctx):
    ifname = _sampling(ctx)
    alone_in_monitor(ctx)
    freq = ctx.result('iface.info', {'ifname': ifname})['freq']
    bad = [f['rtap'].get('freq') for f in _frames(ctx, ifname) if f['rtap'].get('freq') != freq]
    ctx.expect(freq and not bad, 'iface.info freq %r; frames with another freq: %s' % (freq, bad[:10]))


def case_declared_fields_and_only_those(ctx):
    ifname = _sampling(ctx)
    rx = ctx.result('monitor.profile', {'ifname': ifname})['radiotap_rx']
    for f in _frames(ctx, ifname):
        missing = [k for k in rx.get('always', []) if f['rtap'].get(k) is None]
        present = [k for k in rx.get('never', []) if f['rtap'].get(k) is not None]
        zeros = [k for k, v in f['rtap'].items() if v == 0 and k in ('freq', 'signal')]
        ctx.expect(not missing and not present and not zeros,
                   'declared always but missing %s, declared never but present %s, 0 for absent %s'
                   % (missing, present, zeros))


def case_not_monitor_is_refused(ctx):
    ifname = ctx.need_iface()
    ctx.require(ctx.result('iface.info', {'ifname': ifname})['iftype'] != 'monitor', 'the interface is a monitor')
    ctx.require(ctx.cap_net_raw, 'needs CAP_NET_RAW')
    ctx.error(OP, dict(ARGS, ifname=ifname), 'unsupported')


def case_unprivileged_is_refused(ctx):
    ctx.require(not ctx.cap_net_raw, 'runs without CAP_NET_RAW only')
    ctx.error(OP, dict(ARGS, ifname=ctx.need_iface()), 'permission')
