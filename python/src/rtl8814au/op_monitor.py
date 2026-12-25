# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""monitor.profile: what this build declares about monitor mode (the capture engine, rtl8814au._capture, owns the
ring and the radiotap reader); monitor.sample: the engine's sample(), reached through the transport's packet
socket (Transport.sample), so a test transport answers it like the other kernel calls; monitor.capture: the
engine's capture(), the same way (Transport.capture), writing a new pcap or pcapng file that names the module
that captured; monitor.exchange: the transport's stream() (Transport.stream) open before the send, so the
radio's own echo and whatever answers the sent frames are heard on the same interface."""
import time

from . import _capture
from . import _exchange
from . import _inject
from . import pcap as _pcap
from .errors import Rtl8814auError
from .op_iface import _width
from .op_write import _gauges
from .ops import Result, args_check, op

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


@args_check('monitor.capture')
def _capture_args(what, args):
    """monitor.capture's refusal that reads nothing but its args and that the catalog's schema cannot state: a
    path no file can have (a NUL in it). The capture engine's own check, made before the op runs (ops.bind_call),
    so the relay takes no step for such a call either."""
    _capture.session.check_path(args['path'])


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
    """The frames of the capture file at PATH (pcap_frames()), read where the file is: on this host, or, when
    the MCP relay runs the op here, on the relay's host, which answers the frames or the refusal."""
    files = _capture.session.harvest_files()
    if files is not None:
        return files.pcap_frames(path)
    return pcap_frames(path)


def pcap_frames(path):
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


def _width_mhz(ctx, raw, ifname, what='monitor.inject'):
    """The channel width a monitor interface is tuned to, in MHz: the width word of its GET_INTERFACE, where it
    names a plain width; 20 where the interface says merely no HT; wrong_state for a shape (80+80) the rate
    bounds of the sending op cannot be read from."""
    if raw is None:
        return 20
    w = _width(ctx, raw, 'width of %s' % ifname)
    if isinstance(w, int):
        return w
    if w == '20_noht':
        return 20
    raise Rtl8814auError('wrong_state', '%s is tuned to a %s channel, and %s cannot bound a rate to '
                         'one; nothing was sent' % (ifname, w, what),
                         hint='tune a plain width first with iface.set_channel {"ifname": "%s", ...}' % ifname)


def _band_of(ctx, wiphy, freq):
    """(band key, the flags of that frequency) from the adapter's own channel table; the band of a frequency no
    band lists falls back to the frequency itself (below 3 GHz is the 2.4 GHz band) with no flags."""
    for key, band in sorted(ctx.live.channels(wiphy).items()):
        if freq in band['freqs']:
            return key, set(band['freqs'][freq]['flags'])
    return ('2ghz' if freq < 3000 else '5ghz'), set()


@args_check('monitor.inject', 'monitor.exchange')
def _tx_args(what, args):
    """The refusals of monitor.inject and monitor.exchange (WHAT) that read nothing but their bound ARGS: exactly
    one source of frames, a pcap path that can name a file, frames that are the hex of 802.11 frames, a transmit
    vector the driver can send whatever the interface is tuned to, an exchange's vector without tx.timestamp (a
    field of monitor.inject) and its match rule. ops.bind_call
    runs them before the op, so the radio host refuses such a call before its first file step (the read of the
    pcap, the window), and the relay holds the call to the same words: it takes no step for it. Answers what they
    computed, for the op (ctx.checked) and the relay to take as it is: {'frames': the 802.11 bytes of each frame
    (None for a pcap), 'tx': the vector as far as it alone tells (check_tx_shape), 'rule': an exchange's match
    rule (None for monitor.inject)}."""
    frames, pcap = args['frames'], args['pcap']
    if (frames is None) == (pcap is None):
        raise Rtl8814auError('invalid_argument', '%s takes exactly one of frames and pcap and got '
                             '%s; nothing was sent' % (what, 'both' if frames is not None else 'neither'))
    if pcap is not None and '\0' in pcap:
        # no file has such a path (the catalog's pattern lets a NUL through; open() would raise ValueError)
        raise Rtl8814auError('invalid_argument', 'pcap must be a path with no NUL in it, not %r' % (pcap,))
    dot11 = _inject.parse_frames(frames) if frames is not None else None
    ntx = _inject.check_tx_shape({} if args['tx'] is None else args['tx'])
    rule = None
    if what == 'monitor.exchange':
        if ntx['timestamp']:
            raise Rtl8814auError('invalid_argument', 'tx.timestamp is a field of monitor.inject: monitor.exchange '
                                 'times its answers from its own send clock; nothing was sent',
                                 hint='send with monitor.inject {"ifname": "%s", ..., "tx": {"timestamp": true}}'
                                 % args['ifname'])
        rule = _exchange.check_rule({} if args['match'] is None else args['match'])
    return {'frames': dot11, 'tx': ntx, 'rule': rule}


def _tx_plan(ctx, what, ifname, pcap):
    """Everything monitor.inject and monitor.exchange share before a byte goes out: the channel the interface
    is tuned to and its flags, the checked rate vector, the radiotap TX header, the whole buffers and their
    802.11 payload. Every refusal names op WHAT and sends nothing; the refusals of the args alone (_tx_args)
    were made before the op ran, and what they computed is ctx.checked: its frames, or else PCAP to read."""
    checked = ctx.checked
    i = ctx.live.iface(ifname)
    dot11 = checked['frames'] if checked['frames'] is not None else _pcap_frames(ctx, pcap)
    a = i['attrs']
    freq = a.get('NL80211_ATTR_WIPHY_FREQ')
    if freq is None:
        raise Rtl8814auError('wrong_state', '%s has no channel tuned and %s sends on the channel the '
                             'interface is tuned to; nothing was sent' % (ifname, what),
                             hint='tune it first with iface.set_channel {"ifname": "%s", "freq": <MHz>, "width": '
                                  '<MHz>}' % ifname)
    band, flags = _band_of(ctx, i['wiphy'], freq)
    width = _width_mhz(ctx, a.get('NL80211_ATTR_CHANNEL_WIDTH'), ifname, what)
    ntx = _inject.check_tx_channel(checked['tx'], band, width)
    # what the driver reads and passes over is sent all the same and counted (api/radiotap.json tx.ignored)
    for request, why in _inject.ignored_requests(ntx, dot11, width, ctx.manifest.radiotap['tx']):
        ctx.warnings.append('tx asks for %s, which the driver passes over: %s; it counts each such frame in '
                            'tx_inject_req_ignored (tx.ignored request %s)' % (request, why, request))
    header = _inject.build_tx_header(ntx)
    buffers = [header + f for f in dot11]
    _check_mtu(ctx, what, ifname, max(len(b) for b in buffers), len(header))
    return freq, flags, ntx, header, buffers, dot11


def _check_mtu(ctx, what, ifname, longest, header_len):
    """The kernel refuses a packet socket's send of more than the device's MTU (EMSGSIZE; the ring path fails
    the whole slot with EINVAL), however the plan was made: refuse it here, with the MTU and the device
    maximum read live. The hint must be one the device can follow: past the reported maximum, `ip link set
    ... mtu N` is itself refused ("mtu greater than device maximum"), so the hint caps the frame instead."""
    link = ctx.transport.link(ifname) or {}
    mtu = link.get('mtu')
    if mtu is None or longest <= mtu:
        return
    cap = link.get('max_mtu')
    if cap is not None and longest > cap:
        raise Rtl8814auError('invalid_argument', 'the longest buffer of the plan (the radiotap header and the frame) '
                             'is %d bytes and %s has MTU %d, which the kernel refuses to send more than, and the '
                             'device allows at most %d; nothing was sent' % (longest, ifname, mtu, cap),
                             hint='send frames no longer than %d bytes: %s allows at most %d and the radiotap '
                                  'header of this plan takes %d' % (cap - header_len, ifname, cap, header_len))
    hedge = '' if cap is not None else ' only if the device allows it (its maximum is not reported)'
    raise Rtl8814auError('invalid_argument', 'the longest buffer of the plan (the radiotap header and the frame) '
                         'is %d bytes and %s has MTU %d, which the kernel refuses to send more than; nothing '
                         'was sent' % (longest, ifname, mtu),
                         hint='raise it with `ip link set %s mtu %d` (as root)%s, or send shorter frames'
                         % (ifname, longest, hedge))


@op('monitor.inject')
def monitor_inject(ctx, ifname, frames=None, pcap=None, count=1, interval_ms=0, tx=None):
    freq, flags, ntx, header, buffers, dot11 = _tx_plan(ctx, 'monitor.inject', ifname, pcap)
    request = {'msg': 'inject', 'ifname': ifname, 'radiotap_hex': header.hex(), 'frame_hex': dot11[0].hex(),
               'tx': ntx, 'count': count, 'interval_ms': interval_ms, 'frames': len(dot11)}
    stamp = ntx['timestamp']
    res = ctx.write('packet', request,
                    lambda: (ctx.transport.inject(ifname, buffers, count, interval_ms, ctx.deadline, timestamp=True)
                             if stamp else ctx.transport.inject(ifname, buffers, count, interval_ms, ctx.deadline)))
    if ctx.dry_run:
        return Result(None, changed=True, previous=None)   # a full plan of frames, had it run
    total = count * len(buffers)
    if res['stopped_at_deadline']:
        ctx.warnings.append('stopped at timeout_ms: %d of %d frames sent' % (res['sent'], total))
    if stamp and len(res['tx_times_ns']) < res['sent']:
        ctx.warnings.append('%d of the %d frames the kernel accepted came back with no transmit stamp: the driver '
                            'stamps a frame when it submits the transfer that carries it, and one it dropped first '
                            'gets none' % (res['sent'] - len(res['tx_times_ns']), res['sent']))
    if flags & {'radar', 'no_ir'}:
        ctx.warnings.append('%d MHz is a radar or no-IR channel here: the frames were sent; radar detection and '
                            'the rules of the place are the operator\'s' % freq)
    pps = None if res['elapsed_ns'] == 0 else round(res['sent'] * 1e9 / res['elapsed_ns'], 1)
    answer = dict(res, pps=pps)
    answer.pop('first_send_ns')                # when the sends completed is a fact of the exchange window,
    answer.pop('last_send_ns')                 #   not a field of this answer (the schema keeps its shape)
    return Result(answer, changed=res['sent'] > 0, previous=None)


def _send_time(t0_ns, interval_ns, sent, ts_ns):
    """The host's estimated time of the send an answer is timed from: send k of the plan begins at
    T0_NS + INTERVAL_NS * k by the loop's own pacing rule, and the answer is timed from the latest of those
    at or before its receive stamp TS_NS (the first send when the stamp precedes them all)."""
    if interval_ns <= 0 or sent <= 1 or ts_ns <= t0_ns:
        return t0_ns
    return t0_ns + min((ts_ns - t0_ns) // interval_ns, sent - 1) * interval_ns


class _Window(object):
    """What the window of an exchange heard, told apart frame by frame in the kernel's time order: the echo of
    the sent frames (ourselves, nobody's answer) and the answers the rule collects, up to MAX_ANSWERS (the rest
    counted). It runs where frames are decoded: on this host in direct mode, on the relay's host for a window the
    radio host harvested (finish_exchange)."""

    def __init__(self, rule, dot11, listen_epoch, t0_epoch, window_end, interval_ns, sent, max_answers):
        self.rule, self.request, self.sent_set = rule, dot11[0], set(dot11)
        self.listen_epoch, self.t0_epoch, self.window_end = listen_epoch, t0_epoch, window_end
        self.interval_ns, self.sent, self.max_answers = interval_ns, sent, max_answers
        self.answers, self.self_count, self.self_first, self.overflow = [], 0, None, 0

    def feed(self, frame):
        payload = frame.dot11[:-frame.fcs_len] if frame.fcs_len else frame.dot11
        if payload in self.sent_set:                    # ourselves: the echo is nobody's answer
            if self.listen_epoch <= frame.ts_ns <= self.window_end:
                # the self window runs from the capture opening, not the first send: the echo of a fast frame
                # can be stamped before the send call that provoked it has returned
                self.self_count += 1
                if self.self_first is None:
                    self.self_first = frame.ts_ns
        elif (self.t0_epoch <= frame.ts_ns <= self.window_end
              and _exchange.matches(self.rule, payload, self.request)):
            if len(self.answers) < self.max_answers:
                self.answers.append({'ts_ns': frame.ts_ns,
                                     'delta_ns': frame.ts_ns - _send_time(self.t0_epoch, self.interval_ns,
                                                                          self.sent, frame.ts_ns),
                                     'frame': frame.to_json(payload=True)})
            else:
                self.overflow += 1


# The most of an exchange window the radio host holds in a relay harvest before it crosses: one ring block. A
# frame's row costs about _HEARD_ROW_BYTES on the line beside its own bytes.
HEARD_BLOCK_BYTES = _capture.session._CAPTURE_RING['block_bytes']
_HEARD_ROW_BYTES = 64


class _Heard(object):
    """The radio host's half of a window the MCP relay decodes: every frame stamped where it can count (from the
    earlier of the capture opening and the first send to the window's end), as the ring delivered it, crossing
    to the relay with SEND (a `heard` step) each time about one block of them is held, so the radio host never
    holds more. Only a frame's stamp and length are read here."""

    def __init__(self, lo, hi, send):
        self.lo, self.hi, self.send, self.frames, self.held = lo, hi, send, [], 0

    def feed(self, frame):
        if self.lo <= frame.ts_ns <= self.hi:
            self.frames.append(frame)
            self.held += len(frame.data) + _HEARD_ROW_BYTES
            if self.held >= HEARD_BLOCK_BYTES:
                self.flush()

    def flush(self):
        if self.frames:
            frames, self.frames, self.held = self.frames, [], 0
            self.send(frames)


@op('monitor.exchange')
def monitor_exchange(ctx, ifname, frames=None, pcap=None, count=1, interval_ms=0, tx=None, window_ms=200,
                     match=None, max_answers=64):
    freq, flags, ntx, header, buffers, dot11 = _tx_plan(ctx, 'monitor.exchange', ifname, pcap)
    rule = ctx.checked['rule']
    request = {'msg': 'inject', 'ifname': ifname, 'radiotap_hex': header.hex(), 'frame_hex': dot11[0].hex(),
               'tx': ntx, 'count': count, 'interval_ms': interval_ms, 'frames': len(dot11),
               'window_ms': window_ms, 'match': rule, 'max_answers': max_answers}
    # in a relay harvest the window's frames are decoded on the relay's host: here they are only gathered
    harvest = _capture.session.harvesting_now()
    # the ears open before the mouth: a capture socket hears only what arrives after it exists, and the echo
    # of a fast frame can arrive before the send call has even returned.
    cap = None if ctx.dry_run else ctx.transport.stream(ifname, store='full')
    listen_mono = time.monotonic()
    listen_epoch = time.time_ns()
    down = False
    try:
        # F-EXCH-LEAK: the capture opens before the mouth and the send is what can fail (a netdev gone, a
        # ring the kernel will not map), so the send runs inside the close: an error that escapes this call
        # must still unmap and close the socket it opened. The dry run returns through the same finally.
        res = ctx.write('packet', request,
                        lambda: ctx.transport.inject(ifname, buffers, count, interval_ms, ctx.deadline))
        if ctx.dry_run:
            return Result(None, changed=True, previous=None)   # a full plan of frames, had it run
        # The kernel's receive stamp and this host's send clock are two clocks. What is comparable is the
        # span between the pair listen_mono/listen_epoch read together just before the capture opened and
        # the transport's own stamps of its accepted sends, on the same monotonic clock listen_mono runs
        # on: mapped onto the receive clock they are the real first and last send, and the window the
        # schema promises runs between them - it opens at the first send and closes WINDOW_MS after the
        # last one, on the sends that actually happened, waits included, not on the pacing estimate. A
        # plan whose sends ran long keeps the whole window its caller asked for. delta_ns stays the
        # pacing estimate (the schema says so), now counted from the real first send.
        interval_ns = interval_ms * 1000000
        if res['sent']:
            floor_ns = int(round(listen_mono * 1e9))
            t0_epoch = listen_epoch + res['first_send_ns'] - floor_ns
            last_send = listen_epoch + res['last_send_ns'] - floor_ns
        else:
            t0_epoch = last_send = listen_epoch
        window_end = last_send + window_ms * 1000000
        if harvest:
            # the relay opens its own window with all it needs to tell the frames apart, then hears them
            files = _capture.session.harvest_files()
            files.window({'rule': rule, 'dot11': list(dot11), 'listen_epoch': listen_epoch, 't0_epoch': t0_epoch,
                          'window_end': window_end, 'interval_ns': interval_ns, 'sent': res['sent'],
                          'max_answers': max_answers})
            window = _Heard(min(listen_epoch, t0_epoch), window_end, files.heard)
        else:
            window = _Window(rule, dot11, listen_epoch, t0_epoch, window_end, interval_ns, res['sent'], max_answers)
        stopped = None
        while True:
            window_left_ms = (window_end - time.time_ns()) // 1000000
            left_ms = min(window_left_ms, int((ctx.deadline - time.monotonic()) * 1000))
            if left_ms <= 0:
                # the wait is in whole milliseconds: under one left of the window ends it, and only a window
                # with a whole one still left was cut by the call's deadline
                stopped = window_left_ms > 0
                break
            for frame in cap.frames(timeout_ms=left_ms):
                window.feed(frame)
                if frame.ts_ns > window_end:
                    break            # the kernel hands frames in time order: the window has passed
            if cap.ended == 'iface_down':
                down = True
                break
            if cap.ended != 'timeout':
                break                # max_frames cannot end this read (no frame cap); interrupted ends it too
        if stopped is None:
            stopped = not down and time.time_ns() < window_end     # the call's deadline got there first
    finally:
        if cap is not None:                        # the dry run opens no ears; every other call closes
            cap.close()                            #   them here, error or not
    end = {'res': dict((key, res[key]) for key in ('sent', 'errors', 'first_errno', 'stopped_at_deadline')),
           'total': count * len(buffers), 'freq': freq, 'radar': bool(flags & {'radar', 'no_ir'}), 'down': down,
           'stopped': stopped, 'window_ms': window_ms,
           'cut_ms': max(0, int((time.monotonic() - listen_mono) * 1000)) if stopped else None}
    if harvest:
        # the rest of the window crosses before the end is told, and after cut_ms is read: its round trip is
        # no part of the window (the frames are copies, so the closed capture does not matter)
        window.flush()
        # how the send and the window ended: the relay words the warnings over the window it was told
        end['$harvest'] = 'exchange'
        return Result(end, changed=res['sent'] > 0, previous=None)
    value, warnings = _exchange_end(end, window)
    ctx.warnings.extend(warnings)
    return Result(value, changed=res['sent'] > 0, previous=None)


def _exchange_end(end, window):
    """(the result, its warnings in order) of an exchange: WINDOW (a _Window) what its window heard, END what the
    send did and how the window ended."""
    res, warnings = end['res'], []
    if res['stopped_at_deadline']:
        warnings.append('stopped at timeout_ms: %d of %d frames sent' % (res['sent'], end['total']))
    if end['radar']:
        warnings.append('%d MHz is a radar or no-IR channel here: the frames were sent; radar detection and the '
                        'rules of the place are the operator\'s' % end['freq'])
    if end['down']:
        warnings.append('the interface went down during the window: %d answers so far' % len(window.answers))
    if end['stopped']:
        warnings.append('window_ms %d is cut to %d ms, the time left of the call\'s timeout_ms; give a larger '
                        'timeout_ms to listen longer' % (end['window_ms'], end['cut_ms']))
    if window.overflow:
        warnings.append('the rule matched %d more frames after max_answers %d: the window went on without them'
                        % (window.overflow, window.max_answers))
    return ({'sent': res['sent'], 'errors': res['errors'], 'first_errno': res['first_errno'],
             'answers': window.answers,
             'self_rx': {'heard': window.self_count > 0, 'count': window.self_count,
                         'first_ts_ns': window.self_first},
             'window_ms': end['window_ms'], 'stopped_at_deadline': end['stopped']}, warnings)


def open_window(spec, max_answers):
    """The window (a _Window) the relay's host tells the frames of a harvested exchange apart in, as the radio
    host's `window` step SPEC describes it, keeping at most MAX_ANSWERS (the client's own)."""
    return _Window(spec['rule'], spec['dot11'], spec['listen_epoch'], spec['t0_epoch'], spec['window_end'],
                   spec['interval_ns'], spec['sent'], max_answers)


def finish_exchange(doc, window):
    """(the result, the warnings that follow the radio host's) of the exchange the radio host harvested
    ({"$harvest": "exchange"}, how its send and window ended): WINDOW the _Window its frames were told apart in
    on this host as they crossed, exactly as direct mode tells them apart."""
    return _exchange_end(doc, window)
