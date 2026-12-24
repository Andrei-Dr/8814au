# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Every way out of a capture, taken mechanically.

One reader scenario is run again and again with an interrupt or an error injected at a different place each
time: at every call into the kernel, before and after the call took effect, and at every line of the engine.
After each run nothing may be left open, and where the reader goes on after the interrupt, no block may be
lost, handed out twice or miscounted. Then the two exits no caller makes: a capture that was dropped without a
close, and a capture inherited by a forked child.
"""
import errno
import gc
import os
import struct
import sys
import unittest
import warnings

import interrupts
from fakekernel import FakeKernel, USER, LOSING, TMO
from rtl8814au._capture import bpf, frame as framemod, ring as ringmod
from rtl8814au._capture.ring import CaptureForked, Ring

BLOCK = 4096
PROGRAM = bpf.capture_program(803, 'radiotap')
ENGINE = (ringmod.__file__, framemod.__file__)
CLEAN_CALLS = ['open', 'poll', 'poll', 'lost', 'poll', 'stats', 'attach', 'stats', 'rx_dropped', 'mac_rx', 'close']


def frame(tag=0):
    return bytes([0, 0]) + struct.pack('<H', 18) + bytes([tag]) * 42


def arrive(fk, n, drops=0):
    def run():
        for _ in range(n):
            fk.deliver(frame())
        fk._drops += drops              # frames the kernel had to drop: the block closes marked LOSING
        fk.tick()
    return run


def open_ring(fk):
    return Ring(fk, block_bytes=BLOCK, blocks=4, retire_ms=25, program=PROGRAM, clock=fk.clock)


def traffic(fk):
    """Three blocks: one already closed, one that closes during the first wait, one behind an idle wait."""
    arrive(fk, 2)()
    fk.script.extend([arrive(fk, 3), lambda: 'idle', arrive(fk, 4, drops=2)])


def reader(fk):
    """Open, read three blocks, close; an exception on the way closes on the fast path, as a `with` does."""
    ring = open_ring(fk)
    try:
        traffic(fk)
        for _ in range(3):
            ring.next(1000).view()
        ring.release(taken=1)
        ring.close()
    except BaseException:
        ring.close(drain=False)
        raise
    return ring


class Trap(object):
    """Raise KeyboardInterrupt at line event number n inside the engine's files (never, for n < 0)."""

    def __init__(self, n):
        self.n = n
        self.lines = 0
        self.fired = None

    def __enter__(self):
        sys.settrace(self._calls)
        return self

    def __exit__(self, *exc):
        sys.settrace(None)

    def _calls(self, frame, event, arg):
        return self._lines if frame.f_code.co_filename in ENGINE else None

    def _lines(self, frame, event, arg):
        if event == 'line':
            if self.lines == self.n:
                self.lines += 1
                self.fired = '%s:%d' % (frame.f_code.co_name, frame.f_lineno)
                raise KeyboardInterrupt(self.fired)     # raising also switches the tracing off
            self.lines += 1
        return self._lines


def lines_of(run):
    with Trap(-1) as trap:
        run()
    return trap.lines


class Clean(unittest.TestCase):
    def nothing_left(self, fk, where):
        """Whatever was opened is closed: the socket, the mapping, and with it every view."""
        if fk.mm is not None:
            self.assertTrue(fk.mm.closed, where)
            self.assertTrue(fk.socket_closed, where)

    def quiet_gc(self, where):
        """A capture that was closed has no finalizer left to complain."""
        with warnings.catch_warnings(record=True) as seen:
            warnings.simplefilter('always')
            gc.collect()
        self.assertEqual([str(w.message) for w in seen if w.category is ResourceWarning], [], where)


class BackendCalls(Clean):
    def test_the_scenario_itself(self):
        fk = FakeKernel()
        ring = reader(fk)
        self.assertEqual(fk.calls, CLEAN_CALLS)
        self.assertEqual((ring.kernel_stored, ring.kernel_dropped, ring.frames_returned, ring.frames_unread,
                          ring.accounting), (9, 2, 6, 3, 'exact'))
        self.nothing_left(fk, 'clean')

    def inject(self, make, skip=()):
        for k, name in enumerate(CLEAN_CALLS):
            for when in ('fail', 'fail_after'):
                if (name, when) in skip:
                    continue
                where = '%s at call %d (%s)' % (when, k, name)
                fk = FakeKernel()
                error = make()
                getattr(fk, when)[k] = error
                with self.assertRaises(type(error), msg=where) as caught:
                    reader(fk)
                self.assertIs(caught.exception, error, where)
                self.nothing_left(fk, where)
                del caught
                self.quiet_gc(where)

    def test_an_interrupt_at_every_call(self):
        self.inject(KeyboardInterrupt)

    def test_an_error_at_every_call(self):
        # a close() that reports an error has still given the descriptor up, so that one comes after the effect
        self.inject(lambda: OSError(errno.EIO, 'injected'), skip=(('close', 'fail'),))


class LetGo(Clean):
    """What a finalizer, a forked child and a failed open run. Once it has begun, it closes the socket,
    wherever an interrupt cuts it short."""

    def test_an_interrupt_wherever_one_can_arrive_still_closes_the_socket(self):
        def held():
            fk = FakeKernel()
            ring = open_ring(fk)
            arrive(fk, 2)()
            block = ring.next(1000)
            block.view()
            block.view()
            ring._finalizer.detach()            # the test plays the finalizer itself
            return fk, ring
        fk, ring = held()
        total = interrupts.places((ringmod.__file__,), 'arrival', lambda: ringmod._let_go(ring._hold, False))
        self.assertGreater(total, 6)
        self.assertTrue(fk.socket_closed and fk.mm.closed)
        for n in range(1, total):               # place 0 is its own entry: nothing has begun
            fk, ring = held()
            with interrupts.Trap((ringmod.__file__,), n, 'arrival') as trap:
                with self.assertRaises(KeyboardInterrupt):
                    ringmod._let_go(ring._hold, False)
            self.assertTrue(fk.socket_closed, 'place %d (%s)' % (n, trap.fired))


class Lines(Clean):
    def test_an_interrupt_at_every_line_and_the_reader_gives_up(self):
        total = lines_of(lambda: reader(FakeKernel()))
        self.assertGreater(total, 150)
        with warnings.catch_warnings(record=True) as seen:
            warnings.simplefilter('always')
            for n in range(total):
                fk = FakeKernel()
                with Trap(n) as trap:
                    with self.assertRaises(KeyboardInterrupt):
                        reader(fk)
                self.assertIsNotNone(trap.fired, n)
                self.nothing_left(fk, trap.fired)
            gc.collect()
        self.assertEqual([str(w.message) for w in seen], [])     # and no finalizer had anything left to do

    def read_on(self, ring, got):
        """A reader that takes an interrupt and goes on. A block the ring holds that this reader never
        received (the interrupt came between the lease and the return) is taken, not skipped."""
        last = None
        while len(got) < 3:
            try:
                block = ring.held
                if block is None or block is last:
                    block = ring.next(1000)
                    if block is None:
                        return
                last = block
                got.append((block.seq, block.frames))
                block.view()
            except KeyboardInterrupt:
                pass

    def goes_on(self, where, least):
        """The reader takes an interrupt at place n and goes on; the capture is then closed and judged."""
        def run(n):
            fk = FakeKernel()
            ring = open_ring(fk)
            traffic(fk)
            got = []
            with interrupts.Trap(ENGINE, n, where) as trap:
                self.read_on(ring, got)
            return fk, ring, got, trap
        total = run(-1)[3].count
        self.assertGreater(total, least)
        for n in range(total):
            fk, ring, got, trap = run(n)
            self.assertEqual(got, [(1, 2), (2, 3), (3, 4)], trap.fired)         # in order, none twice, none lost
            self.assertEqual([fk.header(i)[2] for i in range(3)], [0, 0, USER | TMO | LOSING], trap.fired)
            ring.close()
            self.nothing_left(fk, trap.fired)
            self.assertEqual((ring.frames_returned, ring.frames_unread, ring.blocks_seen), (9, 0, 3), trap.fired)
            yield ring, trap

    def test_an_interrupt_at_every_line_and_the_reader_goes_on(self):
        # The kernel's counters are cleared by a read, so what a read returned must never be lost: wherever
        # the interrupt came, the counts are all there and the capture is exact.
        for ring, trap in self.goes_on('line', 60):
            self.assertEqual((ring.kernel_stored, ring.kernel_dropped, ring.accounting), (9, 2, 'exact'), trap.fired)

    def test_an_interrupt_wherever_one_can_arrive_and_the_reader_goes_on(self):
        for ring, trap in self.goes_on('arrival', 30):
            self.assertEqual((ring.kernel_stored, ring.kernel_dropped, ring.accounting), (9, 2, 'exact'), trap.fired)

    def test_where_a_read_cannot_land_inside_its_call_an_interrupted_read_is_owned_up_to(self):
        # another interpreter than CPython: nothing promises that no interrupt comes between the kernel's
        # answer and its landing, so a read that began and did not finish makes the capture inexact
        ringmod._LANDS = False
        self.addCleanup(setattr, ringmod, '_LANDS', True)
        inexact = set()
        for ring, trap in self.goes_on('line', 60):
            if ring.accounting == 'exact':
                self.assertEqual((ring.kernel_stored, ring.kernel_dropped), (9, 2), trap.fired)
            else:
                self.assertEqual(ring.accounting, 'inexact', trap.fired)
                self.assertEqual(trap.fired.split(':')[0], '_fold', trap.fired)
                inexact.add(trap.fired)
        self.assertGreaterEqual(len(inexact), 1, inexact)

    def test_an_interrupt_at_every_line_of_a_close(self):
        def run(n):
            fk = FakeKernel()
            ring = open_ring(fk)
            arrive(fk, 2)()
            arrive(fk, 3)()
            fk.deliver(frame())
            ring.next(10).view()
            with Trap(n) as trap:
                try:
                    ring.close()
                except KeyboardInterrupt:
                    pass
            return fk, ring, trap
        total = run(-1)[2].lines
        self.assertGreater(total, 40)
        for n in range(total):
            fk, ring, trap = run(n)
            ring.close()                                        # the next close finishes what was interrupted
            self.nothing_left(fk, trap.fired)
            self.assertIn(ring.accounting, ('exact', 'inexact', 'not_drained'), trap.fired)
            if ring.accounting == 'exact':
                self.assertEqual((ring.kernel_stored, ring.frames_returned, ring.frames_unread), (6, 2, 4), trap.fired)
            calls = list(fk.calls)
            ring.close()
            self.assertEqual(fk.calls, calls, trap.fired)
            self.quiet_gc(trap.fired)

    def test_an_interrupt_at_every_line_of_an_open(self):
        def run(n):
            fk = FakeKernel()
            ring = None
            with Trap(n) as trap:
                try:
                    ring = open_ring(fk)
                except KeyboardInterrupt:
                    pass
            return fk, ring, trap
        fk, ring, trap = run(-1)
        ring.close()
        self.assertGreater(trap.lines, 30)
        with warnings.catch_warnings(record=True) as seen:
            warnings.simplefilter('always')
            for n in range(trap.lines):
                fk, ring, trap = run(n)
                self.assertIsNone(ring, trap.fired)
                self.nothing_left(fk, trap.fired)           # nobody got the capture, so the open undid itself
            gc.collect()
        self.assertEqual([str(w.message) for w in seen], [])


class Abandoned(Clean):
    """A capture dropped without a close: reference counting alone must free it, at once and loudly."""

    def test_dropped_while_a_block_and_a_view_are_out(self):
        fk = FakeKernel()
        ring = open_ring(fk)
        arrive(fk, 2)()
        view = ring.next(10).view()
        gc.disable()
        try:
            with warnings.catch_warnings(record=True) as seen:
                warnings.simplefilter('always')
                del ring
            self.nothing_left(fk, 'dropped')                    # no collector ran: there is no cycle to find
        finally:
            gc.enable()
        self.assertEqual([w.category for w in seen], [ResourceWarning])
        self.assertIn('never closed', str(seen[0].message))
        self.assertEqual(fk.calls, ['open', 'close'])           # a finalizer talks to the kernel as little as it can
        with self.assertRaises(ValueError):
            view[0]

    def test_dropped_while_a_slice_is_kept(self):
        fk = FakeKernel()
        ring = open_ring(fk)
        arrive(fk, 2)()
        kept = ring.next(10).view()[48:60]
        with warnings.catch_warnings(record=True):
            warnings.simplefilter('always')
            del ring
        self.assertTrue(fk.socket_closed)
        self.assertEqual(len(bytes(kept)), 12)                  # pinned by the slice, and safe

    def test_a_closed_capture_is_not_complained_about(self):
        fk = FakeKernel()
        ring = open_ring(fk)
        ring.close()
        del ring
        self.quiet_gc('closed')

    def test_an_open_that_was_refused_leaves_nothing(self):
        fk = FakeKernel()
        fk.fail_after[0] = MemoryError()                        # the kernel opened; the engine could not go on
        with self.assertRaises(MemoryError):
            open_ring(fk)
        self.nothing_left(fk, 'open')
        self.quiet_gc('open')


@unittest.skipUnless(hasattr(os, 'fork'), 'needs fork')
class Forked(unittest.TestCase):
    """A child inherits the socket and the mapping, and both are the parent's: the child may close its copies
    and nothing more. A filter attached, a counter read or a block handed back in the child would be done to
    the parent's capture."""

    def test_the_child_cannot_touch_the_parents_capture(self):
        fk = FakeKernel()
        ring = open_ring(fk)
        arrive(fk, 2)()
        arrive(fk, 3)()
        ring.next(10)
        pid = os.fork()
        if pid == 0:
            code = 1
            try:
                calls = list(fk.calls)
                for use in (lambda: ring.next(10), ring.stats):
                    try:
                        use()
                    except CaptureForked:
                        continue
                    os._exit(2)
                ring.release()                                  # must not hand the parent's block back
                if fk.header(0)[2] != USER | TMO:
                    os._exit(3)
                ring.close()
                if fk.calls != calls + ['close'] or not fk.mm.closed:
                    os._exit(4)
                ring.close()
                code = 0
            finally:
                os._exit(code)
        self.assertEqual(os.waitpid(pid, 0)[1], 0)
        # the parent's capture is as it was
        self.assertEqual(fk.header(0)[2], USER | TMO)
        self.assertEqual(ring.next(10).seq, 2)
        ring.close()
        self.assertEqual((ring.kernel_stored, ring.frames_returned, ring.accounting), (5, 5, 'exact'))


if __name__ == '__main__':
    unittest.main()
