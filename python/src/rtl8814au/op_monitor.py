# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""monitor.profile: what this build declares about monitor mode (the capture engine, rtl8814au._capture, owns the
ring and the radiotap reader); monitor.sample: the engine's sample(), reached through the transport's packet
socket (Transport.sample), so a test transport answers it like the other kernel calls; monitor.capture: the
engine's capture(), the same way (Transport.capture), writing a new pcap or pcapng file that names the module
that captured."""
import time

from . import _capture
from . import _inject
from . import pcap as _pcap
from .errors import Rtl8814auError
from .op_iface import _width
from .op_write import _gauges
from .ops import Result, op

def _flag_names(m):
    """nl80211's monitor flags (the vendored nl80211_mntr_flags), as the catalog's MonitorFlag writes them."""
    return m.schemas['MonitorFlag']['enum']


def _flags(ctx, wiphy):
    m = ctx.manifest
    match = ctx.live.match()
    read = set(m.nl80211.get('monitor_flags_read', []))
    feats = ctx.live.wiphys().get(wiphy, {}).get('NL80211_ATTR_FEATURE_FLAGS') or 0
    out = {}
    for f in _flag_names(m):
        if f == 'active' and not feats & m.value('nl80211_feature_flags', 'NL80211_FEATURE_ACTIVE_MONITOR'):
            # cfg80211 refuses ACTIVE unless the wiphy has the feature bit: the wiphy's own fact, whatever the module
            out[f] = 'refused'
        elif match in ('absent', 'not_loaded', 'other_major'):
            # no manifest of this module's API to read it from (another MAJOR describes another surface)
            out[f] = 'unknown'
        else:
            out[f] = 'honored' if f.upper() in read else 'accepted_ignored'
    return out


def _radiotap_rx(m):
    """The Rtap keys this build always, conditionally or never fills, from api/radiotap.json through x-rtap."""
    common = dict((x['field'], x['when']) for x in m.radiotap['rx']['fields'] if x['word'] == 'common')
    per_chain = any(x['word'] == 'per_chain' for x in m.radiotap['rx']['fields'])
    always, conditional, never = [], [], []
    for key, field in m.catalog['x-rtap'].items():
        if field == 'header':
            always.append(key)
        elif field == 'per_chain':
            (conditional.append({'field': key, 'condition': 'per-chain words present'}) if per_chain
             else never.append(key))
        elif field not in common:
            never.append(key)
        elif common[field] == 'always':
            always.append(key)
        else:
            conditional.append({'field': key, 'condition': common[field]})
    return {'always': always, 'conditional': conditional, 'never': never}


@op('monitor.profile')
def monitor_profile(ctx, ifname):
    i = ctx.live.iface(ifname)
    m = ctx.manifest
    _, active = _gauges(ctx, i)
    match = ctx.live.match()
    if match in ('absent', 'not_loaded', 'other_major'):
        # this SDK's api/radiotap.json describes a build of its own MAJOR: never another module's fields as facts
        ctx.warnings.append('the module %s: its radiotap fields, TX status reports and TSFT are unknown to this SDK '
                            '(radiotap_rx and radiotap_tx null, tx_status and tsft unknown)'
                            % ('reports no rtw_api' if match != 'other_major' else
                               'was built from API %s, another MAJOR than this SDK\'s %s'
                               % (ctx.live.module()['rtw_api'], m.rtw_api)))
        return {'flags': _flags(ctx, i['wiphy']), 'active': active, 'radiotap_rx': None, 'radiotap_tx': None,
                'tx_status': 'unknown', 'tsft': 'unknown', 'capture_engine': _capture.engine_info()}
    return {'flags': _flags(ctx, i['wiphy']), 'active': active, 'radiotap_rx': _radiotap_rx(m),
            'radiotap_tx': {'fields': list(m.radiotap['tx']['fields'])},
            # both from the generated api/radiotap.json: a TX status when the driver completes a frame's status
            # (skb_complete_wifi_ack), TSFT when the driver's radiotap builder writes it
            'tx_status': 'present' if m.radiotap['tx']['status_reports'] else 'absent',
            'tsft': 'present' if any(x['field'] == 'tsft' for x in m.radiotap['rx']['fields']) else 'absent',
            'capture_engine': _capture.engine_info()}



@op('monitor.sample')
def monitor_sample(ctx, ifname, max_frames=16, wait_ms=2000, payload=False):
    ctx.live.iface(ifname)
    # the call's timeout_ms bounds the whole op: the capture waits no longer than the time the call has left
    left_ms = max(1, int((ctx.deadline - time.monotonic()) * 1000))
    if left_ms < wait_ms:
        ctx.warnings.append('wait_ms %d is cut to %d ms, the time left of the call\'s timeout_ms; give a larger '
                            'timeout_ms to wait longer' % (wait_ms, left_ms))
    return ctx.transport.sample(ifname, max_frames, min(wait_ms, left_ms), payload=payload).to_json()


def _module_identity(ctx):
    """The info a pcapng interface block carries about the module that captured: the identity driver.identity
    reads (rtw_api, srcversion); a module that reports neither names nothing in the file, which is said."""
    mod = ctx.live.module()
    named = dict((key, mod[key]) for key in ('rtw_api', 'srcversion') if isinstance(mod.get(key), str))
    if not named:
        ctx.warnings.append('the module reports no rtw_api and no srcversion: the capture file names no module')
    return named


@op('monitor.capture')
def monitor_capture(ctx, ifname, path, format='pcapng', snaplen=None, duration_ms=None, max_frames=None,
                    max_bytes=None):
    ctx.live.iface(ifname)
    # the call's timeout_ms bounds the whole op: the capture runs no longer than the time the call has left.
    # Without duration_ms the other bounds could outlast the call, so the time left bounds the capture too
    left_ms = max(1, int((ctx.deadline - time.monotonic()) * 1000))
    if duration_ms is None:
        ctx.warnings.append('no duration_ms given: the capture is bounded to %d ms, the time left of the call\'s '
                            'timeout_ms; max_frames and max_bytes still end it sooner; give a larger timeout_ms '
                            'to capture longer' % left_ms)
        duration_ms = left_ms
    elif duration_ms > left_ms:
        ctx.warnings.append('duration_ms %d is cut to %d ms, the time left of the call\'s timeout_ms; give a '
                            'larger timeout_ms to capture longer' % (duration_ms, left_ms))
        duration_ms = left_ms
    return ctx.transport.capture(ifname, path, format, snaplen, duration_ms, max_frames, max_bytes,
                                 _module_identity(ctx)).to_json()


def _pcap_frames(ctx, path):
    """The 802.11 frames of the capture file at PATH, for injection: a radiotap file (link type 127) has its
    header stepped over and its FCS removed where the flags announce one, a plain 802.11 file (105) gives its
    frames as stored. Anything else the file is, the op refuses it naming what it holds."""
    got = _pcap.read(path, 'keep')     # not a capture file, or unreadable: CaptureError (invalid_argument, permission)
    if got.ended == 'file_truncated':
        raise Rtl8814auError('invalid_argument', 'cannot inject a truncated capture file: it ends inside a record '
                             'after %d frames; nothing was sent' % len(got.frames))
    if got.linktype not in (_pcap.LINKTYPE_80211, _pcap.LINKTYPE_RADIOTAP):
        raise Rtl8814auError('invalid_argument', 'the file has link type %d: monitor.inject reads a capture file '
                             'of link type 127 (radiotap) or 105 (802.11)' % got.linktype)
    out = [_inject.strip_radiotap(f.data) if got.linktype == _pcap.LINKTYPE_RADIOTAP else bytes(f.data)
           for f in got.frames]
    for n, f in enumerate(out, 1):
        if len(f) < _inject.MIN_FRAME_LEN:
            raise Rtl8814auError('invalid_argument', 'frame %d of the file is %d bytes: the shortest frame that '
                                 'can be sent is an ACK of %d' % (n, len(f), _inject.MIN_FRAME_LEN))
    if not out:
        raise Rtl8814auError('invalid_argument', 'the file holds no frames: there is nothing to send')
    return out


def _width_mhz(ctx, raw, ifname):
    """The channel width a monitor interface is tuned to, in MHz: the width word of its GET_INTERFACE, where it
    names a plain width; 20 where the interface says merely no HT; wrong_state for a shape (80+80) the rate
    bounds of monitor.inject cannot be read from."""
    if raw is None:
        return 20
    w = _width(ctx, raw, 'width of %s' % ifname)
    if isinstance(w, int):
        return w
    if w == '20_noht':
        return 20
    raise Rtl8814auError('wrong_state', '%s is tuned to a %s channel, and monitor.inject cannot bound a rate to '
                         'one; nothing was sent' % (ifname, w),
                         hint='tune a plain width first with iface.set_channel {"ifname": "%s", ...}' % ifname)


def _band_of(ctx, wiphy, freq):
    """(band key, the flags of that frequency) from the adapter's own channel table; the band of a frequency no
    band lists falls back to the frequency itself (below 3 GHz is the 2.4 GHz band) with no flags."""
    for key, band in sorted(ctx.live.channels(wiphy).items()):
        if freq in band['freqs']:
            return key, set(band['freqs'][freq]['flags'])
    return ('2ghz' if freq < 3000 else '5ghz'), set()


@op('monitor.inject')
def monitor_inject(ctx, ifname, frames=None, pcap=None, count=1, interval_ms=0, tx=None):
    i = ctx.live.iface(ifname)
    if (frames is None) == (pcap is None):
        raise Rtl8814auError('invalid_argument', 'monitor.inject takes exactly one of frames and pcap and got '
                             '%s; nothing was sent' % ('both' if frames is not None else 'neither'))
    dot11 = _inject.parse_frames(frames) if frames is not None else _pcap_frames(ctx, pcap)
    a = i['attrs']
    freq = a.get('NL80211_ATTR_WIPHY_FREQ')
    if freq is None:
        raise Rtl8814auError('wrong_state', '%s has no channel tuned and monitor.inject sends on the channel the '
                             'interface is tuned to; nothing was sent' % ifname,
                             hint='tune it first with iface.set_channel {"ifname": "%s", "freq": <MHz>, "width": '
                                  '<MHz>}' % ifname)
    band, flags = _band_of(ctx, i['wiphy'], freq)
    ntx = _inject.check_tx(tx if tx is not None else {}, band, _width_mhz(ctx, a.get('NL80211_ATTR_CHANNEL_WIDTH'),
                                                                          ifname))
    header = _inject.build_tx_header(ntx)
    buffers = [header + f for f in dot11]
    request = {'msg': 'inject', 'ifname': ifname, 'radiotap_hex': header.hex(), 'frame_hex': dot11[0].hex(),
               'tx': ntx, 'count': count, 'interval_ms': interval_ms, 'frames': len(dot11)}
    res = ctx.write('packet', request,
                    lambda: ctx.transport.inject(ifname, buffers, count, interval_ms, ctx.deadline))
    if ctx.dry_run:
        return Result(None, changed=True, previous=None)   # a full plan of frames, had it run
    total = count * len(buffers)
    if res['stopped_at_deadline']:
        ctx.warnings.append('stopped at timeout_ms: %d of %d frames sent' % (res['sent'], total))
    if flags & {'radar', 'no_ir'}:
        ctx.warnings.append('%d MHz is a radar or no-IR channel here: the frames were sent; radar detection and '
                            'the rules of the place are the operator\'s' % freq)
    pps = None if res['elapsed_ns'] == 0 else round(res['sent'] * 1e9 / res['elapsed_ns'], 1)
    return Result(dict(res, pps=pps), changed=res['sent'] > 0, previous=None)
