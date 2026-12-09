# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The ring: a mapped TPACKET_V3 ring, read one block at a time.

The kernel fills the ring block by block and closes a block when it is full or when its retire timer fires.
A closed block is the consumer's until it is given back; the kernel goes on filling the others. Exactly one
block is leased at a time, in ring order:

    lease      one memoryview of the mapping, the only one the engine keeps, made for this block
    release    1 end every view handed out for the block
               2 end the lease
               3 leak check: the mapping has no export left, else ViewHeld and the block stays the consumer's
               4 if the block still has the leased sequence number and is still the user's: hand it back
               5 count its frames and move to the next block

Memory safety is CPython's: the mapping is an mmap.mmap, which cannot be unmapped while any view of it exists.
What this module adds is the block discipline around it. Step 3 finds what steps 1 and 2 cannot end, a slice
the consumer made from a view: the reference count of the mapping rises by one per memoryview taken of it,
however many slices hang off that one, and falls back only when the last of them is gone. Step 4's condition
makes a release safe to repeat: one that was interrupted after the hand-back finds the block either the
kernel's or refilled under a new sequence number, and does not write.

A Ring talks to the kernel through a backend (backend.py for a real socket, a fake in the tests).
"""
import errno
import struct
import sys
import time

from . import _py, bpf
from .frame import Block
from ..errors import CaptureError

__all__ = ['Ring', 'ViewHeld', 'check_geometry']

# linux/if_packet.h
_USER, _LOSING, _TMO = 1, 4, 32             # TP_STATUS_USER, TP_STATUS_LOSING, TP_STATUS_BLK_TMO
_HDR = struct.Struct('=IIIIIIQIIII')        # tpacket_block_desc: version, offset_to_priv, block_status, num_pkts,
#                                             offset_to_first_pkt, blk_len, seq_num, ts_first sec nsec, ts_last sec nsec
_U32 = struct.Struct('=I')
_STATE = struct.Struct('=IIIIQ')            # block_status, num_pkts, offset_to_first_pkt, blk_len, seq_num: from offset 8
_STATUS_AT = 8

_POLL_SLICE_MS = 250                        # the longest sleep: a stop request and a deadline are seen within it
_NS_PER_MS = 1000000
_SETTLE_TRIES = 8                           # looks at the blocks around the last statistics read

_OPEN, _CLOSING, _CLOSED = range(3)
_QUIESCE, _DRAIN, _UNMAP, _SHUT = range(4)   # the steps of a close, in order

# The leak check needs reference counts that mean what CPython's mean.
_REFCOUNTS = sys.implementation.name == 'cpython' and getattr(sys, '_is_gil_enabled', lambda: True)()


class ViewHeld(CaptureError):
    """Something made from a block's view is still alive, so the block cannot be given back."""

    def __init__(self, seq):
        if seq is None:
            text = ('the capture is closed, but a slice of one of its views is still held: the ring stays '
                    'mapped until that slice is gone. Copy the bytes you keep (bytes(view[a:b])).')
        else:
            text = ('block %d cannot be released: a slice of its view is still held. Drop it, or copy the '
                    'bytes you keep (bytes(view[a:b])).' % seq)
        CaptureError.__init__(self, 'busy', text, retryable=seq is not None)
        self.seq = seq


def check_geometry(block_bytes, blocks, retire_ms, page_size, mem_available):
    """Refuse a ring the kernel should not be asked for."""
    if block_bytes <= 0 or block_bytes % page_size:
        raise CaptureError('invalid_argument', 'block_bytes %d is not a multiple of the page size %d'
                           % (block_bytes, page_size))
    if blocks < 2:
        raise CaptureError('invalid_argument', 'a ring needs at least 2 blocks, not %d: with one, the kernel '
                           'has nowhere to store while that block is read' % blocks)
    if retire_ms < 1:
        raise CaptureError('invalid_argument', 'retire_ms must be at least 1, not %d' % retire_ms)
    if block_bytes * blocks > mem_available // 4:
        raise CaptureError('invalid_argument', 'a ring of %d bytes is more than a quarter of the free memory '
                           '(%d bytes available)' % (block_bytes * blocks, mem_available))


class _Hold(object):
    """What must be let go when a capture ends, kept apart from the Ring so that a finalizer can hold it."""
    __slots__ = ('mm', 'backend', 'lease', 'views')

    def __init__(self, backend):
        self.mm = None
        self.backend = backend
        self.lease = None
        self.views = []


class Ring(object):
    """One capture's ring. next() leases the next closed block, release() gives the held one back."""

    def __init__(self, backend, block_bytes, blocks, retire_ms, program, clock=time.monotonic_ns):
        check_geometry(block_bytes, blocks, retire_ms, backend.page_size, backend.mem_available())
        self.block_bytes = block_bytes
        self.blocks = blocks
        self.retire_ms = retire_ms
        self.ended = None               # why no further block will come: 'iface_down'
        self.stopped = False
        self.held = None                # the leased Block
        self.blocks_seen = 0
        self.blocks_timed_out = 0
        self.pinned = False             # a slice a consumer kept outlived the close
        self.accounting = None          # after close: exact, inexact or not_drained
        self.netdev_rx_dropped = None   # after a counted close: what the interface itself dropped meanwhile
        self._clock = clock
        self._seq = 0                   # sequence number of the last block leased; the kernel starts at 1
        self._tally = (0, 0, 0, 0)      # frames returned, frames unread, cursor, last block counted: one store
        self._sums = (0, 0, 0)          # frames stored, frames dropped, queue freezes, since open: one store
        self._lost_mark = 0             # the drop sum at the last block leased
        self._held_since = 0
        self._max_hold_ns = 0
        self._taken = None              # frames of the held block the consumer was handed; None = all
        self._unseen = 0                # frames found at close in blocks nobody leased
        self._quiet = False             # the kernel was told to store nothing more
        self._broken = False            # a block header was inconsistent: no count of this ring is exact
        self._pin_reported = False
        self._done = [False] * 4
        self._state = _CLOSED
        self._hold = _Hold(backend)
        self._hold.mm = backend.open(block_bytes, blocks, retire_ms, program)
        self._refs0 = 0
        self._refs0 = self.exports()
        self._state = _OPEN

    # ---- what was counted -------------------------------------------------------------------------------

    @property
    def frames_returned(self):
        return self._tally[0]

    @property
    def frames_unread(self):
        return self._tally[1] + self._unseen

    @property
    def kernel_stored(self):
        """Frames that passed the filter and got a place in the ring."""
        return self._sums[0]

    @property
    def kernel_dropped(self):
        """Frames that passed the filter and found the ring full."""
        return self._sums[1]

    @property
    def ring_freezes(self):
        """Times the kernel ran into a block the consumer had not given back."""
        return self._sums[2]

    def stats(self):
        """Bring the three kernel counts up to date. The kernel clears its counters on every read and its
        packet count includes the drops, so the sums are kept here."""
        if self._state != _OPEN:
            raise CaptureError('invalid_argument', 'the capture is closed')
        self._fold()

    def _fold(self):
        packets, drops, freezes = self._hold.backend.stats()
        stored, dropped, frozen = self._sums
        self._sums = (stored + packets - drops, dropped + drops, frozen + freezes)

    @property
    def max_block_hold_ms(self):
        return self._max_hold_ns // _NS_PER_MS

    def exports(self):
        """Views of the mapping that are alive now: 1 while a block is leased, else 0."""
        return sys.getrefcount(self._hold.mm) - self._refs0

    # ---- lease ------------------------------------------------------------------------------------------

    def stop(self):
        """Ask a wait in next() to end. Safe from a signal handler or another thread: it sets a flag."""
        self.stopped = True

    def next(self, wait_ms):
        """Give the held block back and lease the next closed one. None when none closed within wait_ms,
        when stop() was called, or when the capture ended (see .ended)."""
        if self._state != _OPEN:
            raise CaptureError('invalid_argument', 'the capture is closed')
        if self.held is not None:
            self.release()
        hold = self._hold
        at = self._tally[2] * self.block_bytes + _STATUS_AT
        deadline = None
        while not _U32.unpack_from(hold.mm, at)[0] & _USER:
            if self.stopped or self.ended:
                return None
            now = self._clock()
            if deadline is None:
                deadline = now + wait_ms * _NS_PER_MS
            left = deadline - now
            if left <= 0:
                return None
            event = hold.backend.poll(min(_POLL_SLICE_MS, -(-left // _NS_PER_MS)))
            if event < 0:
                if event != -errno.ENETDOWN:
                    raise CaptureError('kernel', 'the capture socket reported an error', errno=-event)
                self.ended = 'iface_down'
            elif not event and hold.backend.lost():
                self.ended = 'iface_down'
        return self._lease(at - _STATUS_AT)

    def _lease(self, base):
        hold = self._hold
        # Straight into the hold, never through a local: an exception's traceback keeps locals alive, and a
        # view kept alive that way would pin the mapping.
        hold.lease = memoryview(hold.mm)
        try:
            (_, _, status, count, first, used, seq, sec0, nsec0, sec1, nsec1) = _HDR.unpack_from(hold.lease, base)
            _py.check_block(count, first, used, self.block_bytes)
            if seq != self._seq + 1:
                raise _py.RingCorrupt('sequence', 'block %d follows block %d' % (seq, self._seq))
        except _py.RingCorrupt:
            self._broken = True
            hold.lease.release()
            raise
        except BaseException:
            hold.lease.release()
            raise
        self._seq = seq
        self.blocks_seen += 1
        if status & _TMO:
            self.blocks_timed_out += 1
        if status & _LOSING:
            # The flag only says when to look. The number comes from the sums: a stats() call between two
            # blocks clears the kernel's flag and has already counted those drops.
            self._fold()
        dropped = self._sums[1]
        self.held = Block(seq, count, used, bool(status & _TMO), bool(status & _LOSING),
                          sec0 * 1000000000 + nsec0, sec1 * 1000000000 + nsec1, dropped - self._lost_mark,
                          base, hold.lease, hold.views if _REFCOUNTS else None)
        self._lost_mark = dropped
        self._taken = None
        self._held_since = self._clock()
        return self.held

    # ---- release ----------------------------------------------------------------------------------------

    def release(self, taken=None):
        """Give the held block back to the kernel. taken: how many of its frames the consumer was handed
        (default all); the rest are counted as unread. Raises ViewHeld, and keeps the block, while anything
        made from one of its views is alive. Safe to call again after an interrupt or a ViewHeld."""
        block = self.held
        if block is None:
            return
        hold = self._hold
        self._taken = taken
        try:
            while hold.views:                                   # 1
                hold.views[-1].release()
                hold.views.pop()
            hold.lease.release()                                # 2
        except BufferError:
            raise ViewHeld(block.seq) from None
        if _REFCOUNTS and self.exports() > 0:                   # 3
            raise ViewHeld(block.seq)
        at = block.base + _STATUS_AT
        status, _, _, _, seq = _STATE.unpack_from(hold.mm, at)  # 4
        if seq == block.seq and status & _USER:
            _U32.pack_into(hold.mm, at, 0)                      # TP_STATUS_KERNEL
        self._count_held()                                      # 5
        held_ns = self._clock() - self._held_since
        if held_ns > self._max_hold_ns:
            self._max_hold_ns = held_ns
        self.held = None

    def _count_held(self):
        """Count the held block's frames and move the cursor past it: once per block, in one store."""
        block = self.held
        returned, unread, cursor, counted = self._tally
        if block is not None and counted != block.seq:
            n = block.frames if self._taken is None else min(self._taken, block.frames)
            self._tally = (returned + n, unread + block.frames - n, (cursor + 1) % self.blocks, block.seq)

    # ---- close ------------------------------------------------------------------------------------------

    def close(self, drain=True):
        """Stop the kernel, count, unmap, close the socket: in that order, each step once.

        A step that fails does not keep the later ones from running; the first error is raised at the end,
        an interrupt before any other. A step that was interrupted is done by the next close(). drain=False
        is the fast path (an exception is already on its way): the kernel is stopped and nothing is counted,
        and .accounting then reads not_drained. Raises ViewHeld when a slice a consumer kept pins the
        mapping; everything else is closed even then."""
        if self._state == _CLOSED:
            return
        self._state = _CLOSING
        errors = []
        for step, run in enumerate((self._quiesce, self._drain, self._unmap, self._shut)):
            if self._done[step]:
                continue
            try:
                run(drain)
            except Exception as error:                          # failed for good: go on
                errors.append(error)
            except BaseException as error:                      # interrupted: the next close() does this step
                errors.append(error)
                continue
            self._done[step] = True
        if self.accounting is None and self._done[_DRAIN]:
            self.accounting = 'not_drained'
        if self._done[_UNMAP] and self._done[_SHUT]:
            self._state = _CLOSED
        if self.pinned and not self._pin_reported:
            self._pin_reported = True
            errors.append(ViewHeld(None))
        if errors:
            first = next((e for e in errors if not isinstance(e, Exception)), errors[0])
            for other in errors:
                if other is not first:
                    first.add_note('also during close: %r' % (other,))
            raise first

    def _quiesce(self, drain):
        # A filter that stores nothing. Closing the socket would not stop a mapped ring (the mapping holds
        # the socket), and neither does a bind to protocol 0.
        if not self._done[_SHUT]:
            self._hold.backend.attach(bpf.DROP_ALL)
            self._quiet = True

    def _drain(self, drain):
        self._count_held()
        if not drain or not self._quiet or self._done[_UNMAP] or self._done[_SHUT]:
            return
        # Frames the consumer never saw are in closed blocks nobody leased and in the kernel's open block.
        # A frame that was already past the old filter may still land; the kernel counts a frame into its
        # block and into its statistics under one lock, so when the blocks say the same before and after a
        # statistics read, that read and the blocks agree. No wait for the open block's timer is needed.
        for _ in range(_SETTLE_TRIES):
            before = self._pending()
            self._fold()
            self._unseen = self._pending()
            if self._unseen == before:
                settled = True
                break
        else:
            settled = False
        self.netdev_rx_dropped = self._hold.backend.rx_dropped()
        returned, unread = self._tally[:2]
        exact = settled and not self._broken and self._sums[0] == returned + unread + self._unseen
        self.accounting = 'exact' if exact else 'inexact'

    def _pending(self):
        """Frames in the blocks from the cursor on: the closed ones in order, then the kernel's open one.
        The sequence number tells a block of this pass from a released one that still shows its old count."""
        mm = self._hold.mm
        cursor, seq = self._tally[2:]
        total = 0
        for _ in range(self.blocks):
            status, count, first, used, block_seq = _STATE.unpack_from(mm, cursor * self.block_bytes + _STATUS_AT)
            if block_seq != seq + 1:
                break
            try:
                _py.check_block(count, first, used, self.block_bytes)
            except _py.RingCorrupt:
                self._broken = True
                break
            total += count
            if not status & _USER:
                break
            seq = block_seq
            cursor = (cursor + 1) % self.blocks
        return total

    def _unmap(self, drain):
        hold = self._hold
        self.held = None
        try:
            while hold.views:
                hold.views[-1].release()
                hold.views.pop()
            if hold.lease is not None:
                hold.lease.release()
                hold.lease = None
            if hold.mm is not None:
                hold.mm.close()
        except BufferError:
            # A consumer kept a slice. The memory stays mapped until that slice is gone, and CPython sees to
            # that; the capture lets go of it here. It costs memory and, the kernel being stopped, no CPU.
            self.pinned = True
            if not self._quiet:
                try:
                    self._quiesce(drain)
                except Exception:
                    pass                                        # it failed before and is in the errors already
            hold.lease = None
            del hold.views[:]
        hold.mm = None

    def _shut(self, drain):
        self._hold.backend.close()
