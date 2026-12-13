# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""write_records(): the frames of one ring block written to a file as pcap or pcapng records.

The reference is rtl8814au.pcap's own definition of one record: the bytes that reach the file must be those
records, one per frame, whatever the block holds and however the write call splits its work.
"""
import array
import errno
import mmap
import os
import struct
import tempfile
import tracemalloc
import unittest

import fakekernel
import interrupts
from rtl8814au import pcap
from rtl8814au._capture import _py
from rtl8814au.errors import CaptureError

BLOCK = 4096
ALL = 1 << 62


def rtap(it_len, version=0):
    return bytes([version, 0]) + struct.pack('<H', it_len) + bytes([0x55]) * max(it_len - 4, 0)


# (stored bytes, length on the interface, seconds, nanoseconds)
FRAMES = [(rtap(18) + bytes(range(24)), 42, 1765238400, 123456789),
          (rtap(36), 1586, 1765238400, 123456999),             # cut to its header
          (rtap(18) + b'\xd4\x00\x00', 21, 1765238401, 5),     # 21 bytes: needs 3 bytes of padding in pcapng
          (rtap(64) + bytes(300), 364, 4102444800, 999999999)]

RECORD = {_py.PCAP: pcap.pcap_record, _py.PCAPNG: pcap.pcapng_record}


def expected(kind, frames):
    return b''.join(RECORD[kind](sec * 10**9 + nsec, wire, data) for data, wire, sec, nsec in frames)


class Writer(unittest.TestCase):
    def setUp(self):
        fd, self.path = tempfile.mkstemp(prefix='rtl8814au-records-')
        self.addCleanup(os.unlink, self.path)
        self.fd = fd
        self.addCleanup(self.close_fd)

    def close_fd(self):
        if self.fd is not None:
            os.close(self.fd)
            self.fd = None

    def block(self, frames=FRAMES, size=BLOCK, base=0, blocks=1, **kw):
        buf = bytearray(b'\xee' * size * blocks)
        fakekernel.write_block(buf, base, frames, **kw)
        return buf

    def written(self):
        with open(self.path, 'rb') as f:
            return f.read()

    def test_every_frame_becomes_one_record(self):
        for kind in (_py.PCAP, _py.PCAPNG):
            os.ftruncate(self.fd, 0)
            os.lseek(self.fd, 0, os.SEEK_SET)
            want = expected(kind, FRAMES)
            self.assertEqual(_py.write_records(self.fd, self.block(), 0, BLOCK, kind, ALL, ALL),
                             (4, len(want), 1, 0, 4, 4))      # rtap(): presence 0x55555555, A-MPDU, no signal
            self.assertEqual(self.written(), want)

    def test_a_block_anywhere_in_the_ring_and_any_frame_offset(self):
        for tp_mac in (74, 82, 88, 96):
            os.ftruncate(self.fd, 0)
            os.lseek(self.fd, 0, os.SEEK_SET)
            buf = self.block(base=2 * BLOCK, blocks=4, tp_mac=tp_mac)
            _py.write_records(self.fd, memoryview(bytes(buf)), 2 * BLOCK, BLOCK, _py.PCAP, ALL, ALL)
            self.assertEqual(self.written(), expected(_py.PCAP, FRAMES))

    def test_a_limit_of_frames(self):
        for limit in (0, 1, 3, 4, 9):
            os.ftruncate(self.fd, 0)
            os.lseek(self.fd, 0, os.SEEK_SET)
            want = expected(_py.PCAPNG, FRAMES[:limit])
            got = _py.write_records(self.fd, self.block(), 0, BLOCK, _py.PCAPNG, limit, ALL)
            self.assertEqual(got[:2], (min(limit, 4), len(want)), limit)
            self.assertEqual(self.written(), want)

    def test_the_record_that_would_cross_the_room_is_not_written(self):
        for kind in (_py.PCAP, _py.PCAPNG):
            sizes = [len(expected(kind, [f])) for f in FRAMES]
            for room, frames in ((0, 0), (sizes[0] - 1, 0), (sizes[0], 1), (sizes[0] + sizes[1] - 1, 1),
                                 (sizes[0] + sizes[1], 2), (sum(sizes) - 1, 3), (sum(sizes), 4)):
                os.ftruncate(self.fd, 0)
                os.lseek(self.fd, 0, os.SEEK_SET)
                got = _py.write_records(self.fd, self.block(), 0, BLOCK, kind, ALL, room)
                self.assertEqual(got[:2], (frames, sum(sizes[:frames])), (kind, room))
                self.assertEqual(self.written(), expected(kind, FRAMES[:frames]))

    def test_cut_and_malformed_are_counted_for_the_frames_written(self):
        frames = [(rtap(18) + bytes(6), 24, 1, 0),              # whole
                  (rtap(18), 300, 1, 1),                        # cut behind its header
                  (rtap(18)[:10], 300, 1, 2),                   # cut inside its header, on purpose: cut, not malformed
                  (rtap(18, version=1) + bytes(6), 24, 1, 3),   # not radiotap: version
                  (struct.pack('<BBH', 0, 0, 7) + bytes(20), 24, 1, 4),         # it_len below a header
                  (struct.pack('<BBH', 0, 0, 40) + bytes(20), 24, 1, 5),        # it_len beyond the frame itself
                  (b'\x01\x00\x12', 300, 1, 6),                 # 3 bytes stored: too few to judge
                  (b'', 300, 1, 7)]
        got = _py.write_records(self.fd, self.block(frames), 0, BLOCK, _py.PCAP, ALL, ALL)
        self.assertEqual(got, (8, len(expected(_py.PCAP, frames)), 4, 3, 2, 2))   # no signal: the two whole headers
        self.assertEqual(self.written(), expected(_py.PCAP, frames))
        os.ftruncate(self.fd, 0)
        os.lseek(self.fd, 0, os.SEEK_SET)
        self.assertEqual(_py.write_records(self.fd, self.block(frames), 0, BLOCK, _py.PCAP, 3, ALL)[2:], (2, 0, 2, 2))

    def test_a_block_of_many_frames_takes_several_write_calls(self):
        frames = [(rtap(18) + struct.pack('<I', i), 22 + i % 7, 1765238400 + i // 1000, i) for i in range(3000)]
        size = 65536 * 8
        for kind in (_py.PCAP, _py.PCAPNG):
            os.ftruncate(self.fd, 0)
            os.lseek(self.fd, 0, os.SEEK_SET)
            calls = []
            real = os.writev

            def counting(fd, buffers):
                calls.append(len(buffers))
                return real(fd, buffers)
            _py.os.writev = counting
            try:
                got = _py.write_records(self.fd, self.block(frames, size=size, tp_mac=48), 0, size, kind, ALL, ALL)
            finally:
                _py.os.writev = real
            self.assertEqual(got[0], 3000)
            self.assertEqual(self.written(), expected(kind, frames))
            self.assertGreater(len(calls), 1)
            self.assertLessEqual(max(calls), os.sysconf('SC_IOV_MAX'))

    def test_a_write_that_takes_only_part_is_finished(self):
        for kind in (_py.PCAP, _py.PCAPNG):
            for step in (1, 7, 16, 61):
                os.ftruncate(self.fd, 0)
                os.lseek(self.fd, 0, os.SEEK_SET)
                real = os.writev

                def short(fd, buffers, step=step):
                    return os.write(fd, b''.join(bytes(b) for b in buffers)[:step])
                _py.os.writev = short
                try:
                    got = _py.write_records(self.fd, self.block(), 0, BLOCK, kind, ALL, ALL)
                finally:
                    _py.os.writev = real
                self.assertEqual(got[:2], (4, len(expected(kind, FRAMES))), (kind, step))
                self.assertEqual(self.written(), expected(kind, FRAMES))

    def test_an_empty_block_writes_nothing(self):
        self.assertEqual(_py.write_records(self.fd, self.block([]), 0, BLOCK, _py.PCAP, ALL, ALL), (0, 0, 0, 0, 0, 0))
        self.assertEqual(self.written(), b'')

    def test_a_block_that_lies_is_refused_before_a_byte_is_written(self):
        buf = self.block()
        struct.pack_into('=I', buf, 48, 16)                     # the first frame's next offset points into itself
        with self.assertRaises(CaptureError) as caught:
            _py.write_records(self.fd, buf, 0, BLOCK, _py.PCAP, ALL, ALL)
        self.assertEqual(caught.exception.reason, 'chain')
        self.assertEqual(self.written(), b'')

    def test_an_unknown_kind_is_refused(self):
        with self.assertRaises(ValueError):
            _py.write_records(self.fd, self.block(), 0, BLOCK, 2, ALL, ALL)

    def test_a_limit_below_zero_is_refused_by_name_before_the_ring_is_read(self):
        for buf in (self.block(), self.block()[:40]):
            with self.assertRaises(ValueError) as caught:
                _py.write_records(self.fd, buf, 0, BLOCK, _py.PCAP, -1, ALL)
            self.assertEqual(str(caught.exception), 'limit must be 0 or more, not -1')
        self.assertEqual(self.written(), b'')

    def test_the_whole_block_is_checked_before_anything_is_sized_by_its_count(self):
        # a block of 48 MiB in a ring of one page, its header claiming as many frames as such a block could hold
        # or more than any could: refused with harvest()'s own reason and sentence, before a table of that
        # count is made
        buf = self.block()
        for count in (1 << 20, 0xffffffff):
            struct.pack_into('=I', buf, 12, count)              # num_pkts
            with self.assertRaises(CaptureError) as want:
                _py.harvest(buf, 0, 48 << 20, array.array('I'))
            tracemalloc.start()
            try:
                with self.assertRaises(CaptureError) as caught:
                    _py.write_records(self.fd, buf, 0, 48 << 20, _py.PCAP, ALL, ALL)
                peak = tracemalloc.get_traced_memory()[1]
            finally:
                tracemalloc.stop()
            self.assertEqual((caught.exception.reason, str(caught.exception)), ('block_len', str(want.exception)))
            self.assertLess(peak, 1 << 20, count)
        self.assertEqual(self.written(), b'')

    def ring(self):
        mm = mmap.mmap(-1, BLOCK)
        buf = self.block()
        mm[:] = bytes(buf)
        return mm

    def test_a_failed_write_goes_up_and_leaves_no_view_of_the_ring(self):
        mm = self.ring()
        self.close_fd()
        closed = os.open(self.path, os.O_RDONLY)                # a descriptor that cannot be written
        self.addCleanup(os.close, closed)
        kept = None
        try:
            _py.write_records(closed, mm, 0, BLOCK, _py.PCAPNG, ALL, ALL)
        except OSError as error:
            kept = error                    # with its traceback: the frames it went through stay alive
        self.assertEqual(kept.errno, errno.EBADF)
        self.assertIsNotNone(kept.__traceback__)
        mm.close()                          # nothing in them may hold the mapping

    def test_an_interrupt_in_the_middle_goes_up_and_leaves_no_view_of_the_ring(self):
        mm = self.ring()
        real = os.writev

        def interrupted(fd, buffers):
            raise KeyboardInterrupt()
        _py.os.writev = interrupted
        kept = None
        try:
            _py.write_records(self.fd, mm, 0, BLOCK, _py.PCAP, ALL, ALL)
        except KeyboardInterrupt as error:
            kept = error
        finally:
            _py.os.writev = real
        self.assertIsNotNone(kept.__traceback__)
        mm.close()

    def test_an_interrupt_wherever_one_can_arrive_leaves_no_view_of_the_ring(self):
        # CPython 3.12 to 3.14 leave the closing jump of a loop whose body ends in an `if` outside the handlers of
        # the blocks around it: an interrupt there would pass the view releases and the clearing of the list by
        # and leave slices of the ring alive in its traceback
        files = (_py.__file__,)
        for kind in (_py.PCAP, _py.PCAPNG):
            total = interrupts.places(files, 'arrival', lambda: _py.write_records(self.fd, self.ring(), 0, BLOCK,
                                                                                   kind, ALL, ALL))
            self.assertGreater(total, 10)
            for n in range(total):
                mm = self.ring()
                kept = None
                with interrupts.Trap(files, n, 'arrival') as trap:
                    try:
                        _py.write_records(self.fd, mm, 0, BLOCK, kind, ALL, ALL)
                    except KeyboardInterrupt as error:
                        kept = error
                self.assertIsNotNone(kept, (kind, n))
                try:
                    mm.close()                  # BufferError while anything in the traceback holds the mapping
                except BufferError:
                    self.fail('place %d (%s): a view of the ring outlived the call' % (n, trap.fired))
                del kept


if __name__ == '__main__':
    unittest.main()
