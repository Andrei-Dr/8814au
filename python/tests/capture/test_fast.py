# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The C helper, held to the tests of its pure-Python twin.

Every test of harvest(), frames() and write_records() runs here once more with the helper's function in the
twin's place: what the twin must do, the helper must do, down to the class and the reason of a refusal. Then
the few things that are the helper's own: its frame class, what it does with arguments the twin never sees,
and how it writes when the file takes only a part or a signal arrives.
"""
import array
import errno
import functools
import gc
import mmap
import os
import signal
import struct
import sys
import threading
import time
import unittest

import fakekernel
import interrupts
import test_frame
import test_harvest
import test_write_records
import withhelper
from rtl8814au import radiotap
from rtl8814au._capture import _py
from rtl8814au._capture.frame import Frame, PyFrame, helper_frame

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), os.pardir))     # rtap_oracle is one up
import rtap_oracle  # noqa: E402

BLOCK = 4096


class Twin(object):
    """Puts the helper's harvest() and frames() in the place of the twin's for one test. A test that asks
    the twin for PyFrame objects gets the helper's frame class."""

    def setUp(self):
        fast = self.fast = withhelper.helper(self)
        made = self.made = helper_frame(fast.FrameBase, fast.apply)

        def frames(ring, base, block_bytes, start, limit, cls):
            return fast.frames(ring, base, block_bytes, start, limit, made if cls is PyFrame else cls)

        self.addCleanup(setattr, _py, 'harvest', _py.harvest)
        self.addCleanup(setattr, _py, 'frames', _py.frames)
        self.addCleanup(setattr, _py, 'write_records', _py.write_records)
        _py.harvest = fast.harvest
        _py.frames = frames
        _py.write_records = fast.write_records
        super().setUp()


class Walk(Twin, test_harvest.Walk):
    pass


class Corrupt(Twin, test_harvest.Corrupt):
    pass


class FromABlock(Twin, test_frame.FromABlock):
    pass


class OnARing(Twin, test_frame.OnARing):
    pass


class Radiotap(Twin, test_frame.Radiotap):
    pass


class Parts(Twin, test_frame.Parts):
    pass


class Json(Twin, test_frame.Json):
    pass


class Dropped(Twin, test_frame.Dropped):
    pass


class Writer(Twin, test_write_records.Writer):
    """The twin's tests of the record writer, and in the place of the three that reach into the twin's own
    write call, the same three things shown on the helper from outside."""

    def collect(self, kind, frames, size, **signals):
        """Write one block into a pipe that a slow reader empties; returns (result, what the reader got)."""
        buf = self.block(frames, size=size, tp_mac=48)
        r, w = os.pipe()
        got = []

        def reader():
            signal.pthread_sigmask(signal.SIG_BLOCK, [signal.SIGALRM])     # signals go to the writer
            while True:
                chunk = os.read(r, 4096)
                if not chunk:
                    return
                got.append(chunk)
                time.sleep(0.0002)
        thread = threading.Thread(target=reader)
        thread.start()
        try:
            result = self.fast.write_records(w, buf, 0, size, kind, test_write_records.ALL, test_write_records.ALL)
        finally:
            os.close(w)
            thread.join()
            os.close(r)
        return result, b''.join(got)

    def test_a_block_of_many_frames_takes_several_write_calls(self):
        frames = [(test_write_records.rtap(18) + struct.pack('<I', i), 22 + i % 7, 1765238400 + i // 1000, i)
                  for i in range(3000)]                 # more pieces than one write call takes
        for kind in (_py.PCAP, _py.PCAPNG):
            want = test_write_records.expected(kind, frames)
            result, got = self.collect(kind, frames, 65536 * 8)
            self.assertEqual(result[:2], (3000, len(want)))
            self.assertEqual(got, want)

    def test_a_block_that_lies_late_is_refused_before_a_byte_is_written(self):
        # more frames than one write call takes, and the lie behind the first such share: the whole block is
        # checked before anything is written, not share by share
        frames = [(test_write_records.rtap(18), 18, 1, i) for i in range(1200)]
        size = 65536 * 2
        buf = self.block(frames, size=size, tp_mac=48)
        struct.pack_into('=I', buf, 48 + 1000 * 80 + 12, size)      # frame 1000 says it stored a block's worth
        for kind in (_py.PCAP, _py.PCAPNG):
            with self.assertRaises(_py.RingCorrupt) as caught:
                self.fast.write_records(self.fd, buf, 0, size, kind, test_write_records.ALL, test_write_records.ALL)
            self.assertEqual(caught.exception.reason, 'frame_data')
            self.assertEqual(self.written(), b'')

    def test_a_write_that_takes_only_part_is_finished(self):
        # a pipe takes what it has room for, and a signal ends a write call that waits with a part written:
        # 400 kB into a pipe, with a signal every millisecond
        frames = [(test_write_records.rtap(18) + bytes([i % 251]) * 110, 128, 1765238400, i) for i in range(3000)]
        seen = []
        signal.signal(signal.SIGALRM, lambda *a: seen.append(1))
        self.addCleanup(signal.signal, signal.SIGALRM, signal.SIG_DFL)
        self.addCleanup(signal.setitimer, signal.ITIMER_REAL, 0)
        for kind in (_py.PCAP, _py.PCAPNG):
            want = test_write_records.expected(kind, frames)
            signal.setitimer(signal.ITIMER_REAL, 0.001, 0.001)
            result, got = self.collect(kind, frames, 65536 * 10)
            signal.setitimer(signal.ITIMER_REAL, 0)
            self.assertEqual(result[:2], (3000, len(want)))
            self.assertEqual(got, want)
        self.assertTrue(seen)                           # the handler ran

    def test_a_signal_while_the_writer_waits_does_not_end_the_write(self):
        # nobody reads the pipe at first: the writer fills it and waits. Signals arrive every 20 ms; the first
        # ends a write call that had written a part, the next ones a call that had written nothing. The
        # handler returns, so the writer must go on, and finish once the reader starts.
        frames = [(test_write_records.rtap(18) + bytes([i % 251]) * 110, 128, 1765238400, i) for i in range(3000)]
        size = 65536 * 10
        buf = self.block(frames, size=size, tp_mac=48)
        want = test_write_records.expected(_py.PCAP, frames)
        r, w = os.pipe()
        got, seen = [], []

        def reader():
            signal.pthread_sigmask(signal.SIG_BLOCK, [signal.SIGALRM])
            time.sleep(0.2)
            while True:
                chunk = os.read(r, 65536)
                if not chunk:
                    return
                got.append(chunk)
        signal.signal(signal.SIGALRM, lambda *a: seen.append(1))
        self.addCleanup(signal.signal, signal.SIGALRM, signal.SIG_DFL)
        self.addCleanup(signal.setitimer, signal.ITIMER_REAL, 0)
        thread = threading.Thread(target=reader)
        thread.start()
        signal.setitimer(signal.ITIMER_REAL, 0.02, 0.02)
        try:
            result = self.fast.write_records(w, buf, 0, size, _py.PCAP, test_write_records.ALL, test_write_records.ALL)
        finally:
            signal.setitimer(signal.ITIMER_REAL, 0)
            os.close(w)
            thread.join()
            os.close(r)
        self.assertEqual(result[:2], (3000, len(want)))
        self.assertEqual(b''.join(got), want)
        self.assertGreaterEqual(len(seen), 3)           # the handler ran while the writer waited

    def test_an_interrupt_in_the_middle_goes_up_and_leaves_no_view_of_the_ring(self):
        size = 65536 * 10
        mm = mmap.mmap(-1, size)
        mm[:] = bytes(self.block([(test_write_records.rtap(18) + bytes(110), 128, 1, i) for i in range(3000)],
                                 size=size, tp_mac=48))
        r, w = os.pipe()                                # nobody reads it: the writer fills it and waits
        self.addCleanup(os.close, r)
        self.addCleanup(os.close, w)

        def interrupt(*args):
            raise KeyboardInterrupt()
        signal.signal(signal.SIGALRM, interrupt)
        self.addCleanup(signal.signal, signal.SIGALRM, signal.SIG_DFL)
        self.addCleanup(signal.setitimer, signal.ITIMER_REAL, 0)
        signal.setitimer(signal.ITIMER_REAL, 0.05)
        kept = None
        try:
            self.fast.write_records(w, mm, 0, size, _py.PCAP, test_write_records.ALL, test_write_records.ALL)
        except KeyboardInterrupt as error:
            kept = error
        self.assertIsNotNone(kept)
        mm.close()                                      # the helper holds nothing of the mapping

    def test_an_interrupt_wherever_one_can_arrive_leaves_no_view_of_the_ring(self):
        # The helper's writer is one call into C code. An interrupt can arrive where that call returns (its
        # counts are then dropped) and nowhere inside it: at each such place nothing holds the ring afterwards.
        files = (__file__,)

        def write(mm, kind):
            self.fast.write_records(self.fd, mm, 0, test_write_records.BLOCK, kind, test_write_records.ALL,
                                    test_write_records.ALL)
        for kind in (_py.PCAP, _py.PCAPNG):
            mm = self.ring()
            total = interrupts.places(files, 'arrival', functools.partial(write, mm, kind))
            mm.close()
            self.assertGreaterEqual(total, 2)           # the entry of write() above, and the helper's return
            fired = []
            for n in range(total):
                mm = self.ring()
                kept = None
                with interrupts.Trap(files, n, 'arrival') as trap:
                    try:
                        write(mm, kind)
                    except KeyboardInterrupt as error:
                        kept = error
                self.assertIsNotNone(kept, (kind, n))
                fired.append(trap.fired)
                mm.close()                              # BufferError if anything still held the mapping
                del kept
            self.assertTrue(any('after write_records()' in place for place in fired), fired)

    def test_a_pipe_that_is_full_and_does_not_wait_is_an_error_as_in_the_twin(self):
        frames = [(test_write_records.rtap(18) + bytes(110), 128, 1, i) for i in range(3000)]
        buf = self.block(frames, size=65536 * 10, tp_mac=48)
        said = []
        for write in (self.pure_write, self.fast.write_records):
            r, w = os.pipe()
            os.set_blocking(w, False)
            os.set_blocking(r, False)
            with self.assertRaises(BlockingIOError) as caught:
                write(w, buf, 0, 65536 * 10, _py.PCAPNG, test_write_records.ALL, test_write_records.ALL)
            os.close(w)
            said.append((caught.exception.errno == errno.EAGAIN, len(os.read(r, 1 << 20)) > 0))
            os.close(r)
        self.assertEqual(said, [(True, True), (True, True)])

    def test_kind_is_compared_as_the_twin_compares_it(self):
        for kind, good in ((0, True), (1, True), (True, True), (False, True), (1.0, True), (2, False), (-1, False),
                           ('1', False), (None, False), (0.5, False)):
            answers = []
            for write in (self.pure_write, self.fast.write_records):
                os.ftruncate(self.fd, 0)
                os.lseek(self.fd, 0, os.SEEK_SET)
                try:
                    answers.append((write(self.fd, self.block(), 0, test_write_records.BLOCK, kind,
                                          test_write_records.ALL, test_write_records.ALL), self.written()))
                except ValueError as error:
                    answers.append(str(error))
            self.assertEqual(answers[0], answers[1], kind)
            self.assertEqual(isinstance(answers[0], tuple), good, kind)

    def setUp(self):
        self.pure_write = _py.write_records
        super().setUp()


class Apply(unittest.TestCase):
    """apply(): the raw radiotap record read where a layout says. It must give what the layout's own unpack
    gives, for every header, and has no say in what a header means."""

    def setUp(self):
        self.fast = withhelper.helper(self)

    def test_every_header_the_drivers_builder_emits(self):
        vectors = rtap_oracle.vectors()
        self.assertEqual(len(vectors), rtap_oracle.LINES)
        layouts = set()
        for header, inputs in vectors:
            layout = radiotap._Layout(header, 0)
            layouts.add(layout.packed)
            want = layout.record(header, 0)
            got = self.fast.apply(layout.packed, header, 0, len(header))
            self.assertEqual((type(got), got), (tuple, want), header.hex())
            self.assertEqual([type(v) for v in got], [type(v) for v in want])
        self.assertEqual(len(layouts), rtap_oracle.LAYOUTS)
        # and through a frame the helper serves: the catalog's rtap, read through apply, is what the
        # builder's inputs say
        cls = helper_frame(self.fast.FrameBase, self.fast.apply)
        seen = []
        for header, inputs in vectors[::97]:
            buf = bytearray(4096)
            fakekernel.write_block(buf, 0, [(header + bytes(10), len(header) + 10, 1, 2)])
            frame = self.fast.frames(buf, 0, 4096, 0, 1, cls)[0]
            self.assertEqual(frame.rtap.to_dict(), rtap_oracle.expected(header, inputs))
            self.assertEqual(dict(frame.rtap), frame.rtap.to_dict())
            seen.append(frame.rtap._apply)
        self.assertEqual(set(seen), {self.fast.apply})

    def test_a_header_anywhere_in_a_buffer_of_any_kind(self):
        header = test_frame.OFDM
        layout = radiotap._Layout(header, 0)
        want = layout.record(header, 0)
        for buf, off in ((header, 0), (b'\xee' * 7 + header + b'\x77' * 9, 7), (bytearray(b'\xee' + header), 1),
                         (memoryview(b'\xee' * 100 + header), 100)):
            self.assertEqual(self.fast.apply(layout.packed, buf, off, len(header)), want)
        self.assertEqual(want[4], -55)                  # a signed value, and the slots without one
        self.assertEqual(want[7:], (None,) * 8)

    def test_values_are_never_read_outside_the_bytes_given(self):
        header = test_frame.OFDM
        packed = radiotap._Layout(header, 0).packed
        for buf, off, avail in ((header, 0, 15), (header, 0, 0), (header[:15], 0, 15), (header, 0, 19), (header, 1, 18),
                                (header, -1, 18), (header, 0, -1), (header, 19, 0), (b'', 0, 18), (header, 1 << 62, 1),
                                (header, 0, 17), (b'\xee' + header, 1, 17), (b'\xee' + header, 2, 17)):
            with self.assertRaises(ValueError):
                self.fast.apply(packed, buf, off, avail)
        self.assertEqual(len(self.fast.apply(packed, header, 0, 18)), 15)       # its last value ends with it

    def test_a_table_that_is_not_one_is_refused(self):
        header = test_frame.OFDM
        packed = radiotap._Layout(header, 0).packed
        for table in (b'', packed[:3], packed[:-1], packed + b'\x00', b'\x0f\x00\x01\x00', b'\x0f\x00\x00\x01',
                      packed[:4] + bytes([15, 0, 0, 0]), packed[:4] + bytes([0, 4, 0, 0]), b'\x00\x00\x00\x00' + bytes(4)):
            with self.assertRaises(ValueError):
                self.fast.apply(table, header, 0, len(header))
        self.assertEqual(self.fast.apply(b'\x00\x00\x00\x00', header, 0, len(header)), ())
        self.assertEqual(self.fast.apply(b'\x02\x00\x00\x00', header, 0, len(header)), (None, None))
        for bad in (None, 'text', 7):
            with self.assertRaises(TypeError):
                self.fast.apply(bad, header, 0, len(header))
        for bad in (None, 'text', 7, array.array('I', [0])):
            with self.assertRaises(TypeError):
                self.fast.apply(packed, bad, 0, 4)
        with self.assertRaises(ValueError):
            self.fast.apply(array.array('I', [15]), header, 0, len(header))     # words, not bytes

    def test_random_tables_and_headers_end_in_a_record_or_a_refusal(self):
        import random
        rng = random.Random(8814)
        header = bytes(rng.randrange(256) for _ in range(64))
        records = refused = 0
        for _ in range(20000):
            slots = rng.choice((0, 1, 4, 15, 23, 300))
            table = struct.pack('<HH', slots, rng.choice((0, 0, 0, 0, 0, 1)))
            for _ in range(rng.randrange(6)):
                table += struct.pack('<BBH', rng.choice((0, 1, 3, 14, 22, 23, 255)), rng.choice((0, 1, 2, 3, 3, 2, 4, 255)),
                                     rng.choice((0, 1, 7, 57, 58, 59, 60, 61, 63, 64, 65535)))
            table = table[:len(table) - rng.choice((0, 0, 0, 0, 1))]
            try:
                got = self.fast.apply(table, header, rng.randrange(3), rng.choice((0, 8, 60, 61)))
            except ValueError:
                refused += 1
                continue
            records += 1
            self.assertEqual(len(got), table[0] | table[1] << 8)
            self.assertTrue(all(v is None or -128 <= v < 1 << 32 for v in got))
        self.assertGreater(records, 500, (records, refused))
        self.assertGreater(refused, 500, (records, refused))


class ItsOwn(unittest.TestCase):
    def setUp(self):
        self.fast = withhelper.helper(self)
        self.cls = helper_frame(self.fast.FrameBase)
        self.buf = bytearray(BLOCK)
        fakekernel.write_block(self.buf, 0, test_frame.FRAMES)

    def frames(self, start=0, limit=1000, cls=None, ring=None):
        return self.fast.frames(self.buf if ring is None else ring, 0, BLOCK, start, limit, cls or self.cls)

    def test_the_layouts_it_was_built_for(self):
        from rtl8814au._capture import _impl
        self.assertEqual((self.fast.ABI, self.fast.WORDS), (_impl.ABI, _py.WORDS))
        self.assertIsInstance(self.fast.VERSION, str)

    def test_its_frame_is_a_frame_with_the_helpers_storage(self):
        frame = self.frames()[0]
        self.assertIs(type(frame), self.cls)
        self.assertIsInstance(frame, Frame)
        self.assertIsInstance(frame, self.fast.FrameBase)
        self.assertIs(helper_frame(self.fast.FrameBase), self.cls)      # one class per helper, made once
        self.assertEqual(repr(frame), '<Frame ts_ns=1765238400123456789 len=28 cap_len=28>')
        self.assertEqual(frame.ts_source, 'kernel-rx')

    def test_what_a_frame_says_cannot_be_set(self):
        frame = self.frames()[0]
        for name in ('ts_ns', 'len', 'cap_len', 'data'):
            with self.assertRaises(AttributeError):
                setattr(frame, name, 0)
            with self.assertRaises(AttributeError):
                delattr(frame, name)
        with self.assertRaises(AttributeError):
            frame.other = 1

    def test_a_cycle_through_what_a_frame_keeps_is_collected(self):
        # the package never makes one (Frame keeps a refused header without its traceback); a caller might
        for cls in (self.cls, self.fast.FrameBase):
            frames = self.frames(cls=cls)
            data = frames[0].data
            before = sys.getrefcount(data)
            frames[0]._rtap = [frames]
            del frames
            gc.collect()
            self.assertEqual(sys.getrefcount(data), before - 1, cls)

    def test_only_its_own_frame_classes_can_be_made(self):
        for cls in (PyFrame, Frame, object, tuple, 5, None):
            with self.assertRaises(TypeError):
                self.fast.frames(self.buf, 0, BLOCK, 0, 10, cls)

        class Mine(self.cls):
            __slots__ = ('note',)
        frame = self.frames(cls=Mine)[2]
        frame.note = 'kept'
        self.assertEqual((type(frame), frame.cap_len, frame.note), (Mine, 58, 'kept'))

    def test_the_window_is_the_twins_for_any_start_and_limit(self):
        # (a start or limit below zero is refused by both: test_harvest.Corrupt, run here by Corrupt)
        want = [f[0] for f in test_frame.FRAMES]
        for start in (0, 1, 2, 3, 4, 1 << 62):
            for limit in (0, 1, 2, 3, 4, (1 << 63) - 5, 1 << 62):
                pure = [f.data for f in _py.frames(self.buf, 0, BLOCK, start, limit, PyFrame)]
                self.assertEqual([f.data for f in self.frames(start, limit)], pure, (start, limit))
                self.assertLessEqual(len(pure), len(want))

    def test_the_ring_is_bytes_and_nothing_else(self):
        for ring in (array.array('I', bytes(self.buf)), 'text', None, 7):
            with self.assertRaises(TypeError):
                self.fast.frames(ring, 0, BLOCK, 0, 10, self.cls)
            with self.assertRaises(TypeError):
                self.fast.harvest(ring, 0, BLOCK, array.array('I', bytes(32 * 8)))

    def test_a_table_that_cannot_be_written_is_refused(self):
        with self.assertRaises((TypeError, BufferError)):
            self.fast.harvest(self.buf, 0, BLOCK, bytes(32 * 8))
        with self.assertRaises(ValueError):
            self.fast.harvest(self.buf, 0, BLOCK, array.array('H', bytes(32 * 8)))

    def test_a_refusal_is_the_twins_word_for_word(self):
        cases = []
        for field, value in ((0, 0), (0, 96), (0, 464), (3, BLOCK), (4, 10), (6, 16)):
            buf = bytearray(self.buf)
            fields = list(fakekernel.FRAME_HDR.unpack_from(buf, 48))
            fields[field] = value
            fakekernel.FRAME_HDR.pack_into(buf, 48, *fields)
            cases.append((buf, 0, BLOCK))
        for field, value in ((3, 4), (3, 0xffffffff), (4, 40), (4, 4000), (5, BLOCK + 16)):
            buf = bytearray(self.buf)
            fields = list(fakekernel.BLOCK_HDR.unpack_from(buf, 0))
            fields[field] = value
            fakekernel.BLOCK_HDR.pack_into(buf, 0, *fields)
            cases.append((buf, 0, BLOCK))
        empty = bytearray(BLOCK)
        fakekernel.write_block(empty, 0, [])
        cases += [(empty, 0, size) for size in (47, 1, 0, -1, -47, -48, -49)]       # no frames, and no room for none
        cases += [(self.buf, -1, BLOCK), (self.buf, 0, BLOCK + 1), (self.buf, 0, 47), (self.buf, 0, -BLOCK),
                  (self.buf, BLOCK - 40, BLOCK), (self.buf, 1 << 62, 1 << 62), (self.buf[:40], 0, BLOCK)]
        seen = set()
        for buf, base, block_bytes in cases:
            said = []
            for harvest, frames, cls in ((_py.harvest, _py.frames, PyFrame),
                                         (self.fast.harvest, self.fast.frames, self.cls)):
                for call in (lambda: harvest(buf, base, block_bytes, array.array('I', bytes(32 * 64))),
                             lambda: frames(buf, base, block_bytes, 0, 10, cls)):
                    with self.assertRaises(_py.RingCorrupt) as caught:
                        call()
                    said.append((caught.exception.reason, str(caught.exception), caught.exception.code))
            self.assertEqual(said[:2], said[2:], (base, block_bytes))
            seen.add(said[0][0])
        self.assertEqual(seen, {'block_len', 'first_offset', 'chain', 'frame_header', 'frame_data', 'frame_lengths'})

    def test_the_rows_written_before_a_refusal_are_the_twins(self):
        buf = bytearray(self.buf)
        second = 48 + fakekernel.align16(96 + len(test_frame.FRAMES[0][0]))
        struct.pack_into('=I', buf, second, 8)                      # the second frame's next offset: into itself
        tables = []
        for harvest in (_py.harvest, self.fast.harvest):
            table = array.array('I', b'\xee' * (32 * 8))
            with self.assertRaises(_py.RingCorrupt):
                harvest(buf, 0, BLOCK, table)
            tables.append(table)
        self.assertEqual(tables[0], tables[1])
        self.assertEqual(tables[0][8 + 1], 18)                      # the second frame's row was written

    def test_frames_made_read_and_dropped_make_no_cycle_and_do_not_grow(self):
        vendor = bytes.fromhex('00000c00' '00000040' '00000000')            # a header the rule refuses
        buf = bytearray(BLOCK)
        fakekernel.write_block(buf, 0, test_frame.FRAMES + [(vendor, 30, 1, 2), (b'\x01', 30, 1, 3)])
        ring = bytes(buf)

        def round():
            for frame in self.frames(ring=ring):
                frame.rtap, frame.rtap_error, frame.fcs_len, frame.to_json(True)
        for _ in range(50):
            round()
        gc.collect()
        gc.disable()
        self.addCleanup(gc.enable)
        # a full collection empties the interpreter's free lists; refill them before the count, or the count
        # holds them (a fixed number of blocks that does not depend on the frames: +122 on 3.14, +18 on 3.11)
        for _ in range(50):
            round()
        before = sys.getallocatedblocks()
        for _ in range(3000):
            round()
        grown = sys.getallocatedblocks() - before
        self.assertEqual(gc.collect(), 0)
        self.assertLess(grown, 100, '%d blocks more after 15000 frames' % grown)

    def test_no_reference_is_lost_or_kept(self):
        ring = bytes(self.buf)
        before = sys.getrefcount(ring), sys.getrefcount(self.cls)
        for _ in range(200):
            frames = self.frames(ring=ring)
            frames[1].rtap
            del frames
            with self.assertRaises(_py.RingCorrupt):
                self.fast.frames(ring, 0, 100, 0, 10, self.cls)
        self.assertEqual((sys.getrefcount(ring), sys.getrefcount(self.cls)), before)


if __name__ == '__main__':
    unittest.main()
