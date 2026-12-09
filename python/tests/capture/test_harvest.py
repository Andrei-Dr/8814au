# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""harvest(): one closed ring block turned into a table of its frames, trusting nothing the block says."""
import array
import random
import struct
import tracemalloc
import unittest

import fakekernel
from fakekernel import BLOCK_HDR, FRAME_HDR
from rtl8814au._capture import _py
from rtl8814au._capture.frame import PyFrame
from rtl8814au.errors import CaptureError

BLOCK = 4096
WORDS = _py.WORDS


def rtap(it_len, version=0):
    return bytes([version, 0]) + struct.pack('<H', it_len) + bytes(max(it_len - 4, 0))


def table_for(n):
    return array.array('I', bytes(4 * WORDS * n))


def rows(table, n):
    return [tuple(table[i * WORDS:(i + 1) * WORDS]) for i in range(n)]


FRAMES = [(rtap(18) + bytes(24), 46, 1765238400, 123456789),
          (rtap(36), 1586, 1765238400, 123456999),             # cut to its header in the kernel
          (rtap(64) + bytes(300), 364, 1765238401, 5)]


class Walk(unittest.TestCase):
    def block(self, frames=FRAMES, base=0, blocks=1, **kw):
        buf = bytearray(b'\xee' * BLOCK * blocks)
        fakekernel.write_block(buf, base, frames, **kw)
        return buf

    def test_each_frame_becomes_one_row(self):
        for tp_mac in (74, 82, 88, 96):
            buf = self.block(tp_mac=tp_mac)
            table = table_for(3)
            self.assertEqual(_py.harvest(buf, 0, BLOCK, table), 3)
            off, want = 48, []
            for data, wire, sec, nsec in FRAMES:
                want.append((off + tp_mac, len(data), wire, sec, nsec, 1, struct.unpack_from('<H', data, 2)[0], 0))
                off += fakekernel.align16(tp_mac + len(data))
            self.assertEqual(rows(table, 3), want)
            for (at, cap, *_), (data, *_) in zip(want, FRAMES):
                self.assertEqual(bytes(buf[at:at + cap]), data)

    def test_offsets_count_from_the_start_of_the_ring(self):
        buf = self.block(base=2 * BLOCK, blocks=4)
        table = table_for(3)
        self.assertEqual(_py.harvest(buf, 2 * BLOCK, BLOCK, table), 3)
        self.assertEqual(table[0], 2 * BLOCK + 48 + 96)
        self.assertEqual(bytes(buf[table[0]:table[0] + table[1]]), FRAMES[0][0])
        # a read-only view of the ring, as a lease is, walks the same
        again = table_for(3)
        self.assertEqual(_py.harvest(memoryview(bytes(buf)), 2 * BLOCK, BLOCK, again), 3)
        self.assertEqual(again, table)

    def test_an_empty_block_has_no_rows(self):
        buf = self.block(frames=[])
        self.assertEqual(_py.harvest(buf, 0, BLOCK, table_for(0)), 0)

    def test_a_larger_table_is_filled_from_its_start_and_a_smaller_one_is_refused(self):
        buf = self.block()
        table = table_for(5)
        self.assertEqual(_py.harvest(buf, 0, BLOCK, table), 3)
        self.assertEqual(rows(table, 5)[3:], [(0,) * WORDS] * 2)
        with self.assertRaises(ValueError):
            _py.harvest(buf, 0, BLOCK, table_for(2))

    def test_the_shape_word_is_it_len_or_0(self):
        # the shape check: 8 stored bytes or more, version 0, 8 <= it_len <= the stored bytes
        cases = [(rtap(18) + bytes(10), 18), (rtap(18), 18), (rtap(8), 8), (rtap(18, version=1) + bytes(10), 0),
                 (struct.pack('<BBH', 0, 0, 7) + bytes(20), 0), (rtap(18)[:17], 0), (bytes(7), 0), (b'', 0),
                 (struct.pack('<BBH', 0, 0, 0xffff) + bytes(60), 0)]
        buf = self.block(frames=[(data, max(len(data), 1), 0, 0) for data, _ in cases])
        table = table_for(len(cases))
        self.assertEqual(_py.harvest(buf, 0, BLOCK, table), len(cases))
        self.assertEqual([row[6] for row in rows(table, len(cases))], [shape for _, shape in cases])


class Corrupt(unittest.TestCase):
    """Every way a block can lie. The walk must refuse with RingCorrupt and its reason, and never read
    outside the block or run on."""

    def setUp(self):
        self.buf = bytearray(BLOCK)
        self.blk_len = fakekernel.write_block(self.buf, 0, FRAMES)
        self.second = 48 + fakekernel.align16(96 + len(FRAMES[0][0]))

    def refuse(self, reason):
        with self.assertRaises(_py.RingCorrupt) as caught:
            _py.harvest(self.buf, 0, BLOCK, table_for(64))
        self.assertEqual(caught.exception.reason, reason)
        self.assertIsInstance(caught.exception, CaptureError)
        self.assertEqual(caught.exception.code, 'kernel')

    def block_field(self, index, value):
        fields = list(BLOCK_HDR.unpack_from(self.buf, 0))
        fields[index] = value
        BLOCK_HDR.pack_into(self.buf, 0, *fields)

    def frame_field(self, at, index, value):
        fields = list(FRAME_HDR.unpack_from(self.buf, at))
        fields[index] = value
        FRAME_HDR.pack_into(self.buf, at, *fields)

    def test_a_block_longer_than_a_block(self):
        self.block_field(5, BLOCK + 16)
        self.refuse('block_len')

    def test_a_first_frame_inside_the_block_header(self):
        self.block_field(4, 40)
        self.refuse('first_offset')

    def test_a_first_frame_past_the_used_bytes(self):
        self.block_field(4, self.blk_len)
        self.refuse('chain')

    def test_more_frames_than_the_block_holds(self):
        self.block_field(3, 4)
        self.refuse('chain')

    def test_a_count_no_block_could_hold(self):
        self.block_field(3, 0xffffffff)
        self.refuse('chain')                            # refused before any table is sized by it

    def test_frames_checks_the_whole_block_before_sizing_anything_by_its_count(self):
        # a block of 48 MiB in a ring of one page, its header claiming as many frames as such a block could hold
        # or more than any could: frames() refuses with harvest()'s own reason and sentence, and makes nothing
        # the size of that count first
        block_bytes = 48 << 20
        for count in (1 << 20, 0xffffffff):
            self.block_field(3, count)
            with self.assertRaises(_py.RingCorrupt) as want:
                _py.harvest(self.buf, 0, block_bytes, table_for(0))
            tracemalloc.start()
            try:
                with self.assertRaises(_py.RingCorrupt) as caught:
                    _py.frames(self.buf, 0, block_bytes, 0, 1, PyFrame)
                peak = tracemalloc.get_traced_memory()[1]
            finally:
                tracemalloc.stop()
            self.assertEqual((caught.exception.reason, str(caught.exception)), ('block_len', str(want.exception)))
            self.assertLess(peak, 1 << 20, count)

    def test_a_window_below_zero_is_refused_by_name_before_the_ring_is_read(self):
        for buf in (self.buf, self.buf[:40]):
            for start, limit, said in ((0, -1, 'limit must be 0 or more, not -1'),
                                       (-1, 1, 'start must be 0 or more, not -1'),
                                       (-(1 << 62), -(1 << 62), 'start must be 0 or more, not %d' % -(1 << 62))):
                with self.assertRaises(ValueError) as caught:
                    _py.frames(buf, 0, BLOCK, start, limit, PyFrame)
                self.assertEqual(str(caught.exception), said)

    def test_a_chain_that_ends_early(self):
        self.frame_field(48, 0, 0)
        self.refuse('chain')

    def test_a_next_offset_inside_its_own_frame(self):
        self.frame_field(48, 0, 96)
        self.refuse('chain')

    def test_a_next_offset_past_the_used_bytes(self):
        self.frame_field(48, 0, self.blk_len)
        self.refuse('frame_header')

    def test_frame_bytes_past_the_used_bytes(self):
        self.frame_field(self.second, 3, BLOCK)                 # tp_snaplen
        self.frame_field(self.second, 4, BLOCK)                 # tp_len, so that only the bound can object
        self.refuse('frame_data')

    def test_a_data_offset_inside_the_frame_header(self):
        self.frame_field(48, 6, 16)                             # tp_mac
        self.refuse('frame_data')

    def test_more_stored_than_was_on_the_wire(self):
        self.frame_field(48, 4, 10)                             # tp_len below tp_snaplen
        self.refuse('frame_lengths')

    def test_a_block_cut_by_the_buffer(self):
        with self.assertRaises(_py.RingCorrupt) as caught:
            _py.harvest(self.buf[:BLOCK - 1], 0, BLOCK, table_for(8))
        self.assertEqual(caught.exception.reason, 'block_len')

    def test_random_damage_is_refused_or_read_inside_the_block(self):
        rng = random.Random(8814)
        pristine = bytes(self.buf[:self.blk_len])
        refused = read = 0
        for _ in range(20000):
            block = bytearray(pristine)
            for _ in range(rng.choice((1, 1, 2, 3))):
                at = rng.randrange(8, len(block) - 1) if rng.random() < 0.3 else rng.choice(
                    (12, 16, 20, 48, 60, 64, 72, 74, self.second, self.second + 12, self.second + 16, self.second + 24))
                struct.pack_into('<H', block, at, rng.choice((0, 1, 16, 48, 96, 144, 4095, 4096, 0xffff, rng.randrange(65536))))
            # the block sits between two guard blocks; whatever the walk reports must lie inside the middle one
            ring = b'\xaa' * BLOCK + bytes(block) + bytes(BLOCK - len(block)) + b'\xaa' * BLOCK
            table = table_for(64)
            try:
                n = _py.harvest(ring, BLOCK, BLOCK, table)
            except _py.RingCorrupt:
                refused += 1
                continue
            except ValueError:
                refused += 1                                    # a frame count the table cannot hold
                continue
            read += 1
            used = BLOCK_HDR.unpack_from(ring, BLOCK)[5]
            for at, cap, wire, _, _, _, shape, _ in rows(table, n):
                self.assertTrue(BLOCK + 48 <= at and at + cap <= BLOCK + used <= 2 * BLOCK, (at, cap, used))
                self.assertLessEqual(cap, wire)
                self.assertLessEqual(shape, cap)
        self.assertGreater(refused, 1000, (refused, read))
        self.assertGreater(read, 1000, (refused, read))


if __name__ == '__main__':
    unittest.main()
