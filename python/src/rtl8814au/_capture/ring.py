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

An interrupt may arrive between any two instructions. So whatever is counted per block is replaced in one
store (the tally), a lease becomes visible in one store (.held), and every step of a release or a close can
run again. One thing cannot be done again: a read of the kernel's counters, which clears them. What such a
read returns is therefore put where it cannot be lost, inside the call that reads it (_fold() says how), and
no interrupt costs a capture a count. What must be let go in the end (the mapping, the socket, the lease,
the views) sits in one object that a finalizer holds, so a capture that is dropped without a close is still
closed.

A Ring talks to the kernel through a backend (backend.py for a real socket, a fake in the tests).
"""
import errno
import os
import struct
import sys
import time
import warnings
import weakref

from . import _py, bpf
from .backend import STATS
from .frame import Block
from ..errors import CaptureError

__all__ = ['Ring', 'ViewHeld', 'CaptureForked', 'check_geometry']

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

_OPEN, _CLOSING, _CLOSED, _FORKED = range(4)
_QUIESCE, _DRAIN, _UNMAP, _SHUT = range(4)  # the steps of a close, in order

# On CPython a call from C code into C code has no place inside it where an interrupt can be seen, so a
# statistics read lands in the engine's log before anything can come between (_impl.land). No other
# interpreter promises that; there a read that began and was not seen to finish is owned up to.
_LANDS = sys.implementation.name == 'cpython'

# The leak check needs reference counts that mean what CPython's mean.
_REFCOUNTS = sys.implementation.name == 'cpython' and getattr(sys, '_is_gil_enabled', lambda: True)()


class ViewHeld(CaptureError):
    """Something made from a block's view is still alive, so the block cannot be given back. Raised by a
    stream's close() (seq None: everything else is closed), it carries the capture's report as .report."""

    report = None

    def __init__(self, seq):
        if seq is None:
            text = ('the capture is closed, but a slice of one of its views is still held: the ring stays '
                    'mapped until that slice is gone. Copy the bytes you keep (bytes(view[a:b])).')
        else:
            text = ('block %d cannot be released: a slice of its view is still held. Drop it, or copy the '
                    'bytes you keep (bytes(view[a:b])).' % seq)
        CaptureError.__init__(self, 'busy', text, retryable=seq is not None)
        self.seq = seq


class CaptureForked(CaptureError):
    """This capture was opened by the parent process. Its socket and its ring are the parent's."""

    def __init__(self):
        CaptureError.__init__(self, 'busy', 'this capture belongs to the process that opened it; a forked '
                              'child can only close its copy. Open a capture of its own in the child.')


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
    """What must be let go when a capture ends. Kept apart from the Ring so that the Ring's finalizer can
    hold it: a finalizer cannot hold the object it watches."""
    __slots__ = ('mm', 'backend', 'lease', 'views')

    def __init__(self, backend):
        self.mm = None
        self.backend = backend
        self.lease = None
        self.views = []


def _let_go(hold, complain):
    """Unmap and close without a word to the kernel beyond that: what a finalizer, a forked child and a
    failed open do. With both descriptors gone the kernel frees the socket and the ring by itself."""
    try:
        try:
            _unmap(hold)
        except BufferError:
            pass                        # a consumer still holds a slice: the mapping goes when the slice does
    finally:
        # whatever cut the unmapping short, an interrupt included: the socket is closed
        hold.lease = hold.mm = None
        try:
            hold.backend.close()
        finally:
            if complain:
                warnings.warn('rtl8814au: a capture was never closed; it was closed when the last reference '
                              'to it went away. Use it in a `with` block, or call close().', ResourceWarning,
                              stacklevel=2)


def _unmap(hold):
    # A function of its own because of its loop: CPython 3.12 leaves a while loop's closing jump outside the
    # handlers of the try block around it, so a loop is never put directly inside a block that cleans up.
    while hold.views:
        hold.views.pop().release()
    if hold.lease is not None:
        hold.lease.release()
    if hold.mm is not None:
        hold.mm.close()


def _release_views(views):
    # End every view handed out, the last first. A view that cannot end yet (a slice of it is alive) raises
    # BufferError and stays in the list, so a later call ends it. A function of its own because of its loop: the
    # callers' blocks catch BufferError, and a loop is never put directly inside a block with a handler.
    while views:
        views[-1].release()
        views.pop()


def _summed(sums, packets, drops, freezes):
    # tp_packets includes the drops
    return sums[0] + packets - drops, sums[1] + drops, sums[2] + freezes


_LIVE = weakref.WeakSet()


def _in_child():
    for ring in list(_LIVE):
        ring._state = _FORKED


if hasattr(os, 'register_at_fork'):
    os.register_at_fork(after_in_child=_in_child)


class Ring(object):
    """One capture's ring. next() leases the next closed block, release() gives the held one back, close()
    ends the capture. .held is the leased Block, or None."""

    def __init__(self, backend, block_bytes, blocks, retire_ms, program, clock=time.monotonic_ns):
        check_geometry(block_bytes, blocks, retire_ms, backend.page_size, backend.mem_available())
        self.block_bytes = block_bytes
        self.blocks = blocks
        self.retire_ms = retire_ms
        self.ended = None               # why no further block will come: 'iface_down'
        self.stopped = False
        self.held = None                # the leased Block
        self.pinned = False             # a slice a consumer kept outlived the close
        self.accounting = None          # after close: exact, inexact or not_drained
        self.netdev_rx_dropped = None   # after a counted close: what the interface itself dropped meanwhile
        self.mac_window = None          # after a counted close: the MAC's receive counts meanwhile (macrx.window)
        self._clock = clock
        # Everything counted per block, replaced in one store when a block is counted: frames returned,
        # frames unread, cursor, sequence number of the last block counted, blocks, blocks closed by the
        # timer, the drop sum when that block was leased.
        self._tally = (0, 0, 0, 0, 0, 0, 0)
        # The kernel's counts since open, in one store: the sums (frames stored, frames dropped, queue
        # freezes) and the log of what the kernel answered that is not in the sums yet.
        self._counted = ((0, 0, 0), [])
        self._held_since = 0
        self._max_hold_ns = 0
        self._taken = None              # frames of the held block the consumer was handed; None = all
        self._unseen = 0                # frames found at close in blocks nobody leased
        self._quiet = False             # the kernel was told to store nothing more
        self._broken = False            # a block header was inconsistent: no count of this ring is exact
        self._reads_begun = self._reads_done = 0
        self._pin_reported = False
        self._done = [False] * 4
        self._state = _CLOSED
        self._refs0 = 0
        self._hold = _Hold(backend)
        self._finalizer = None
        try:
            self._hold.mm = backend.open(block_bytes, blocks, retire_ms, program)
            self._refs0 = self.exports()
            self._finalizer = weakref.finalize(self, _let_go, self._hold, True)
            _LIVE.add(self)
            self._state = _OPEN
        except BaseException:
            # nobody was handed this capture, so nobody can close it: undo the open here, without complaint
            self._state = _CLOSED
            if self._finalizer is not None:
                self._finalizer.detach()
            _let_go(self._hold, False)
            raise

    # ---- what was counted -------------------------------------------------------------------------------

    @property
    def frames_returned(self):
        return self._tally[0]

    @property
    def frames_unread(self):
        return self._tally[1] + self._unseen

    @property
    def blocks_seen(self):
        return self._tally[4]

    @property
    def blocks_timed_out(self):
        return self._tally[5]

    def _counts(self):
        """(frames stored, frames dropped, queue freezes) as known now: the sums, and every answer of the
        kernel that is in the log and not in the sums yet."""
        sums, log = self._counted
        for answer in log:
            sums = _summed(sums, *STATS.unpack(answer))
        return sums

    @property
    def kernel_stored(self):
        """Frames that passed the filter and got a place in the ring."""
        return self._counts()[0]

    @property
    def kernel_dropped(self):
        """Frames that passed the filter and found the ring full."""
        return self._counts()[1]

    @property
    def ring_freezes(self):
        """Times the kernel ran into a block the consumer had not given back."""
        return self._counts()[2]

    @property
    def max_block_hold_ms(self):
        return self._max_hold_ns // _NS_PER_MS

    def stats(self):
        """Bring the three kernel counts up to date. The kernel clears its counters on every read and its
        packet count includes the drops, so the sums are kept here."""
        self._usable()
        self._fold()

    def _fold(self):
        # The one thing here that cannot be repeated: the kernel clears its counters when they are read, so
        # its answer exists once. The backend appends that answer to the log inside the call that reads it,
        # so no interrupt can come between the read and the append; from then on the answer is counted
        # (_counts adds the log to the sums). Folding the log into the sums is one store that replaces both:
        # before it the answer is in the log, after it in the sums, never in neither and never in both.
        log = self._counted[1]
        try:
            if _LANDS:
                self._hold.backend.stats_into(log)
            else:
                self._reads_begun += 1
                self._hold.backend.stats_into(log)
                self._reads_done += 1
        except MemoryError:
            # the kernel may have answered (and cleared its counters) before the log could grow: those counts
            # are gone, and no count of this ring is exact any more
            self._broken = True
            raise
        self._counted = (self._counts(), [])

    def exports(self):
        """Views of the mapping that are alive now: 1 while a block is leased, else 0."""
        return sys.getrefcount(self._hold.mm) - self._refs0

    def _usable(self):
        if self._state != _OPEN:
            if self._state == _FORKED:
                raise CaptureForked()
            raise CaptureError('invalid_argument', 'the capture is closed')

    # ---- lease ------------------------------------------------------------------------------------------

    def fileno(self):
        """The capture socket's descriptor."""
        return self._hold.backend.fileno()

    def stop(self):
        """Ask a wait in next() to end. Safe from a signal handler or another thread: it sets a flag."""
        self.stopped = True

    def next(self, wait_ms):
        """Give the held block back and lease the next closed one. None when none closed within wait_ms,
        when stop() was called, or when the capture ended (see .ended)."""
        self._usable()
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
        self._lease(at - _STATUS_AT)
        return self.held

    def _lease(self, base):
        hold = self._hold
        # Straight into the hold, never through a local: an exception's traceback keeps locals alive, and a
        # view kept alive that way would pin the mapping.
        hold.lease = memoryview(hold.mm)
        try:
            (_, _, status, count, first, used, seq, sec0, nsec0, sec1, nsec1) = _HDR.unpack_from(hold.lease, base)
            _py.check_block(count, first, used, self.block_bytes)
            if seq != self._tally[3] + 1:
                raise _py.RingCorrupt('sequence', 'block %d follows block %d' % (seq, self._tally[3]))
            if status & _LOSING:
                # The flag only says when to look. The number comes from the sums: a stats() call between
                # two blocks clears the kernel's flag and has already counted those drops.
                self._fold()
            self._taken = None
            self._held_since = self._clock()
            # The one store that makes the lease visible. Before it, a repeated next() starts this lease
            # over; after it, the block is held and next() releases it.
            self.held = Block(seq, count, used, bool(status & _TMO), bool(status & _LOSING),
                              sec0 * 1000000000 + nsec0, sec1 * 1000000000 + nsec1,
                              self._counts()[1] - self._tally[6], base, hold.lease,
                              hold.views if _REFCOUNTS else None)
        except _py.RingCorrupt:
            self._broken = True
            hold.lease.release()
            raise
        except BaseException:
            hold.lease.release()
            raise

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
        if self._state == _FORKED:
            self.held = None                                    # the block is the parent's to give back
            return
        try:
            _release_views(hold.views)                          # 1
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
        returned, unread, cursor, counted, seen, timed_out, lost_mark = self._tally
        if block is not None and counted != block.seq:
            n = block.frames if self._taken is None else min(self._taken, block.frames)
            self._tally = (returned + n, unread + block.frames - n, (cursor + 1) % self.blocks, block.seq,
                           seen + 1, timed_out + block.timed_out, lost_mark + block.lost_before)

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
        if self._state == _FORKED:
            self.held = None
            _let_go(self._hold, False)
            self._finalizer.detach()
            self._state = _CLOSED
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
        closed = self._done[_UNMAP] and self._done[_SHUT]
        if self.accounting is None and (closed or self._done[_DRAIN]):
            self.accounting = 'not_drained'
        if closed:
            self._finalizer.detach()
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
        self.mac_window = self._hold.backend.mac_rx()
        returned, unread = self._tally[:2]
        exact = (settled and not self._broken and self._reads_begun == self._reads_done
                 and self._counts()[0] == returned + unread + self._unseen)
        self.accounting = 'exact' if exact else 'inexact'

    def _pending(self):
        """Frames in the blocks from the cursor on: the closed ones in order, then the kernel's open one.
        The sequence number tells a block of this pass from a released one that still shows its old count."""
        cursor, seq = self._tally[2:4]
        total = 0
        for _ in range(self.blocks):
            status, count, first, used, block_seq = _STATE.unpack_from(self._hold.mm,
                                                                       cursor * self.block_bytes + _STATUS_AT)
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
            _release_views(hold.views)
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
