# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The ring, read one leased block at a time, against the fake kernel.

A block is the consumer's from the lease to the release and at no other time; what the consumer was handed can
be read only in between; a block goes back to the kernel exactly once.
"""
import array
import errno
import pickle
import struct
import unittest
import weakref

from fakekernel import FakeKernel, USER, TMO
from rtl8814au._capture import _py, bpf
from rtl8814au._capture.frame import CaptureReport
from rtl8814au._capture.ring import Ring, ViewHeld
from rtl8814au.errors import CaptureError

BLOCK = 4096
PER_BLOCK = 28                              # 46-byte frames at tp_mac 96 take 144 bytes each
PROGRAM = bpf.capture_program(803, 'radiotap')


def frame(tag=0, it_len=18, body=28):
    return bytes([0, 0]) + struct.pack('<H', it_len) + bytes([tag & 255]) * (it_len - 4 + body)


def opened(blocks=4, **kw):
    fk = FakeKernel(**kw)
    return fk, Ring(fk, block_bytes=BLOCK, blocks=blocks, retire_ms=25, program=PROGRAM, clock=fk.clock)


def close_block(fk, n, tag=0):
    """n frames arrive and the retire timer closes their block."""
    for i in range(n):
        assert fk.deliver(frame(tag), sec=1765238400 + tag, nsec=i) == 'stored'
    fk.tick()


def status(fk, i):
    return fk.header(i)[2]


class Geometry(unittest.TestCase):
    def refuse(self, text, **kw):
        fk = FakeKernel(mem=kw.pop('mem', 1 << 30))
        args = dict(block_bytes=BLOCK, blocks=4, retire_ms=25, program=PROGRAM)
        args.update(kw)
        with self.assertRaises(CaptureError) as caught:
            Ring(fk, **args)
        self.assertEqual(caught.exception.code, 'invalid_argument')
        self.assertIn(text, caught.exception.message)
        self.assertEqual(fk.calls, [])                  # refused before the kernel is asked

    def test_a_block_is_whole_pages(self):
        self.refuse('page', block_bytes=BLOCK + 512)
        self.refuse('page', block_bytes=0)

    def test_one_block_would_stall_on_every_lease(self):
        self.refuse('2 blocks', blocks=1)

    def test_a_ring_over_a_quarter_of_the_free_memory(self):
        self.refuse('memory', mem=4 * 4 * BLOCK - 1)
        fk = FakeKernel(mem=4 * 4 * BLOCK)
        Ring(fk, block_bytes=BLOCK, blocks=4, retire_ms=25, program=PROGRAM).close()

    def test_a_retire_time_the_kernel_would_replace(self):
        self.refuse('retire_ms', retire_ms=0)           # 0 = "computed from the link speed"

    def test_the_ring_that_runs_is_the_ring_that_was_asked_for(self):
        fk, ring = opened(blocks=8)
        self.assertEqual((fk.block_bytes, fk.blocks, fk.retire_ms, fk.filter), (BLOCK, 8, 25, PROGRAM))
        self.assertEqual((ring.block_bytes, ring.blocks, ring.retire_ms), (BLOCK, 8, 25))
        self.assertEqual(len(fk.mm), 8 * BLOCK)
        ring.close()


class Lease(unittest.TestCase):
    def setUp(self):
        self.fk, self.ring = opened()
        self.addCleanup(self.ring.close)

    def test_no_block_within_the_wait(self):
        t0 = self.fk.now_ns
        self.assertIsNone(self.ring.next(600))
        self.assertEqual(self.fk.now_ns - t0, 600 * 1000000)
        self.assertEqual(self.fk.calls.count('poll'), 3)        # slices of 250, 250, 100 ms
        self.fk.deliver(frame())                                # an open block is not a closed one
        self.assertIsNone(self.ring.next(10))

    def test_a_closed_block_is_leased_with_what_its_header_says(self):
        close_block(self.fk, 3, tag=7)
        block = self.ring.next(100)
        self.assertEqual((block.seq, block.frames, block.used), (1, 3, 48 + 3 * 144))
        self.assertTrue(block.timed_out)
        self.assertFalse(block.losing)
        self.assertEqual((block.ts_first_ns, block.ts_last_ns), (1765238407 * 10**9, 1765238407 * 10**9 + 2))
        self.assertEqual(block.lost_before, 0)
        self.assertNotIn('poll', self.fk.calls)                 # a block that is there costs no system call
        table = array.array('I', bytes(4 * _py.WORDS * 3))
        self.assertEqual(_py.harvest(block._lease, block.base, BLOCK, table), 3)
        self.assertEqual(bytes(block._lease[table[0]:table[0] + table[1]]), frame(7))

    def test_a_block_that_closes_during_the_wait(self):
        self.fk.script.extend([lambda: self.fk.deliver(frame()), self.fk.tick])
        block = self.ring.next(1000)
        self.assertEqual((block.seq, block.frames), (1, 1))
        self.assertEqual(self.fk.calls.count('poll'), 1)

    def test_a_block_filled_to_its_end_is_not_a_timeout(self):
        for _ in range(PER_BLOCK + 1):
            self.fk.deliver(frame())
        block = self.ring.next(10)
        self.assertEqual(block.frames, PER_BLOCK)
        self.assertFalse(block.timed_out)

    def test_blocks_come_in_ring_order_and_the_ring_wraps(self):
        seen = []
        for n in range(1, 11):                                  # 10 blocks through a ring of 4
            close_block(self.fk, n, tag=n)
            block = self.ring.next(10)
            seen.append((block.seq, block.frames, block.base))
        self.assertEqual(seen, [(n, n, (n - 1) % 4 * BLOCK) for n in range(1, 11)])

    def test_next_gives_the_held_block_back_to_the_kernel(self):
        close_block(self.fk, 2)
        self.ring.next(10)
        self.assertEqual(status(self.fk, 0), USER | TMO)
        close_block(self.fk, 1)
        self.ring.next(10)
        self.assertEqual(status(self.fk, 0), 0)                 # TP_STATUS_KERNEL
        self.assertEqual(status(self.fk, 1), USER | TMO)
        self.ring.release()
        self.assertEqual(status(self.fk, 1), 0)

    def test_what_a_block_handed_out_cannot_be_read_after_its_release(self):
        close_block(self.fk, 2)
        block = self.ring.next(10)
        lease, view = block._lease, block.view()
        self.assertTrue(view.readonly)
        self.assertEqual(len(view), block.used)
        self.assertEqual(bytes(view[48 + 96:48 + 96 + 46]), frame())
        self.ring.release()
        for dead in (lease, view):
            with self.assertRaises(ValueError):
                dead[0]
        with self.assertRaises(CaptureError):
            block.view()

    def test_a_block_offers_no_writable_view_of_the_ring(self):
        # The engine's own view spans the whole ring and can write: a consumer that is handed a block must not
        # find it among the block's public attributes. view() is the one way in, read-only and this block only.
        close_block(self.fk, 2)
        block = self.ring.next(10)
        public = [name for name in dir(block) if not name.startswith('_')]
        for name in public:
            value = getattr(block, name)
            if isinstance(value, memoryview):
                self.fail('Block.%s is a view of the ring: %d bytes, readonly=%s' % (name, len(value), value.readonly))
        self.assertEqual(sorted(public), ['base', 'frames', 'losing', 'lost_before', 'seq', 'timed_out', 'ts_first_ns',
                                          'ts_last_ns', 'used', 'view'])

    def test_frames_taken_and_frames_left_in_a_block(self):
        close_block(self.fk, 5)
        self.ring.next(10)
        self.ring.release(taken=2)                              # a reader that stopped inside the block
        close_block(self.fk, 3)
        self.ring.next(10)
        self.ring.release()
        self.assertEqual((self.ring.frames_returned, self.ring.frames_unread), (5, 3))
        self.assertEqual(self.ring.blocks_seen, 2)
        self.assertEqual(self.ring.blocks_timed_out, 2)

    def test_the_longest_hold_is_kept(self):
        for hold_ms in (3, 40, 7):
            close_block(self.fk, 1)
            self.ring.next(10)
            self.fk.now_ns += hold_ms * 1000000
            self.ring.release()
        self.assertEqual(self.ring.max_block_hold_ms, 40)

    def test_stop_ends_the_wait(self):
        self.fk.script.append(self.ring.stop)                   # as a signal handler would, during the wait
        self.assertIsNone(self.ring.next(60000))
        self.assertEqual(self.fk.calls.count('poll'), 1)
        self.assertTrue(self.ring.stopped)
        close_block(self.fk, 1)
        self.assertEqual(self.ring.next(10).frames, 1)          # a block that is there is still handed out


class ReleaseGuard(unittest.TestCase):
    """A block goes back to the kernel once. A release that is repeated, or resumed after an interrupt,
    must not hand back a block the kernel has filled again in the meantime."""

    def setUp(self):
        self.fk, self.ring = opened(blocks=2)
        self.addCleanup(self.ring.close)

    def test_a_second_release_does_nothing(self):
        close_block(self.fk, 2)
        self.ring.next(10)
        self.ring.release()
        before = bytes(self.fk.mm)
        self.ring.release()
        self.assertEqual(bytes(self.fk.mm), before)
        self.assertEqual(self.ring.frames_returned, 2)

    def test_a_release_resumed_after_the_kernel_refilled_the_block(self):
        close_block(self.fk, 2, tag=1)
        self.ring.next(10)
        # the interrupted release got as far as the status write: the block is the kernel's again ...
        struct.pack_into('=I', self.fk.mm, 8, 0)
        # ... and the kernel fills block 1, then block 0 again, and closes it with unread frames
        close_block(self.fk, 1, tag=2)
        close_block(self.fk, 3, tag=3)
        self.assertEqual(self.fk.header(0)[2:4] + (self.fk.header(0)[6],), (USER | TMO, 3, 3))
        self.ring.release()                                     # the resumed release
        self.assertEqual(status(self.fk, 0), USER | TMO)        # not handed back unread
        self.assertEqual(self.ring.frames_returned, 2)
        self.assertEqual([self.ring.next(10).seq, self.ring.next(10).seq], [2, 3])

    def test_a_status_the_kernel_did_not_write(self):
        close_block(self.fk, 2)
        self.ring.next(10)
        struct.pack_into('=I', self.fk.mm, 8, 0)                # already the kernel's: nothing to write
        before = bytes(self.fk.mm)
        self.ring.release()
        self.assertEqual(bytes(self.fk.mm), before)


class Lies(unittest.TestCase):
    def setUp(self):
        self.fk, self.ring = opened()
        self.addCleanup(self.ring.close)
        close_block(self.fk, 3)

    def refuse(self, reason):
        with self.assertRaises(_py.RingCorrupt) as caught:
            self.ring.next(10)
        self.assertEqual(caught.exception.reason, reason)
        self.assertIsNone(self.ring.held)
        self.assertEqual(self.ring.exports(), 0)               # the refused block left no lease behind
        self.ring.close()                                       # closes without a second complaint,
        self.assertEqual(self.ring.accounting, 'inexact')       # and no count of this ring is called exact
        self.assertFalse(self.fk.alive)

    def test_a_sequence_gap(self):
        struct.pack_into('=Q', self.fk.mm, 24, 2)
        self.refuse('sequence')

    def test_a_block_longer_than_a_block(self):
        struct.pack_into('=I', self.fk.mm, 20, BLOCK + 16)
        self.refuse('block_len')

    def test_a_first_frame_inside_the_block_header(self):
        struct.pack_into('=I', self.fk.mm, 16, 40)
        self.refuse('first_offset')

    def test_a_count_no_block_could_hold(self):
        struct.pack_into('=I', self.fk.mm, 12, 0xffffffff)
        self.refuse('chain')


class Views(unittest.TestCase):
    """What the engine cannot release is something the consumer made from a view. It is detected when the
    block is given back: the block stays the consumer's, and the line that advances says why."""

    def setUp(self):
        self.fk, self.ring = opened()
        self.addCleanup(self.ring.close)
        close_block(self.fk, 2)
        close_block(self.fk, 1)
        self.block = self.ring.next(10)

    def held(self):
        with self.assertRaises(ViewHeld) as caught:
            self.ring.next(10)
        self.assertEqual(caught.exception.code, 'busy')
        self.assertIn('block 1', caught.exception.message)
        self.assertEqual(status(self.fk, 0), USER | TMO)        # the block is still the consumer's
        self.assertIs(self.ring.held, self.block)
        self.assertEqual(self.ring.frames_returned, 0)

    def freed(self):
        self.assertEqual(self.ring.next(10).seq, 2)
        self.assertEqual(status(self.fk, 0), 0)
        self.assertEqual(self.ring.frames_returned, 2)

    def test_no_view_no_complaint(self):
        self.block.view()
        self.block.view()
        self.freed()

    def test_a_kept_slice(self):
        kept = self.block.view()[48:60]
        self.held()
        self.assertEqual(len(bytes(kept)), 12)                  # still readable: the mapping is pinned, not gone
        self.held()                                             # and again, for as long as it is kept
        del kept
        self.freed()

    def test_a_memoryview_of_a_view(self):
        kept = memoryview(self.block.view())
        self.held()
        kept.release()
        self.freed()

    def test_a_buffer_taken_from_a_view(self):
        kept = pickle.PickleBuffer(self.block.view())           # as numpy.frombuffer would hold it
        self.held()
        kept.release()
        self.freed()

    def test_a_copy_is_not_a_view(self):
        kept = bytes(self.block.view()[48:60])
        self.freed()
        self.assertEqual(len(kept), 12)

    def test_the_count_of_exports(self):
        self.assertEqual(self.ring.exports(), 1)                # the lease
        a = self.block.view()
        b = a[10:20]
        self.assertEqual(self.ring.exports(), 1)                # views and slices hang on the one lease
        del a, b
        self.ring.release()
        self.assertEqual(self.ring.exports(), 0)


class Statistics(unittest.TestCase):
    """The kernel's counters are cleared by every read and its packet count includes the drops. The ring
    keeps the sums, so a number in a report is a total since the capture opened."""

    def setUp(self):
        self.fk, self.ring = opened()
        self.addCleanup(self.ring.close)

    def counts(self):
        return self.ring.kernel_stored, self.ring.kernel_dropped, self.ring.ring_freezes

    def flood(self, n):
        return [self.fk.deliver(frame()) for _ in range(n)].count('dropped')

    def test_the_sums_survive_the_kernel_clearing_its_own(self):
        self.assertEqual(self.counts(), (0, 0, 0))
        self.fk.deliver(frame())
        self.fk.deliver(frame())
        self.ring.stats()
        self.assertEqual(self.counts(), (2, 0, 0))
        self.fk.deliver(frame())
        self.ring.stats()
        self.ring.stats()
        self.assertEqual(self.counts(), (3, 0, 0))

    def test_a_read_whose_answer_cannot_be_kept_makes_the_counts_inexact(self):
        # The kernel answered and cleared its counters, and then the list the answer goes to could not grow (out of
        # memory). Those counts are gone; here they are drops only, which the identity of the report cannot show
        # (dropped frames are neither stored nor unread), so the ring must say it by itself.
        class Full(list):
            def extend(self, answers):
                for _ in answers:
                    pass
                raise MemoryError()
        self.fk._drops += 3
        self.ring._counted = (self.ring._counted[0], Full())
        with self.assertRaises(MemoryError):
            self.ring.stats()
        self.ring._counted = (self.ring._counted[0], [])
        self.ring.close()
        self.assertEqual((self.ring.kernel_dropped, self.ring.accounting), (0, 'inexact'))

    def test_stored_does_not_count_the_drops(self):
        dropped = self.flood(4 * PER_BLOCK + 40)                # nobody reads: the ring fills and freezes
        self.assertEqual(dropped, 40)
        self.ring.stats()
        self.assertEqual(self.counts(), (4 * PER_BLOCK, 40, 1))

    def test_a_losing_block_brings_the_counters_up_to_date(self):
        self.flood(4 * PER_BLOCK + 9)
        lost = []
        for _ in range(4):
            block = self.ring.next(10)
            lost.append((block.losing, block.lost_before))
        # all four closed before the first drop: the kernel marks the blocks it closes while drops are unread
        self.assertEqual(lost, [(False, 0)] * 4)
        self.assertEqual(self.fk.calls.count('stats'), 0)
        self.ring.release()                                     # the ring is free again: the queue thaws
        self.flood(PER_BLOCK + 1)
        block = self.ring.next(10)
        self.assertEqual((block.losing, block.lost_before), (True, 9))
        self.assertEqual(self.counts(), (5 * PER_BLOCK + 1, 9, 1))
        self.assertEqual(self.fk.calls.count('stats'), 1)       # one read, for the block that said LOSING

    def test_drops_are_reported_once(self):
        self.flood(4 * PER_BLOCK + 9)
        for _ in range(4):
            self.ring.next(10)
        self.ring.release()
        self.flood(4 * PER_BLOCK + 5)
        # the kernel's count has no time in it: the first block read after a drop reports all that is known
        lost = [self.ring.next(10).lost_before for _ in range(4)]
        self.assertEqual(lost, [14, 0, 0, 0])
        self.assertEqual(self.counts(), (8 * PER_BLOCK, 14, 2))

    def test_a_read_in_between_does_not_hide_the_drops_from_the_next_block(self):
        self.flood(4 * PER_BLOCK + 9)
        for _ in range(3):
            self.ring.next(10)
        self.ring.stats()                                       # clears the kernel's counters and its LOSING
        self.assertEqual(self.counts(), (4 * PER_BLOCK, 9, 1))
        block = self.ring.next(10)
        self.assertEqual(block.lost_before, 9)                  # from the sums, not from the flag

    def test_what_is_in_the_blocks_is_what_was_stored(self):
        self.flood(4 * PER_BLOCK + 40)
        in_blocks = 0
        for _ in range(4):
            in_blocks += self.ring.next(10).frames
        self.ring.release()
        self.ring.stats()
        self.assertEqual(in_blocks, self.ring.kernel_stored)
        self.assertEqual(self.ring.frames_returned, self.ring.kernel_stored)


class Close(unittest.TestCase):
    """Close stops the kernel first, then counts, then unmaps, then closes the socket. Closing the socket
    alone would not stop a mapped ring, so the first step is a filter that stores nothing."""

    def setUp(self):
        self.fk, self.ring = opened()
        self.addCleanup(self.ring.close, drain=False)
        self.addCleanup(self.fk.fail.clear)         # first: a failed test must not leave an injection armed

    def test_the_order(self):
        self.ring.close()
        self.assertEqual(self.fk.calls, ['open', 'attach', 'stats', 'rx_dropped', 'mac_rx', 'close'])
        self.assertEqual(self.fk.filter, bpf.DROP_ALL)
        self.assertTrue(self.fk.mm.closed)
        self.assertFalse(self.fk.alive)
        self.assertEqual(self.ring.accounting, 'exact')
        self.assertFalse(self.ring.pinned)

    def test_closed_is_closed(self):
        self.ring.close()
        calls = list(self.fk.calls)
        self.ring.close()
        self.ring.close(drain=False)
        self.ring.release()
        self.assertEqual(self.fk.calls, calls)
        for use in (lambda: self.ring.next(10), self.ring.stats):
            with self.assertRaises(CaptureError) as caught:
                use()
            self.assertIn('closed', caught.exception.message)

    def test_every_stored_frame_is_returned_or_unread(self):
        close_block(self.fk, 5)                 # read whole
        close_block(self.fk, 6)                 # read in part: 2 of 6
        close_block(self.fk, 7)                 # closed, never leased
        for _ in range(4):
            self.fk.deliver(frame())            # in the kernel's open block when the capture closes
        self.ring.next(10)
        self.ring.next(10)
        self.ring.release(taken=2)
        self.ring.close()
        self.assertEqual((self.ring.kernel_stored, self.ring.frames_returned, self.ring.frames_unread), (22, 7, 15))
        self.assertEqual(self.ring.accounting, 'exact')

    def test_a_block_still_held_was_handed_out(self):
        close_block(self.fk, 5)
        close_block(self.fk, 3)
        block = self.ring.next(10)
        view = block.view()
        self.ring.close()
        self.assertEqual((self.ring.kernel_stored, self.ring.frames_returned, self.ring.frames_unread), (8, 5, 3))
        self.assertEqual(self.ring.accounting, 'exact')
        self.assertIsNone(self.ring.held)
        with self.assertRaises(ValueError):
            view[0]

    def test_a_full_ring(self):
        for _ in range(4 * PER_BLOCK + 30):
            self.fk.deliver(frame())
        self.ring.next(10)
        self.ring.close()
        self.assertEqual((self.ring.kernel_stored, self.ring.kernel_dropped, self.ring.ring_freezes),
                         (4 * PER_BLOCK, 30, 1))
        self.assertEqual((self.ring.frames_returned, self.ring.frames_unread), (PER_BLOCK, 3 * PER_BLOCK))
        self.assertEqual(self.ring.accounting, 'exact')

    def test_a_ring_that_wrapped(self):
        for n in range(1, 8):                   # 7 blocks through 4: old sequence numbers lie around
            close_block(self.fk, n)
            self.ring.next(10)
        close_block(self.fk, 2)
        self.fk.deliver(frame())
        self.ring.close()
        self.assertEqual((self.ring.kernel_stored, self.ring.frames_returned, self.ring.frames_unread), (31, 28, 3))
        self.assertEqual(self.ring.accounting, 'exact')

    def test_nothing_is_stored_or_counted_after_the_first_step(self):
        close_block(self.fk, 3)
        attach = self.fk._attach

        def attach_then_traffic(program):
            attach(program)
            for _ in range(50):
                self.fk.deliver(frame())
        self.fk._attach = attach_then_traffic
        self.ring.close()
        self.assertEqual(self.fk.delivered, {'stored': 3, 'filtered': 50})
        self.assertEqual((self.ring.kernel_stored, self.ring.frames_unread, self.ring.accounting), (3, 3, 'exact'))

    def test_a_frame_that_was_already_past_the_filter(self):
        # On another processor a frame can be between the filter and the ring when the filter changes. It is
        # stored after the first look at the blocks and counted by the statistics read: the count is redone.
        close_block(self.fk, 3)
        stats, calls = self.fk._stats, []

        def late_frame_then_stats(log):
            if not calls:
                self.fk._fill(frame(), 46, 0, 0)
            calls.append(1)
            return stats(log)
        self.fk._stats = late_frame_then_stats
        self.ring.close()
        self.assertEqual(len(calls), 2)
        self.assertEqual((self.ring.kernel_stored, self.ring.frames_unread, self.ring.accounting), (4, 4, 'exact'))

    def test_counts_that_never_settle_are_not_called_exact(self):
        stats = self.fk._stats

        def always_one_more(log):
            self.fk._fill(frame(), 46, 0, 0)
            return stats(log)
        self.fk._stats = always_one_more
        self.ring.close()
        self.assertEqual(self.ring.accounting, 'inexact')
        self.assertFalse(self.fk.alive)

    def test_numbers_that_do_not_add_up_are_reported_as_they_are(self):
        close_block(self.fk, 3)
        self.fk.deliver(frame())
        self.fk._packets += 2                   # the kernel says it stored two frames that are in no block
        self.ring.close()
        self.assertEqual((self.ring.kernel_stored, self.ring.frames_returned, self.ring.frames_unread), (6, 0, 4))
        self.assertEqual(self.ring.accounting, 'inexact')

    def test_a_block_that_lies_when_the_capture_closes(self):
        close_block(self.fk, 3)
        close_block(self.fk, 2)
        self.ring.next(10)
        struct.pack_into('=I', self.fk.mm, BLOCK + 12, 0xffffffff)      # the unread block's frame count
        self.ring.close()
        self.assertEqual((self.ring.frames_returned, self.ring.frames_unread), (3, 0))
        self.assertEqual(self.ring.accounting, 'inexact')
        self.assertFalse(self.fk.alive)

    def test_the_fast_path_stops_the_kernel_and_does_not_count(self):
        close_block(self.fk, 3)
        self.ring.next(10)
        self.ring.close(drain=False)
        self.assertEqual(self.fk.calls, ['open', 'attach', 'close'])
        self.assertEqual(self.ring.accounting, 'not_drained')
        self.assertEqual(self.ring.frames_returned, 3)
        self.assertFalse(self.fk.alive)

    def test_the_netdev_drop_count_is_carried(self):
        self.fk.netdev_rx_dropped = 17
        self.ring.close()
        self.assertEqual(self.ring.netdev_rx_dropped, 17)

    def test_the_report_carries_the_netdev_drops_of_the_capture_window(self):
        self.fk.netdev_rx_dropped = 17
        self.ring.close()
        report = CaptureReport.of(self.ring, 'max_frames', 0, 0, 0, None, 'radiotap', {})
        self.assertEqual(report.to_json()['netdev_rx_dropped_delta'], 17)
        self.assertEqual(report.netdev_rx_dropped, 17)             # the 1.0.0 name reads the same value

    def test_an_unreadable_netdev_drop_count_is_null_in_the_report(self):
        self.fk.netdev_rx_dropped = None
        self.ring.close()
        report = CaptureReport.of(self.ring, 'max_frames', 0, 0, 0, None, 'radiotap', {})
        self.assertIsNone(report.to_json()['netdev_rx_dropped_delta'])

    def test_the_report_carries_the_macs_counts_of_the_capture_window(self):
        close_block(self.fk, 3)
        self.ring.next(10)
        self.ring.release()
        self.fk.mac_window = ({'received': 4, 'fifo_dropped': 1, 'reads': 2}, None)
        self.ring.close()
        doc = CaptureReport.of(self.ring, 'max_frames', 0, 0, 0, None, 'radiotap', {}).to_json()
        self.assertEqual([doc[k] for k in ('kernel_stored', 'mac_received', 'mac_fifo_dropped', 'mac_reads',
                                           'completeness', 'completeness_unavailable')], [3, 4, 1, 2, 0.75, None])

    def test_a_report_without_the_macs_counts_says_why(self):
        self.ring.close()
        doc = CaptureReport.of(self.ring, 'max_frames', 0, 0, 0, None, 'radiotap', {}).to_json()
        self.assertIsNone(doc['completeness'])
        self.assertEqual(doc['completeness_unavailable']['code'], 'no_ethtool')

    def test_a_ring_not_yet_counted_has_no_mac_window(self):
        doc = CaptureReport.of(self.ring, 'max_frames', 0, 0, 0, None, 'radiotap', {}).to_json()
        self.assertEqual(doc['completeness_unavailable']['code'], 'open')

    def test_a_kept_slice_pins_the_mapping_and_nothing_else(self):
        close_block(self.fk, 3)
        kept = self.ring.next(10).view()[48:60]
        with self.assertRaises(ViewHeld) as caught:
            self.ring.close()
        self.assertIn('closed', caught.exception.message)
        self.assertTrue(self.ring.pinned)
        self.assertEqual(self.fk.calls, ['open', 'attach', 'stats', 'rx_dropped', 'mac_rx', 'close'])
        self.assertEqual(self.ring.accounting, 'exact')
        self.assertEqual(self.fk.filter, bpf.DROP_ALL)          # pinned memory, no frames, no CPU
        self.assertTrue(self.fk.alive)
        self.assertEqual(len(bytes(kept)), 12)                  # and still safe to read
        self.ring.close()                                       # closed is closed: no second complaint
        mapping = weakref.ref(self.fk.mm)
        del self.fk.mm, caught
        self.assertIsNotNone(mapping())
        del kept
        self.assertIsNone(mapping())                            # the ring let go: the mapping dies with the slice

    def test_released_blocks_are_not_counted_again(self):
        for _ in range(4 * PER_BLOCK + 30):
            self.fk.deliver(frame())
        for _ in range(4):
            self.ring.next(10)
        self.ring.release()                     # all four are the kernel's again, with their old counts in them
        self.ring.close()
        self.assertEqual((self.ring.frames_returned, self.ring.frames_unread), (4 * PER_BLOCK, 0))
        self.assertEqual(self.ring.accounting, 'exact')

    def test_every_step_runs_when_an_earlier_one_failed(self):
        self.fk.fail[1] = OSError(errno.ENOMEM, 'attach refused')
        with self.assertRaises(OSError) as caught:
            self.ring.close()
        self.assertEqual(caught.exception.errno, errno.ENOMEM)
        self.assertEqual(self.fk.calls, ['open', 'attach', 'close'])    # not quiet: nothing to count
        self.assertEqual(self.ring.accounting, 'not_drained')
        self.assertTrue(self.fk.mm.closed)
        self.assertFalse(self.fk.alive)

    def test_an_interrupt_is_raised_before_any_other_error(self):
        self.fk.fail[2] = OSError(errno.EIO, 'statistics refused')
        self.fk.fail[3] = KeyboardInterrupt()
        with self.assertRaises(KeyboardInterrupt) as caught:
            self.ring.close()
        self.assertEqual(self.fk.calls, ['open', 'attach', 'stats', 'close'])
        self.assertIn('statistics refused', ''.join(caught.exception.__notes__))
        self.assertTrue(self.fk.mm.closed)
        self.assertEqual(self.ring.accounting, 'not_drained')
        # the interrupted step did not happen; the next close does it, and only it
        self.assertFalse(self.fk.socket_closed)
        self.ring.close()
        self.assertEqual(self.fk.calls, ['open', 'attach', 'stats', 'close', 'close'])
        self.assertFalse(self.fk.alive)
        self.ring.close()
        self.assertEqual(len(self.fk.calls), 5)


class Ends(unittest.TestCase):
    def setUp(self):
        self.fk, self.ring = opened()
        self.addCleanup(self.ring.close)

    def test_the_interface_went_down(self):
        close_block(self.fk, 2)
        self.fk.error = errno.ENETDOWN
        self.assertEqual(self.ring.next(1000).frames, 2)        # what was closed before is still delivered
        self.assertIsNone(self.ring.ended)
        self.assertIsNone(self.ring.next(1000))
        self.assertEqual(self.ring.ended, 'iface_down')
        polls = self.fk.calls.count('poll')
        self.assertIsNone(self.ring.next(1000))                 # ended: no further wait
        self.assertEqual(self.fk.calls.count('poll'), polls)

    def test_the_interface_left_monitor_mode(self):
        self.fk.type = 1                                        # ARPHRD_ETHER: a station interface again
        self.assertIsNone(self.ring.next(1000))
        self.assertEqual(self.ring.ended, 'iface_down')
        self.assertEqual(self.fk.calls.count('poll'), 1)        # seen at the first idle slice

    def test_any_other_socket_error_is_an_error(self):
        self.fk.error = errno.ENOBUFS
        with self.assertRaises(CaptureError) as caught:
            self.ring.next(1000)
        self.assertEqual((caught.exception.code, caught.exception.errno), ('kernel', errno.ENOBUFS))


if __name__ == '__main__':
    unittest.main()
