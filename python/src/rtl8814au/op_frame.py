# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""iface.send_frame: one caller-supplied management frame through cfg80211's own transmit path
(NL80211_CMD_FRAME), and the TX status cfg80211 reports for it.

The op refuses before sending only what the kernel itself refuses from the live wiphy and interface (the TX frame
types the wiphy lists for the interface's type, cfg80211's length floor, the frequency, the wiphy's off-channel
flag for a wait, the wait's maximum); it reads no frame byte past the first two and changes none. A frequency
other than the interface's goes out with OFFCHANNEL_TX_OK where the wiphy advertises off-channel transmit, and
with the frequency alone where it does not: the driver's answer comes back. The status
event is multicast on nl80211's mlme group, so the op's own socket joins it before the frame is sent: the
driver can report the status before the reply naming the cookie arrives."""
import errno

from .errors import Rtl8814auError
from .op_write import _iftype
from .ops import Result, op
from .transport import TransportError

CMD = 'NL80211_CMD_FRAME'
# cfg80211_mlme_mgmt_tx refuses a frame shorter than this (net/wireless/mlme.c)
MIN_LEN = 25
# the frame control field's type and subtype bits (include/linux/ieee80211.h), as the wiphy lists its TX frame types
FCTL_FTYPE, FCTL_STYPE, FTYPE_MGMT = 0x000c, 0x00f0, 0x0000
INJECT = 'monitor.inject'


def _refused(code, msg, hint=None):
    return Rtl8814auError(code, msg + '; nothing was sent', hint=hint)


def _types(ft):
    return ', '.join('0x%02x' % x for x in sorted(ft)) or 'none'


def _check_bytes(frame):
    """The frame's length against cfg80211's floor and its type, a management frame; no other byte is read.
    Answers the type and subtype bits of its frame control field."""
    if len(frame) < MIN_LEN:
        raise _refused('invalid_argument', 'a frame of %d octets is shorter than the %d cfg80211 takes'
                       % (len(frame), MIN_LEN), hint='give the whole frame, without its FCS')
    fc = frame[0] | frame[1] << 8
    if fc & FCTL_FTYPE != FTYPE_MGMT:
        raise _refused('invalid_argument', 'the frame is not a management frame (its type is %d), and cfg80211 sends '
                       'only management frames on this path' % ((fc & FCTL_FTYPE) >> 2))
    return fc & (FCTL_FTYPE | FCTL_STYPE)


def _check_types(ctx, ifname, i, kind, wiphy):
    """The frame's type and subtype KIND against the TX frame types the wiphy lists for the interface's type."""
    types = wiphy.get('NL80211_ATTR_TX_FRAME_TYPES')
    if types is None:
        raise _refused('unsupported', 'this adapter\'s wiphy lists no TX frame types (NL80211_ATTR_TX_FRAME_TYPES), '
                       'so cfg80211 takes no management frame from it',
                       hint='adapter.capabilities shows what the adapter offers')
    allowed = types.get(_iftype(ctx.manifest, i['iftype']), [])
    if not allowed:
        hint = None
        if i['iftype'] == 'monitor':
            hint = ('a monitor interface sends frames by injection, another path: %s; or make the interface a '
                    'station first with iface.set_type' % INJECT)
        raise _refused('wrong_state', '%s is a %s interface, for which the wiphy lists no TX frame type'
                       % (ifname, i['iftype']), hint=hint)
    if kind not in allowed:
        raise _refused('invalid_argument', 'the frame\'s type 0x%02x is not among the TX frame types the wiphy lists '
                       'for a %s interface' % (kind, i['iftype']),
                       hint='the wiphy lists for a %s interface: %s' % (i['iftype'], _types(allowed)))


def _check_channel(ctx, i, freq, wait_ms, wiphy):
    """The frequency against the adapter's channels, and the wait against the wiphy's off-channel flag and maximum:
    (attrs, freq_mhz, off_channel). OFFCHANNEL_TX_OK goes with a frequency other than the interface's only where the
    wiphy advertises it (nl80211_tx_mgmt refuses the flag elsewhere); without it the frequency alone goes to the
    driver, as nl80211_tx_mgmt passes it on with no off-channel test."""
    on = i['attrs'].get('NL80211_ATTR_WIPHY_FREQ')
    if freq is not None:
        chans = dict((f, c) for b in ctx.live.channels(i['wiphy']).values() for f, c in b['freqs'].items())
        usable = sorted(f for f, c in chans.items() if not c['disabled'])
        hint = 'omit freq to send on the interface\'s channel; its usable channels now (adapter.capabilities): %s' % (
            ', '.join(str(f) for f in usable))
        if freq not in chans:
            raise _refused('invalid_argument', '%d MHz is no channel of this adapter' % freq, hint)
        if chans[freq]['disabled']:
            raise _refused('invalid_argument', '%d MHz is disabled under the regulatory domain in force' % freq, hint)
    else:
        freq = on
    flag = bool(wiphy.get('NL80211_ATTR_OFFCHANNEL_TX_OK'))
    off = flag and freq is not None and on is not None and freq != on
    if wait_ms is not None and not flag:
        raise _refused('unsupported', 'this adapter\'s wiphy does not advertise NL80211_ATTR_OFFCHANNEL_TX_OK, so '
                       'cfg80211 refuses a wait (wait_ms)', hint='omit wait_ms')
    most = wiphy.get('NL80211_ATTR_MAX_REMAIN_ON_CHANNEL_DURATION')
    if wait_ms is not None and most is not None and wait_ms > most:
        raise _refused('invalid_argument', 'a wait of %d ms, and this adapter\'s wiphy waits at most %d '
                       '(MAX_REMAIN_ON_CHANNEL_DURATION)' % (wait_ms, most), hint='give wait_ms of at most %d' % most)
    attrs = {}
    if freq is not None:
        attrs['NL80211_ATTR_WIPHY_FREQ'] = freq
    if off:
        attrs['NL80211_ATTR_OFFCHANNEL_TX_OK'] = True
    if wait_ms is not None:
        attrs['NL80211_ATTR_DURATION'] = wait_ms
    return attrs, freq, off


def _hint(e):
    if e.errno == errno.EBUSY:
        e.hint = 'the driver or cfg80211 is busy with another transmit or channel: retry'
    elif e.errno == errno.ENOTCONN:
        e.hint = ('cfg80211 sends this frame only on an interface with the link it needs (ENOTCONN): link the '
                  'interface first, or send a frame it takes without one')
    elif e.errno == errno.EINVAL:
        e.hint = 'cfg80211 or the driver refused the frame as given (EINVAL); the extack, when any, says why'


@op('iface.send_frame')
def iface_send_frame(ctx, ifname, frame, freq=None, wait_ms=None, dont_wait_for_ack=False):
    live = ctx.live
    i = live.refresh_iface(ifname) or live.iface(ifname)
    raw = bytes.fromhex(frame)
    wiphy = live.wiphys().get(i['wiphy'], {})
    # the frame's own bytes, then the channel, then the wiphy's frame types: each refusal names its first cause
    kind = _check_bytes(raw)
    extra, freq_mhz, off = _check_channel(ctx, i, freq, wait_ms, wiphy)
    _check_types(ctx, ifname, i, kind, wiphy)
    attrs = {'NL80211_ATTR_IFINDEX': i['ifindex'], 'NL80211_ATTR_FRAME': raw}
    attrs.update(extra)
    if dont_wait_for_ack:
        attrs['NL80211_ATTR_DONT_WAIT_FOR_ACK'] = True
    shown = dict(attrs, NL80211_ATTR_FRAME=frame.lower())
    result = {'ifname': ifname, 'len': len(raw), 'freq_mhz': freq_mhz, 'off_channel': off, 'wait_ms': wait_ms,
              'status_requested': not dont_wait_for_ack, 'cookie': None, 'acked': None}
    if ctx.dry_run:
        ctx.write('nl80211', {'cmd': CMD, 'attrs': shown}, lambda: None)
        return Result(result, changed=True, previous=None)
    # joined to the mlme group as it opens, before the frame: the status can beat the reply naming the cookie
    sub = ctx.transport.frame_tx()
    try:
        try:
            reply = ctx.write('nl80211', {'cmd': CMD, 'attrs': shown},
                              lambda: sub.request(CMD, attrs, ctx.deadline))
        except TransportError as e:
            _hint(e)
            raise
        if dont_wait_for_ack:
            return Result(result, changed=True, previous=None)
        cookie = next((m['attrs']['NL80211_ATTR_COOKIE'] for m in reply or []
                       if 'NL80211_ATTR_COOKIE' in m['attrs']), None)
        if cookie is None:
            raise Rtl8814auError('kernel', 'the kernel took the frame and its reply named no cookie, so its TX status '
                                 'cannot be told from another frame\'s',
                                 hint='a bug of the SDK or the kernel: report it with this message')
        acked = sub.status(cookie, i['ifindex'], ctx.deadline)
    finally:
        sub.close()
    if acked is None:
        raise Rtl8814auError('timeout', 'no TX status for the frame of cookie %d on %s within the call\'s timeout; it '
                             'was handed to the driver and may still go out' % (cookie, ifname), retryable=False,
                             hint='a retry sends another frame; give the op more time (timeout_ms, --timeout-ms) to '
                             'wait for this one\'s status')
    result.update(cookie=cookie, acked=acked)
    return Result(result, changed=True, previous=None)
