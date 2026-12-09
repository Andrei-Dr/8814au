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

from . import _py
from .frame import Block
from ..errors import CaptureError

__all__ = ['Ring', 'ViewHeld', 'check_geometry']

# linux/if_packet.h
_USER, _LOSING, _TMO = 1, 4, 32             # TP_STATUS_USER, TP_STATUS_LOSING, TP_STATUS_BLK_TMO
_HDR = struct.Struct('=IIIIIIQIIII')        # tpacket_block_desc: version, offset_to_priv, block_status, num_pkts,
#                                             offset_to_first_pkt, blk_len, seq_num, ts_first sec nsec, ts_last sec nsec
_U32 = struct.Struct('=I')
_STATUS_SEQ = struct.Struct('=I12xQ')       # block_status ... seq_num, read together from offset 8
_STATUS_AT = 8

_POLL_SLICE_MS = 250                        # the longest sleep: a stop request and a deadline are seen within it
_NS_PER_MS = 1000000

# The leak check needs reference counts that mean what CPython's mean.
_REFCOUNTS = sys.implementation.name == 'cpython' and getattr(sys, '_is_gil_enabled', lambda: True)()


class ViewHeld(CaptureError):
    """Something made from a block's view is still alive, so the block cannot be given back."""

    def __init__(self, seq):
        CaptureError.__init__(self, 'busy', 'block %d cannot be released: a slice of its view is still held. '
                              'Drop it, or copy the bytes you keep (bytes(view[a:b])).' % seq, retryable=True)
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
        self.pinned = False
        self._clock = clock
        self._seq = 0                   # sequence number of the last block leased; the kernel starts at 1
        self._tally = (0, 0, 0, 0)      # frames returned, frames unread, cursor, last block counted: one store
        self._sums = (0, 0, 0)          # frames stored, frames dropped, queue freezes, since open: one store
        self._lost_mark = 0             # the drop sum at the last block leased
        self._held_since = 0
        self._max_hold_ns = 0
        self._closed = False
        self._hold = _Hold(backend)
        self._hold.mm = backend.open(block_bytes, blocks, retire_ms, program)
        self._refs0 = 0
        self._refs0 = self.exports()

    # ---- what was counted -------------------------------------------------------------------------------

    @property
    def frames_returned(self):
        return self._tally[0]

    @property
    def frames_unread(self):
        return self._tally[1]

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
            self.stats()
        dropped = self._sums[1]
        self.held = Block(seq, count, used, bool(status & _TMO), bool(status & _LOSING),
                          sec0 * 1000000000 + nsec0, sec1 * 1000000000 + nsec1, dropped - self._lost_mark,
                          base, hold.lease, hold.views if _REFCOUNTS else None)
        self._lost_mark = dropped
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
        status, seq = _STATUS_SEQ.unpack_from(hold.mm, at)      # 4
        if seq == block.seq and status & _USER:
            _U32.pack_into(hold.mm, at, 0)                      # TP_STATUS_KERNEL
        returned, unread, cursor, counted = self._tally         # 5
        if counted != block.seq:
            n = block.frames if taken is None else min(taken, block.frames)
            self._tally = (returned + n, unread + block.frames - n, (cursor + 1) % self.blocks, block.seq)
        held_ns = self._clock() - self._held_since
        if held_ns > self._max_hold_ns:
            self._max_hold_ns = held_ns
        self.held = None

    # ---- close ------------------------------------------------------------------------------------------

    def close(self):
        if self._closed:
            return
        self._closed = True
        hold = self._hold
        self.held = None
        while hold.views:
            hold.views.pop().release()
        if hold.lease is not None:
            hold.lease.release()
        hold.mm.close()
        hold.backend.close()
