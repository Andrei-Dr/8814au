# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""What a capture hands out: blocks of the ring, and the frames in them."""
from .. import radiotap
from ..errors import CaptureError
from ..radiotap import RadiotapError
from . import macrx
from ._py import NO_SIGNAL_AMPDU, no_signal

__all__ = ['Block', 'Frame', 'PyFrame', 'CaptureReport', 'SampleResult', 'CaptureFile']


class Frame(object):
    """One received frame. It owns a copy of its stored bytes and stays valid forever.

    ts_ns        when the frame reached the capture socket, nanoseconds since the epoch (the kernel's clock,
                 not the air's: ts_source says so)
    len          bytes of the frame on the interface: radiotap header + 802.11 frame, with the FCS when the
                 header says the FCS is included
    cap_len      bytes of it this capture stored; less than len when the capture cut it
    data         the stored bytes
    rtap         the radiotap fields, a read-only mapping with the catalog's keys, or None when the header
                 cannot be followed (rtap_error then says why). Nothing is decoded until this is read; the
                 frame keeps what it found, and a key is decoded when it is read.
    rtap_raw, dot11   the header and the 802.11 bytes as delivered
    fcs_len      4 when the header says the frame carries its FCS, else 0

    The contract is these attributes. A frame is not a tuple and is to be treated as read-only. The class a
    capture hands out is a subclass of this one (which one depends on whether the C helper serves it).
    """
    __slots__ = ()
    ts_source = 'kernel-rx'
    _apply = None               # what reads the raw radiotap record for this class's frames, if not Python

    def _found(self):
        try:
            return self._rtap
        except AttributeError:
            pass
        try:
            found = radiotap.parse_rx(self.data)
            found._apply = self._apply
            self._rtap = found
        except RadiotapError as error:
            # kept without its traceback: that leads back to this frame, and a frame held in such a cycle
            # would live until the collector ran (for a frame the C helper made, for good)
            self._rtap = error.with_traceback(None)
        return self._rtap

    @property
    def rtap(self):
        found = self._found()
        return None if found.__class__ is RadiotapError else found

    @property
    def rtap_error(self):
        found = self._found()
        return found.reason if found.__class__ is RadiotapError else None

    def _header_len(self):
        try:
            return radiotap.length(self.data)
        except RadiotapError:
            return len(self.data)           # not a header that can be told from what follows it

    @property
    def rtap_raw(self):
        return self.data[:self._header_len()]

    @property
    def dot11(self):
        return self.data[self._header_len():]

    @property
    def fcs_len(self):
        rtap = self.rtap
        return 4 if rtap is not None and rtap['fcs_included'] else 0

    def to_json(self, payload=False):
        """The catalog's Frame. payload=True adds the bytes, as hex."""
        rtap = self.rtap
        doc = {'ts_ns': self.ts_ns, 'ts_source': self.ts_source, 'len': self.len, 'cap_len': self.cap_len,
               'rtap': None if rtap is None else rtap.to_dict()}
        if rtap is None:
            doc['rtap_error'] = self.rtap_error
        if payload:
            n = self._header_len()
            doc['rtap_raw'] = self.data[:n].hex()
            doc['dot11'] = self.data[n:].hex()
            doc['fcs_len'] = self.fcs_len
        return doc

    def __repr__(self):
        return '<Frame ts_ns=%d len=%d cap_len=%d>' % (self.ts_ns, self.len, self.cap_len)


class PyFrame(Frame):
    """The frame the pure-Python path makes."""
    __slots__ = ('ts_ns', 'len', 'cap_len', 'data', '_rtap')


_HELPER_FRAMES = {}


def helper_frame(base, apply=None):
    """The frame class for a C helper whose storage type is base (its FrameBase): the same contract as
    PyFrame, with the four values and the place for the radiotap fields held by the helper's type. The
    public attributes of such a frame cannot be set. apply is the helper's reader of the raw radiotap record,
    when it serves that too: the frames' full rtap is then read through it."""
    try:
        return _HELPER_FRAMES[base, apply]
    except KeyError:
        pass

    class CFrame(base, Frame):
        """The frame the C helper makes."""
        __slots__ = ()
        _apply = None if apply is None else staticmethod(apply)

    _HELPER_FRAMES[base, apply] = CFrame
    return CFrame


class Block(object):
    """One closed block of the ring. It is the consumer's from the moment it is handed out until the capture
    moves on to the next one; after that nothing taken from it can be read.

    seq           the kernel's sequence number of the block (they rise by 1)
    frames        frames in the block
    used          bytes of the block in use
    timed_out     closed by the retire timer, not because it was full
    losing        the kernel dropped frames since the counters were last read
    ts_first_ns, ts_last_ns   when its first and last frame reached the socket
    lost_before   frames the kernel is known to have dropped since the previous block was handed out (its
                  count carries no time: the first block read after a drop reports all that is known)
    """
    __slots__ = ('seq', 'frames', 'used', 'timed_out', 'losing', 'ts_first_ns', 'ts_last_ns', 'lost_before',
                 'base', '_lease', '_views')

    def __init__(self, seq, frames, used, timed_out, losing, ts_first_ns, ts_last_ns, lost_before, base, lease,
                 views):
        self.seq = seq
        self.frames = frames
        self.used = used
        self.timed_out = timed_out
        self.losing = losing
        self.ts_first_ns = ts_first_ns
        self.ts_last_ns = ts_last_ns
        self.lost_before = lost_before
        self.base = base                # where the block starts in the ring
        self._lease = lease             # the engine's own view of the whole ring, writable: never a consumer's
        self._views = views             # every view handed out, so the release can end each one

    def view(self):
        """The block's used bytes, read-only, without a copy. Valid until the block is released: any read
        after that raises ValueError, and a slice kept past the release is refused there (ViewHeld)."""
        if self._views is None:
            raise CaptureError('unavailable', 'zero-copy views need CPython with its reference counts; copy '
                               'the bytes instead')
        try:
            # recorded before it is returned, so that no view exists that the release does not know
            self._views.append(self._lease[self.base:self.base + self.used].toreadonly())
        except ValueError:
            raise CaptureError('invalid_argument', 'block %d was released; its bytes can no longer be read'
                               % self.seq) from None
        return self._views[-1]



class CaptureReport(object):
    """What a capture did, in numbers that can be checked against each other.

    ended             why it stopped: max_frames, timeout, duration, max_bytes, iface_down or interrupted
    duration_ms       how long it ran
    kernel_stored     frames that passed the filter and got a place in the ring
    kernel_dropped    frames that passed the filter and found the ring full
    ring_freezes      times the kernel ran into a block the reader had not given back
    frames_returned   frames handed to the caller
    frames_unread     frames stored and not handed out (the capture ended first)
    accounting        exact when kernel_stored == frames_returned + frames_unread could be shown, else inexact;
                      the numbers are as measured either way, never adjusted
    cut               returned frames with fewer bytes stored than they had (cap_len < len)
    malformed         returned frames whose radiotap header could not be followed. A sample decodes every
                      frame and counts each one it cannot decode; a capture into a file decodes nothing and
                      counts the frames whose stored bytes do not begin a radiotap header at all
    filter, snaplen   what the kernel was told to keep
    ring              the geometry that ran
    engine            which implementation served the capture (engine_info() when it opened)
    netdev_rx_dropped_delta
                      frames the interface itself dropped while the capture ran (its backlog was full), which no
                      capture socket ever sees: the interface's rx_dropped counter at the close minus at the open,
                      not its count since boot. None when the counter could not be read or went back
    no_signal         returned frames whose radiotap header names no signal field (no dBm antenna signal, no
                      per-chain one), read from its presence words alone: {frames, ampdu, unknown}, ampdu +
                      unknown == frames. ampdu: those that carry an A-MPDU status, a first MPDU whose PHY
                      status gave no bandwidth and, with rtw_mon_ampdu_reuse=1, the MPDUs matched to one.
                      unknown: the rest. At rtw_mon_ampdu_reuse=0 that is mostly the later MPDUs of A-MPDUs
                      (the hardware gives a PHY status to the first only, and the driver does not guess which
                      A-MPDU a later one belongs to; reuse=1 is the opt-in that groups them and gives them the
                      first one's signal); the rest came without a PHY status or decoded no signal, which the
                      header does not tell apart. Frames whose header is not all
                      stored or cannot be followed are in none. None for a stream (it looks at no frame)
    mac_received, mac_fifo_dropped, mac_reads
                      the MAC's own receive counts of the capture's window (macrx): frames it received intact,
                      frames it dropped with its receive FIFO full, and the driver's reads of them in between.
                      None when they cannot be had (completeness_unavailable says why)
    completeness      kernel_stored / mac_received as measured, never clamped; None with the reason in
    completeness_unavailable ({code, reason}) when it cannot be had

    Beyond the catalog's CaptureReport, on the object only: max_block_hold_ms (the longest the reader kept a
    block), blocks, blocks_timed_out, and netdev_rx_dropped (the 1.0.0 name of netdev_rx_dropped_delta).
    """
    __slots__ = ('ended', 'duration_ms', 'frames_returned', 'frames_unread', 'kernel_stored', 'kernel_dropped',
                 'ring_freezes', 'cut', 'malformed', 'accounting', 'filter', 'snaplen', 'ring', 'engine',
                 'netdev_rx_dropped_delta', 'no_signal') + macrx.FIELDS + (
                 'max_block_hold_ms', 'blocks', 'blocks_timed_out')
    _CATALOG = __slots__[:16 + len(macrx.FIELDS)]

    @property
    def netdev_rx_dropped(self):
        """The 1.0.0 name of netdev_rx_dropped_delta: the same value."""
        return self.netdev_rx_dropped_delta

    @classmethod
    def of(cls, ring, ended, duration_ms, cut, malformed, filter, snaplen, engine, no_signal=None):
        """The report of a closed ring, with what was counted over its returned frames."""
        self = cls()
        self.no_signal = no_signal
        self.ended = ended
        self.duration_ms = duration_ms
        self.frames_returned = ring.frames_returned
        self.frames_unread = ring.frames_unread
        self.kernel_stored = ring.kernel_stored
        self.kernel_dropped = ring.kernel_dropped
        self.ring_freezes = ring.ring_freezes
        self.cut = cut
        self.malformed = malformed
        self.accounting = ring.accounting
        self.filter = filter
        self.snaplen = snaplen
        self.ring = {'block_bytes': ring.block_bytes, 'blocks': ring.blocks, 'retire_ms': ring.retire_ms}
        self.engine = engine
        self.max_block_hold_ms = ring.max_block_hold_ms
        self.blocks = ring.blocks_seen
        self.blocks_timed_out = ring.blocks_timed_out
        self.netdev_rx_dropped_delta = ring.netdev_rx_dropped
        for key, value in macrx.fields(ring.mac_window, self.kernel_stored, filter).items():
            setattr(self, key, value)
        return self

    def to_json(self):
        """The catalog's CaptureReport: its keys and no others."""
        return dict((key, getattr(self, key)) for key in self._CATALOG)

    def __repr__(self):
        return 'CaptureReport(%r)' % (self.to_json(),)


class Tally(object):
    """The numbers of a closed ring that CaptureReport.of reads, kept apart from the ring: what the radio host's
    half of a relayed capture sends with its frames, so the report is built on the other host from the same
    numbers (to_json() and from_json() are that wire form)."""
    __slots__ = ('frames_returned', 'frames_unread', 'kernel_stored', 'kernel_dropped', 'ring_freezes',
                 'accounting', 'block_bytes', 'blocks', 'retire_ms', 'max_block_hold_ms', 'blocks_seen',
                 'blocks_timed_out', 'netdev_rx_dropped', 'mac_window')

    @classmethod
    def of(cls, ring):
        self = cls()
        for key in cls.__slots__:
            setattr(self, key, getattr(ring, key))
        return self

    def to_json(self):
        return dict((key, getattr(self, key)) for key in self.__slots__)

    # the numbers a closed ring counts: whole numbers of 0 or more, the interface's drops when it could read them,
    # and how its accounting came out
    _COUNTS = ('frames_returned', 'frames_unread', 'kernel_stored', 'kernel_dropped', 'ring_freezes', 'block_bytes',
               'blocks', 'retire_ms', 'max_block_hold_ms', 'blocks_seen', 'blocks_timed_out')
    _ACCOUNTING = ('exact', 'inexact', 'not_drained')

    @classmethod
    def from_json(cls, doc):
        """The Tally of the wire form DOC (to_json()), held to what a closed ring counts: anything else raises
        BadTally, so a radio host's numbers that no ring gives are refused, never taken or failed on."""
        if not isinstance(doc, dict) or set(doc) != set(cls.__slots__):
            raise BadTally('the ring numbers are not the %d a ring counts' % len(cls.__slots__))
        for key in cls._COUNTS:
            if not _whole(doc[key]):
                raise BadTally('%s %.24r is not a whole number of 0 to 2**64 - 1' % (key, doc[key]))
        if doc['accounting'] not in cls._ACCOUNTING:
            raise BadTally('accounting %.24r is not %s' % (doc['accounting'], ' or '.join(cls._ACCOUNTING)))
        if doc['netdev_rx_dropped'] is not None and not _whole(doc['netdev_rx_dropped']):
            raise BadTally('netdev_rx_dropped %.24r is not a whole number of 0 to 2**64 - 1, or null'
                           % (doc['netdev_rx_dropped'],))
        doc = dict(doc, mac_window=_check_mac_window(doc['mac_window']))
        self = cls()
        for key in cls.__slots__:
            setattr(self, key, doc[key])
        return self


class BadTally(ValueError):
    """Ring numbers that came from the radio host are not ones a closed ring counts."""


# The most of the radio host's own words a report carries (a reason's detail, the helper's version): as much as
# a reason's detail holds in either mode, and the relay names of a JSON-RPC error's text. Longer is cut, marked.
HOST_TEXT_MOST = macrx.DETAIL_MOST
U64 = 1 << 64          # a ring or MAC counter is 64-bit at most (the ethtool -S totals are u64)


def host_text(text, most=HOST_TEXT_MOST):
    """TEXT, words of the radio host's own, cut to MOST characters (marked when cut)."""
    return macrx.cut(text, most)


def _whole(v):
    return type(v) is int and 0 <= v < U64


def _check_mac_window(win):
    """WIN, the MAC's receive counts as they crossed the line, as macrx.window() answers them: ({received,
    fifo_dropped, reads}, None) with 64-bit counts, or (None, {code, reason}) with a code of macrx.CODES and the
    SDK's own reason for it (its detail, the radio host's words, cut at HOST_TEXT_MOST); None (no close counted)
    is taken too. The window as it is taken; anything else raises BadTally."""
    if win is None:
        return None
    if not isinstance(win, (list, tuple)) or len(win) != 2:
        raise BadTally('the MAC receive counts are not [counts, reason]')
    counts, why = win
    if (counts is None) == (why is None):
        raise BadTally('the MAC receive counts carry %s' % ('neither counts nor a reason' if counts is None
                                                           else 'both counts and a reason'))
    if counts is not None:
        keys = ('received', 'fifo_dropped', 'reads')
        if not isinstance(counts, dict) or set(counts) != set(keys) or not all(_whole(counts[k]) for k in keys):
            raise BadTally('the MAC receive counts are not whole numbers of 0 to 2**64 - 1 for %s'
                           % ', '.join(keys))
        return win
    return [None, reason_of(why)]


def reason_of(why):
    """WHY, a radio host's {code, reason} of macrx: its code one of macrx.CODES and its reason the SDK's own for
    that code, alone or with a detail in parentheses (cut at HOST_TEXT_MOST). As taken; else BadTally."""
    if (not isinstance(why, dict) or set(why) != {'code', 'reason'} or why['code'] not in macrx.CODES
            or not isinstance(why['reason'], str)):
        raise BadTally('the MAC receive counts carry no reason of %s' % ', '.join(macrx.CODES))
    own, said = macrx.unavailable(why['code'])['reason'], why['reason']
    if said == own:
        return {'code': why['code'], 'reason': own}
    if not (said.startswith(own + ' (') and said.endswith(')')):
        raise BadTally('the reason given for %s is not the SDK\'s own' % why['code'])
    return macrx.unavailable(why['code'], said[len(own) + 2:-1])      # cut there, as at the source


def no_signal_of(frames, ampdu):
    """The report's no_signal for FRAMES frames without a signal field, AMPDU of them with an A-MPDU status."""
    return {'frames': frames, 'ampdu': ampdu, 'unknown': frames - ampdu}


def no_signal_count(frames):
    """no_signal over a list of frames, by the same rule as a capture into a file (_py.no_signal())."""
    quiet = quiet_ampdu = 0
    for frame in frames:
        how = no_signal(frame.data, 0, frame.cap_len, frame.len)
        if how:
            quiet += 1
            if how == NO_SIGNAL_AMPDU:
                quiet_ampdu += 1
    return no_signal_of(quiet, quiet_ampdu)


class SampleResult(object):
    """What sample() returns: .frames, .capture (the CaptureReport), and to_json(), the catalog's Sample."""
    __slots__ = ('frames', 'capture', '_payload')

    def __init__(self, frames, capture, payload):
        self.frames = frames
        self.capture = capture
        self._payload = payload

    def to_json(self):
        return {'frames': [frame.to_json(self._payload) for frame in self.frames],
                'capture': self.capture.to_json()}


class CaptureFile(object):
    """What capture() returns: the file it wrote. frames_written == capture.frames_returned, and
    bytes_written is the file's size, its header included. to_json() is the catalog's CaptureFile."""
    __slots__ = ('path', 'format', 'frames_written', 'bytes_written', 'capture')

    def __init__(self, path, format, frames_written, bytes_written, capture):
        self.path = path
        self.format = format
        self.frames_written = frames_written
        self.bytes_written = bytes_written
        self.capture = capture

    def to_json(self):
        return {'path': self.path, 'format': self.format, 'frames_written': self.frames_written,
                'bytes_written': self.bytes_written, 'capture': self.capture.to_json()}

    def __repr__(self):
        return 'CaptureFile(%r)' % (self.to_json(),)
