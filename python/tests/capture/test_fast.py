# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The C helper, held to the tests of its pure-Python twin.

Every test of harvest() and frames() runs here once more with the helper's function in the twin's place:
what the twin must do, the helper must do, down to the class and the reason of a refusal. Then the few things
that are the helper's own: its frame class, and what it does with arguments the twin never sees.
"""
import array
import gc
import struct
import sys
import unittest

import fakekernel
import test_frame
import test_harvest
import withhelper
from rtl8814au._capture import _py
from rtl8814au._capture.frame import Frame, PyFrame, helper_frame

BLOCK = 4096


class Twin(object):
    """Puts the helper's harvest() and frames() in the place of the twin's for one test. A test that asks
    the twin for PyFrame objects gets the helper's frame class."""

    def setUp(self):
        fast = self.fast = withhelper.helper(self)
        made = self.made = helper_frame(fast.FrameBase)

        def frames(ring, base, block_bytes, start, limit, cls):
            return fast.frames(ring, base, block_bytes, start, limit, made if cls is PyFrame else cls)

        self.addCleanup(setattr, _py, 'harvest', _py.harvest)
        self.addCleanup(setattr, _py, 'frames', _py.frames)
        _py.harvest = fast.harvest
        _py.frames = frames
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
        want = [f[0] for f in test_frame.FRAMES]
        for start in (-5, -3, -2, -1, 0, 1, 2, 3, 4, 1 << 62, -(1 << 62)):
            for limit in (-(1 << 62), -4, -1, 0, 1, 2, 3, 4, 1 << 62):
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
