# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""open(): a capture that streams, read as owned frames or as blocks of the ring, until it is closed.

Against the fake kernel. What must hold however a stream is read, left and taken up again: every frame the
kernel stored is handed out once or counted unread, in order, never twice and never skipped; the report adds up
and says so; nothing stays open after the close.
"""
import errno
import itertools
import struct
import threading
import time
import unittest

import interrupts
from fakekernel import FakeKernel
from rtl8814au import _capture
from rtl8814au._capture import _impl, _py, bpf, frame as framemod, ring as ringmod, session
from rtl8814au._capture.frame import Block, Frame
from rtl8814au._capture.ring import ViewHeld
from rtl8814au.errors import CaptureError

OFDM = bytes.fromhex('00001200' '2e480000' '10' '6c' '6414' '4001' 'c9' '00' '0000')
SEC = 1765238400
ENGINE = (session.__file__, _py.__file__, ringmod.__file__, framemod.__file__, _impl.__file__)


def frame(i, size=60):
    return OFDM + struct.pack('<I', i) + bytes(size - len(OFDM) - 4)


def number(f):
    return struct.unpack_from('<I', f.data, len(OFDM))[0]


def arrive(fk, n, start=0):
    """n numbered frames reach the socket; then the retire timer closes their block."""
    def run():
        for i in range(start, start + n):
            fk.deliver(frame(i), sec=SEC, nsec=i)
        fk.tick()
    return run


class Base(unittest.TestCase):
    def setUp(self):
        self.fk = FakeKernel()

    def open(self, fk=None, store='full', clock=None, **ring):
        fk = self.fk if fk is None else fk
        geometry = dict(block_bytes=65536, blocks=4, retire_ms=100)
        geometry.update(ring)
        return session._open(fk, store, geometry['block_bytes'], geometry['blocks'], geometry['retire_ms'],
                             fk.clock if clock is None else clock)

    def exact(self, report, returned):
        self.assertEqual((report.frames_returned, report.accounting), (returned, 'exact'))
        self.assertEqual(report.kernel_stored, report.frames_returned + report.frames_unread)


class Frames(Base):
    def test_frames_in_order_across_blocks(self):
        self.fk.script.extend([arrive(self.fk, 3), arrive(self.fk, 4, start=3)])
        with self.open() as cap:
            got = list(cap.frames(max_frames=7))
        self.assertEqual([number(f) for f in got], list(range(7)))
        self.assertTrue(all(isinstance(f, Frame) for f in got))
        self.assertEqual([f.ts_ns for f in got], [SEC * 10**9 + i for i in range(7)])
        self.assertEqual(got[0].rtap['freq'], 5220)                 # owned: readable after the close
        report = cap.close()
        self.assertEqual(report.ended, 'max_frames')
        self.exact(report, 7)
        self.assertFalse(self.fk.alive)

    def test_frames_left_in_a_block_are_counted_unread(self):
        self.fk.script.append(arrive(self.fk, 6))
        cap = self.open()
        self.assertEqual([number(f) for f in cap.frames(max_frames=2)], [0, 1])
        report = cap.close()
        self.assertEqual((report.frames_returned, report.frames_unread, report.kernel_stored), (2, 4, 6))
        self.exact(report, 2)

    def test_the_next_call_takes_up_where_the_last_one_stopped(self):
        self.fk.script.extend([arrive(self.fk, 5), arrive(self.fk, 3, start=5)])
        cap = self.open()
        first = [number(f) for f in cap.frames(max_frames=2)]
        for f in cap.frames():
            if number(f) == 3:
                break                                               # a consumer that leaves in the middle
        rest = [number(f) for f in cap.frames(max_frames=4)]
        self.assertEqual((first, rest), ([0, 1], [4, 5, 6, 7]))
        self.exact(cap.close(), 8)

    def test_one_iterator_at_a_time(self):
        self.fk.script.append(arrive(self.fk, 4))
        cap = self.open()
        it = cap.frames()
        next(it)
        for second in (cap.frames, cap.blocks):
            with self.assertRaises(CaptureError) as caught:
                second()
            self.assertEqual(caught.exception.code, 'busy')
        del it                                                      # the reader let go: the capture is free
        self.assertEqual([number(f) for f in cap.frames(max_frames=3)], [1, 2, 3])
        cap.close()

    def test_a_timeout_is_the_longest_wait_for_the_next_block(self):
        self.fk.script.extend([arrive(self.fk, 2), lambda: 'idle'])
        cap = self.open()
        t0 = self.fk.now_ns
        got = list(cap.frames(timeout_ms=600))
        self.assertEqual(([number(f) for f in got], cap.ended), ([0, 1], 'timeout'))
        self.assertGreaterEqual(self.fk.now_ns - t0, 600 * 1000000)
        self.assertEqual(cap.close().ended, 'timeout')

    def test_without_a_timeout_it_waits(self):
        self.fk.script.extend([lambda: 'idle'] * 9 + [arrive(self.fk, 2)])
        cap = self.open()
        self.assertEqual(len(list(cap.frames(max_frames=2))), 2)
        cap.close()

    def test_the_interface_went_down(self):
        self.fk.script.extend([arrive(self.fk, 2), lambda: setattr(self.fk, 'error', errno.ENETDOWN)])
        cap = self.open()
        self.assertEqual([number(f) for f in cap.frames()], [0, 1])
        self.assertEqual(cap.ended, 'iface_down')
        self.exact(cap.close(), 2)

    def test_the_frame_maker_is_asked_once_and_its_frames_are_handed_out(self):
        calls = []

        class Mine(framemod.PyFrame):
            __slots__ = ()

        def maker():
            calls.append(1)
            return _py.frames, Mine
        real = _impl.frame_maker
        _impl.frame_maker = maker
        try:
            self.fk.script.extend([arrive(self.fk, 2), arrive(self.fk, 2, start=2)])
            cap = self.open()
            got = list(cap.frames(max_frames=4))
            cap.close()
        finally:
            _impl.frame_maker = real
        self.assertEqual(calls, [1])
        self.assertEqual([type(f) for f in got], [Mine] * 4)


class Blocks(Base):
    def test_blocks_are_lent_one_at_a_time(self):
        self.fk.script.extend([arrive(self.fk, 3), arrive(self.fk, 2, start=3)])
        cap = self.open()
        seen = []
        for block in cap.blocks(timeout_ms=300):
            self.assertIsInstance(block, Block)
            view = block.view()
            seen.append((block.seq, block.frames, view.readonly))
            if block.seq == 1:
                first = view
        self.assertEqual(seen, [(1, 3, True), (2, 2, True)])
        with self.assertRaises(ValueError):
            first[0]                                                # released when the next block was lent
        self.exact(cap.close(), 5)

    def test_a_slice_kept_past_its_block_is_refused_where_the_reader_moves_on(self):
        self.fk.script.extend([arrive(self.fk, 1), arrive(self.fk, 1, start=1)])
        cap = self.open()
        it = cap.blocks()
        kept = next(it).view()[0:8]
        with self.assertRaises(ViewHeld):
            next(it)
        del kept
        del it
        self.assertEqual([b.seq for b in cap.blocks(timeout_ms=300)], [2])        # the refused one was handed already
        self.exact(cap.close(), 2)


class Stop(Base):
    def test_stop_ends_the_stream_at_the_next_block(self):
        cap = self.open()
        arrive(self.fk, 2)()
        arrive(self.fk, 2, start=2)()                               # two closed blocks wait in the ring
        it = cap.frames()
        self.assertEqual(number(next(it)), 0)
        cap.stop()
        self.assertEqual([number(f) for f in it], [1])                # the block in hand is finished
        self.assertEqual(cap.ended, 'interrupted')
        report = cap.close()
        self.assertEqual((report.ended, report.frames_returned, report.frames_unread), ('interrupted', 2, 2))
        self.exact(report, 2)

    def test_stop_while_it_waits(self):
        self.fk.script.extend([lambda: 'idle', lambda: cap.stop() or 'idle'])
        cap = self.open()
        self.assertEqual(list(cap.blocks()), [])
        self.assertEqual(cap.close().ended, 'interrupted')


class OpenAndClose(Base):
    def test_what_open_is_given(self):
        with self.open(store='radiotap', block_bytes=8192, blocks=3, retire_ms=25) as cap:
            pass
        self.assertEqual(self.fk.program, bpf.capture_program(803, 'radiotap'))
        self.assertEqual((self.fk.block_bytes, self.fk.blocks, self.fk.retire_ms), (8192, 3, 25))
        report = cap.close()
        self.assertEqual((report.snaplen, report.ring), ('radiotap', {'block_bytes': 8192, 'blocks': 3,
                                                                      'retire_ms': 25}))
        self.assertEqual(report.engine, _capture.engine_info())

    def test_arguments_are_refused_before_anything_opens(self):
        for kw in (dict(store='all'), dict(store=0), dict(store=True), dict(block_bytes=0), dict(blocks=1.5),
                   dict(retire_ms=0), dict(ifname='')):
            args = dict(ifname='wlan0')
            args.update(kw)
            with self.assertRaises(CaptureError, msg=repr(kw)) as caught:
                _capture.open(**args)
            self.assertEqual(caught.exception.code, 'invalid_argument', kw)

    def test_a_ring_the_kernel_refuses(self):
        self.fk.fail[0] = OSError(12, 'injected')
        with self.assertRaises(CaptureError) as caught:
            self.open()
        self.assertEqual((caught.exception.code, caught.exception.errno), ('kernel', 12))
        self.assertFalse(self.fk.mm is not None and self.fk.alive)

    def test_a_reader_that_is_still_alive_hands_out_nothing_after_the_close(self):
        self.fk.script.append(arrive(self.fk, 5))
        cap = self.open()
        it = cap.frames()
        self.assertEqual(number(next(it)), 0)
        report = cap.close()
        self.assertEqual(list(it), [])                                  # the rest of the block is not handed out
        self.assertEqual((report.frames_returned, report.frames_unread), (1, 4))
        self.exact(report, 1)
        blocks = self.open(FakeKernel())
        lent = blocks.blocks(timeout_ms=100)
        blocks.close()
        self.assertEqual(list(lent), [])

    def test_each_read_says_why_it_ended(self):
        self.fk.script.extend([arrive(self.fk, 2), lambda: 'idle'])
        cap = self.open()
        list(cap.frames(max_frames=1))
        self.assertEqual(cap.ended, 'max_frames')
        it = cap.frames(timeout_ms=100)
        self.assertIsNone(cap.ended)                                    # a new read has not ended yet
        list(it)
        self.assertEqual(cap.ended, 'timeout')
        cap.close()

    def test_close_is_said_once_and_a_closed_capture_reads_nothing(self):
        cap = self.open()
        first = cap.close()
        self.assertIs(cap.close(), first)
        for call in (cap.frames, cap.blocks, cap.stats):
            with self.assertRaises(CaptureError):
                call()

    def test_a_close_refused_for_a_kept_slice_still_says_the_report(self):
        self.fk.script.append(arrive(self.fk, 2))
        cap = self.open()
        kept = next(cap.blocks()).view()[0:8]
        with self.assertRaises(ViewHeld) as caught:
            cap.close()
        report = caught.exception.report
        self.assertEqual((report.frames_returned, report.frames_unread), (2, 0))       # lent whole, as a block
        self.assertIs(cap.close(), report)                                              # the same one again
        del kept

    def test_two_threads_cannot_both_get_a_reader(self):
        cap = self.open()
        free, entered = cap._free, threading.Event()

        def slow():
            free()
            entered.set()
            time.sleep(0.2)                     # the other thread asks while this one is between check and hand-out
        cap._free = slow
        got, refused = [], []

        def take():
            try:
                got.append(cap.frames(timeout_ms=50))
            except CaptureError as error:
                refused.append(error.code)
        first = threading.Thread(target=take)
        first.start()
        self.assertTrue(entered.wait(5))
        cap._free = free
        take()
        first.join()
        self.assertEqual((len(got), refused), (1, ['busy']))
        del got[:]
        cap.close()

    def test_stats_while_it_runs(self):
        self.fk.script.extend([arrive(self.fk, 3), arrive(self.fk, 2, start=3)])
        cap = self.open()
        list(cap.frames(max_frames=4))
        now = cap.stats()
        self.assertEqual((now.ended, now.kernel_stored, now.frames_returned), ('max_frames', 5, 3))
        self.assertIsNone(now.cut)                                  # a stream does not look at its frames
        cap.close()

    def test_an_exception_in_the_with_block_closes_it_and_goes_up(self):
        self.fk.script.append(arrive(self.fk, 3))
        with self.assertRaises(ZeroDivisionError):
            with self.open() as cap:
                next(cap.frames())
                1 / 0
        self.assertFalse(self.fk.alive)
        self.exact(cap.close(), 1)

    def test_the_package_offers_it(self):
        self.assertIs(_capture.open, session.stream)
        self.assertIn('open', _capture.__all__)


class EveryWayOut(Base):
    """A stream of three blocks read by a reader that takes an interrupt and goes on, with the interrupt at
    every place one can arrive in the engine. However it went, the reader received frames 0..N-1 once each, in
    order, and the close says so."""

    def scenario(self, fk, received, c_clock=False):
        fk.script.extend([arrive(fk, 3), arrive(fk, 4, start=3), lambda: 'idle', arrive(fk, 2, start=7)])
        clock = itertools.count(10**9, 10**6).__next__ if c_clock else None
        cap = None
        while cap is None:
            try:
                cap = self.open(fk, clock=clock)
            except KeyboardInterrupt:
                if fk.mm is not None and fk.alive:
                    self.fail('an open that was interrupted left its socket open')
                return None
        while len(received) < 9 and cap.ended is None:
            try:
                for f in cap.frames(max_frames=9 - len(received)):
                    received.append(number(f))
            except KeyboardInterrupt:
                pass
        self.close_interrupted = False
        while True:
            try:
                return cap.close()
            except KeyboardInterrupt:
                self.close_interrupted = True

    def sweep(self, c_clock):
        total = interrupts.places(ENGINE, 'arrival', lambda: self.scenario(FakeKernel(), [], c_clock))
        self.assertGreater(total, 100)
        for n in range(total):
            fk = FakeKernel()
            received = []
            with interrupts.Trap(ENGINE, n, 'arrival') as trap:
                report = self.scenario(fk, received, c_clock)
            where = 'place %d (%s)' % (n, trap.fired)
            self.assertIsNotNone(trap.fired, where)
            self.assertFalse(fk.mm is not None and fk.alive, where)
            if report is None:                                      # the interrupt came in the open
                continue
            self.assertEqual(received, list(range(len(received))), where)
            self.assertEqual(report.frames_returned, len(received), where)
            if self.close_interrupted and report.accounting == 'not_drained':
                continue                # the close was cut short before it counted, and the report says so
            self.assertEqual(report.accounting, 'exact', where)
            self.assertEqual(report.kernel_stored, report.frames_returned + report.frames_unread, where)

    def test_an_interrupt_in_the_hand_out_of_a_reader_leaves_the_capture_readable(self):
        # CPython 3.14 and later call a with statement's __enter__ before its handler is in place: an interrupt
        # that arrives as the call returns skips the __exit__, and a lock taken there stays taken for good
        for ask in (lambda cap: cap.frames(), lambda cap: cap.blocks()):
            # The reader handed out is kept, and the interrupt is caught outside the trap: a reader dropped inside
            # it would be finalized under the trap, and a place counted there is not a place of the hand-out.
            cap = self.open(FakeKernel())
            with interrupts.Trap(ENGINE, -1, 'arrival') as count:
                kept = ask(cap)
            cap.close()
            del kept
            self.assertGreater(count.count, 0)
            for n in range(count.count):
                fk = FakeKernel()
                cap = self.open(fk)
                try:
                    with interrupts.Trap(ENGINE, n, 'arrival') as trap:
                        kept = ask(cap)
                except KeyboardInterrupt:
                    kept = None
                self.assertIsNone(kept, 'place %d: the hand-out was not interrupted' % n)
                where = 'place %d (%s)' % (n, trap.fired)
                self.assertIsNotNone(trap.fired, where)
                again = []

                def take():
                    try:
                        again.append(type(ask(cap)).__name__)
                    except CaptureError as error:
                        again.append(error.code)
                asker = threading.Thread(target=take, daemon=True)
                asker.start()
                asker.join(5)
                self.assertEqual(again, ['generator'], where)       # neither waiting for good nor refused
                cap.close()
                self.assertFalse(fk.alive, where)

    def test_the_scenario_itself(self):
        received = []
        report = self.scenario(self.fk, received)
        self.assertEqual((received, report.ended), (list(range(9)), 'max_frames'))
        self.exact(report, 9)

    def test_an_interrupt_wherever_one_can_arrive(self):
        self.sweep(False)

    def test_an_interrupt_wherever_one_can_arrive_with_a_clock_in_c(self):
        self.sweep(True)


if __name__ == '__main__':
    unittest.main()
