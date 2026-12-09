# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""What a capture hands out: blocks of the ring, and the frames in them."""
from .. import radiotap
from ..errors import CaptureError
from ..radiotap import RadiotapError

__all__ = ['Block', 'Frame', 'PyFrame']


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

    def _found(self):
        try:
            return self._rtap
        except AttributeError:
            pass
        try:
            self._rtap = radiotap.parse_rx(self.data)
        except RadiotapError as error:
            self._rtap = error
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
                 'base', 'lease', '_views')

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
        self.lease = lease              # the engine's own view of the whole ring; never handed to a consumer
        self._views = views             # every view handed out, so the release can end each one

    def view(self):
        """The block's used bytes, read-only, without a copy. Valid until the block is released: any read
        after that raises ValueError, and a slice kept past the release is refused there (ViewHeld)."""
        if self._views is None:
            raise CaptureError('unsupported', 'zero-copy views need CPython with its reference counts; copy '
                               'the bytes instead')
        try:
            # recorded before it is returned, so that no view exists that the release does not know
            self._views.append(self.lease[self.base:self.base + self.used].toreadonly())
        except ValueError:
            raise CaptureError('invalid_argument', 'block %d was released; its bytes can no longer be read'
                               % self.seq) from None
        return self._views[-1]
