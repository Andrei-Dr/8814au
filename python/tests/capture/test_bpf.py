# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The capture filter: classic BPF programs assembled in the SDK and run by the kernel on every frame.

Three judges. The instruction lists are compared with ones written out by hand; a strict interpreter
(bpf_ref.py) runs them and faults on any load outside the frame; and on Linux the kernel itself runs them on a
socket pair, where the bytes that arrive are its verdict and its stored length.
"""
import random
import socket
import struct
import unittest

import bpf_ref
from onlinux import linux_only
from rtl8814au import radiotap
from rtl8814au._capture import bpf
from rtl8814au.errors import CaptureError

HATYPE, PKTTYPE = bpf_ref.ANC_HATYPE, bpf_ref.ANC_PKTTYPE
ALL = 262144
RADIOTAP = 803                          # ARPHRD_IEEE80211_RADIOTAP
OUTGOING = 4                            # PACKET_OUTGOING
SO_ATTACH_FILTER = 26

GOLDEN_RADIOTAP = (
    (0x28, 0, 0, HATYPE),               # ldh  hatype
    (0x15, 0, 18, RADIOTAP),            # jeq  #803          : reject unless the link type is radiotap
    (0x30, 0, 0, PKTTYPE),              # ldb  pkttype
    (0x15, 16, 0, OUTGOING),            # jeq  #4            : reject our own transmissions
    (0x80, 0, 0, 0),                    # ld   len
    (0x35, 0, 15, 8),                   # jge  #8            : else keep all
    (0x30, 0, 0, 0),                    # ldb  [0]
    (0x15, 0, 13, 0),                   # jeq  #0            : radiotap version, else keep all
    (0x30, 0, 0, 3),                    # ldb  [3]
    (0x64, 0, 0, 8),                    # lsh  #8
    (0x07, 0, 0, 0),                    # tax
    (0x30, 0, 0, 2),                    # ldb  [2]
    (0x4c, 0, 0, 0),                    # or   x             : A = it_len, little-endian
    (0x35, 0, 7, 8),                    # jge  #8            : else keep all
    (0x02, 0, 0, 0),                    # st   M[0]
    (0x07, 0, 0, 0),                    # tax
    (0x80, 0, 0, 0),                    # ld   len
    (0x3d, 0, 3, 0),                    # jge  x             : the header fits, else keep all
    (0x60, 0, 0, 0),                    # ld   M[0]
    (0x16, 0, 0, 0),                    # ret  a             : store the radiotap header
    (0x06, 0, 0, 0),                    # ret  #0            : reject
    (0x06, 0, 0, ALL),                  # ret  #262144       : keep all
)
GOLDEN_FULL = GOLDEN_RADIOTAP[:1] + (
    (0x15, 0, 17, RADIOTAP),
    (0x30, 0, 0, PKTTYPE),
    (0x15, 15, 0, OUTGOING),
    (0x80, 0, 0, 0),
    (0x35, 0, 14, 8),
    (0x30, 0, 0, 0),
    (0x15, 0, 12, 0),
    (0x30, 0, 0, 3),
    (0x64, 0, 0, 8),
    (0x07, 0, 0, 0),
    (0x30, 0, 0, 2),
    (0x4c, 0, 0, 0),
    (0x35, 0, 6, 8),
    (0x02, 0, 0, 0),
    (0x07, 0, 0, 0),
    (0x80, 0, 0, 0),
    (0x3d, 0, 2, 0),
    (0x06, 0, 0, ALL),                  # ret  #262144       : store the whole frame
    (0x06, 0, 0, 0),
    (0x06, 0, 0, ALL),
)
GOLDEN_96_BYTES = (
    (0x28, 0, 0, HATYPE),               # ldh  hatype
    (0x15, 0, 3, RADIOTAP),             # jeq  #803          : reject unless the link type is radiotap
    (0x30, 0, 0, PKTTYPE),              # ldb  pkttype
    (0x15, 1, 0, OUTGOING),             # jeq  #4            : reject our own transmissions
    (0x06, 0, 0, 96),                   # ret  #96           : store 96 bytes of every frame, or all it has
    (0x06, 0, 0, 0),                    # ret  #0            : reject
)
STORES = ('radiotap', 'full', 1, 3, 8, 20, 96, 70000)


def rtap(it_len, version=0, fill=0x11):
    """A header that only has to look like radiotap to the filter: version, pad, it_len, then filler."""
    return bytes([version, 0]) + struct.pack('<H', it_len) + bytes([fill]) * max(it_len - 4, 0)


def frames():
    """(frame, name): what the filter must follow, and what it must fail open on."""
    mgmt = bytes([0x80, 0x00]) + bytes(22)
    out = [(rtap(18) + mgmt, 'beacon behind an 18-byte header'),
           (rtap(36) + mgmt + bytes(300), 'beacon with a body behind a 36-byte header'),
           (rtap(64) + mgmt, 'a 64-byte header'),
           (rtap(18) + bytes([0xd4, 0x00]) + bytes(8), 'a 10-byte ACK'),
           (rtap(8), 'a header with no field and no frame'),
           (rtap(18), 'a header and nothing behind it'),
           (rtap(18) + bytes(1500), 'a full data frame'),
           (b'\x00\x00\x09', '3 bytes'),
           (b'', 'nothing'),
           (bytes(7), '7 bytes'),
           (rtap(36, version=1) + mgmt, 'radiotap version 1'),
           (struct.pack('<BBH', 0, 0, 18) + bytes(8), 'it_len past the frame'),
           (struct.pack('<BBH', 0, 0, 7) + bytes(30), 'it_len 7'),
           (struct.pack('<BBH', 0, 0, 0) + bytes(30), 'it_len 0'),
           (struct.pack('<BBH', 0, 0, 0xffff) + bytes(30), 'it_len 65535')]
    return out


def stored(frame, store):
    """The truth, from the definition. A byte count cuts every frame to that many bytes, whatever it holds.
    Otherwise a header that passes the shape check is cut as asked, and anything else is kept whole."""
    if isinstance(store, int):
        return min(len(frame), store)
    try:
        it_len = radiotap.length(frame)
    except radiotap.RadiotapError:
        return len(frame)
    return it_len if store == 'radiotap' else len(frame)


class Assembler(unittest.TestCase):
    def test_labels_become_distances_from_the_next_instruction(self):
        prog = bpf.assemble([(0x80, 0, 0, 0), (0x35, 'big', 'small', 100), ('small',), (0x06, 0, 0, 1), ('big',),
                             (0x06, 0, 0, 2)])
        self.assertEqual(prog, ((0x80, 0, 0, 0), (0x35, 1, 0, 100), (0x06, 0, 0, 1), (0x06, 0, 0, 2)))

    def test_a_missing_label_a_repeated_label_and_a_backward_jump_are_refused(self):
        for lines in ([(0x15, 'nowhere', 0, 1), (0x06, 0, 0, 0)],
                      [('a',), (0x06, 0, 0, 0), ('a',), (0x06, 0, 0, 1)],
                      [('back',), (0x80, 0, 0, 0), (0x15, 'back', 0, 1), (0x06, 0, 0, 0)]):
            with self.assertRaises(ValueError):
                bpf.assemble(lines)

    def test_a_jump_of_more_than_255_is_refused(self):
        lines = [(0x15, 'far', 0, 1)] + [(0x80, 0, 0, 0)] * 256 + [('far',), (0x06, 0, 0, 0)]
        with self.assertRaises(ValueError):
            bpf.assemble(lines)
        lines = [(0x15, 'far', 0, 1)] + [(0x80, 0, 0, 0)] * 255 + [('far',), (0x06, 0, 0, 0)]
        self.assertEqual(bpf.assemble(lines)[0], (0x15, 255, 0, 1))

    def test_a_program_must_end_in_a_return(self):
        with self.assertRaises(ValueError):
            bpf.assemble([(0x80, 0, 0, 0)])

    def test_an_instruction_is_8_bytes_in_the_kernels_layout(self):
        raw = bpf.encode(((0x15, 2, 3, 0x01020304), (0x06, 0, 0, ALL)))
        self.assertEqual(len(raw), 16)
        self.assertEqual(struct.unpack('=HBBI', raw[:8]), (0x15, 2, 3, 0x01020304))
        self.assertEqual(struct.unpack('=HBBI', raw[8:]), (0x06, 0, 0, ALL))

    def test_fprog_points_at_the_encoded_program(self):
        prog = bpf.capture_program(RADIOTAP, 'radiotap')
        packed, keep = bpf.fprog(prog)
        count, address = struct.unpack('HP', packed)
        self.assertEqual(count, len(prog))
        self.assertEqual(address, keep.buffer_info()[0])
        self.assertEqual(keep.tobytes(), bpf.encode(prog))


class Programs(unittest.TestCase):
    def test_the_capture_programs_are_the_ones_written_out_by_hand(self):
        self.assertEqual(bpf.capture_program(RADIOTAP, 'radiotap'), GOLDEN_RADIOTAP)
        self.assertEqual(bpf.capture_program(RADIOTAP, 'full'), GOLDEN_FULL)
        self.assertEqual(bpf.capture_program(RADIOTAP, 96), GOLDEN_96_BYTES)

    def test_a_byte_count_looks_at_no_byte_of_the_frame(self):
        # so it holds for any frame, and is what `tcpdump -s N` stores
        for n in (1, 96, 0xffffffff):
            loads = [insn for insn in bpf.capture_program(RADIOTAP, n) if insn[0] in (0x30, 0x28) and insn[3] < HATYPE - 28]
            self.assertEqual(loads, [])
            self.assertEqual(bpf.capture_program(RADIOTAP, n)[4], (0x06, 0, 0, n))

    def test_the_shape_program_is_the_capture_program_without_its_guard(self):
        for store in STORES:
            self.assertEqual(bpf.shape_program(store), bpf.capture_program(RADIOTAP, store)[4:])

    def test_the_guard_takes_the_link_type_it_is_given(self):
        self.assertEqual(bpf.capture_program(772, 'full')[1], (0x15, 0, 17, 772))

    def test_an_unknown_store_is_an_invalid_argument(self):
        for store in ('radiotap+24', 'all', None, 0, -1, 1.5, True, 1 << 32):
            with self.assertRaises(CaptureError) as caught:
                bpf.capture_program(RADIOTAP, store)
            self.assertEqual(caught.exception.code, 'invalid_argument')
        # a byte count out of range at either end is told the whole range it must fall in
        for store in (0, 1 << 32):
            with self.assertRaises(CaptureError) as caught:
                bpf.capture_program(RADIOTAP, store)
            self.assertEqual(caught.exception.message,
                             'a byte count to store must be 1 to 4294967295, not %d' % store)

    def test_what_is_stored_is_what_the_definition_says(self):
        for store in STORES:
            prog = bpf.capture_program(RADIOTAP, store)
            for frame, name in frames():
                got = min(bpf_ref.run(prog, frame, hatype=RADIOTAP), len(frame))
                self.assertEqual(got, stored(frame, store), '%s, store %s' % (name, store))

    def test_a_frame_the_filter_cannot_follow_is_kept_whole(self):
        prog = bpf.capture_program(RADIOTAP, 'radiotap')
        kept = 0
        for frame, name in frames():
            try:
                radiotap.length(frame)
            except radiotap.RadiotapError:
                self.assertEqual(bpf_ref.run(prog, frame, hatype=RADIOTAP), ALL, name)
                kept += 1
        self.assertGreaterEqual(kept, 7)

    def test_the_guard_rejects_other_link_types_our_own_frames_and_frames_without_a_device(self):
        frame = frames()[0][0]
        for store in ('radiotap', 'full'):
            prog = bpf.capture_program(RADIOTAP, store)
            self.assertNotEqual(bpf_ref.run(prog, frame, hatype=RADIOTAP), 0)
            self.assertEqual(bpf_ref.run(prog, frame, hatype=801), 0)
            self.assertEqual(bpf_ref.run(prog, frame, hatype=1), 0)
            self.assertEqual(bpf_ref.run(prog, frame, hatype=RADIOTAP, pkttype=OUTGOING), 0)
            self.assertEqual(bpf_ref.run(prog, frame, hatype=None), 0)
            for pkttype in (0, 1, 2, 3):
                self.assertNotEqual(bpf_ref.run(prog, frame, hatype=RADIOTAP, pkttype=pkttype), 0)
        prog = bpf.capture_program(RADIOTAP, 96)
        self.assertEqual(bpf_ref.run(prog, frame, hatype=RADIOTAP), 96)
        self.assertEqual(bpf_ref.run(prog, frame, hatype=801), 0)
        self.assertEqual(bpf_ref.run(prog, frame, hatype=RADIOTAP, pkttype=OUTGOING), 0)
        self.assertEqual(bpf_ref.run(prog, frame, hatype=None), 0)

    def test_no_load_can_fall_outside_a_frame(self):
        # the interpreter faults on such a load; the kernel would drop the frame uncounted
        rng = random.Random(8814)
        for store in STORES:
            prog = bpf.capture_program(RADIOTAP, store)
            for _ in range(20000):
                frame = bytes(rng.randrange(256) if rng.random() < 0.5 else 0 for _ in range(rng.randrange(0, 80)))
                got = min(bpf_ref.run(prog, frame, hatype=RADIOTAP), len(frame))
                self.assertEqual(got, stored(frame, store), frame.hex())

    def test_drop_all_stores_nothing(self):
        for frame, _ in frames():
            self.assertEqual(bpf_ref.run(bpf.DROP_ALL, frame, hatype=RADIOTAP), 0)
        self.assertEqual(len(bpf.DROP_ALL), 1)


class Kernel(unittest.TestCase):
    """The kernel as the judge: a filter on a datagram socket pair cuts each datagram to its return value."""

    def pair(self, prog):
        a, b = socket.socketpair(socket.AF_UNIX, socket.SOCK_DGRAM)
        self.addCleanup(a.close)
        self.addCleanup(b.close)
        packed, keep = bpf.fprog(prog)
        b.setsockopt(socket.SOL_SOCKET, SO_ATTACH_FILTER, packed)
        b.setblocking(False)
        return a, b

    @linux_only
    def test_the_kernel_stores_what_the_definition_says(self):
        for store in STORES:
            a, b = self.pair(bpf.shape_program(store))
            for frame, name in frames():
                if not frame:
                    continue                    # an empty datagram is kept empty by any program
                a.send(frame)
                self.assertEqual(len(b.recv(65536)), stored(frame, store), '%s, store %s' % (name, store))

    @linux_only
    def test_the_kernel_and_the_interpreter_agree_on_random_frames(self):
        rng = random.Random(8815)
        for store in STORES:
            prog = bpf.shape_program(store)
            a, b = self.pair(prog)
            for _ in range(2000):
                frame = bytes(rng.randrange(256) if rng.random() < 0.5 else 0 for _ in range(rng.randrange(1, 80)))
                a.send(frame)
                self.assertEqual(len(b.recv(65536)), min(bpf_ref.run(prog, frame), len(frame)), frame.hex())

    @linux_only
    def test_the_kernel_accepts_the_guarded_program_and_ends_it_without_a_device(self):
        a, b = self.pair(bpf.capture_program(RADIOTAP, 'radiotap'))
        a.send(frames()[0][0])
        with self.assertRaises(BlockingIOError):
            b.recv(65536)

    @linux_only
    def test_drop_all_in_the_kernel(self):
        a, b = self.pair(bpf.DROP_ALL)
        a.send(frames()[0][0])
        with self.assertRaises(BlockingIOError):
            b.recv(65536)


if __name__ == '__main__':
    unittest.main()
