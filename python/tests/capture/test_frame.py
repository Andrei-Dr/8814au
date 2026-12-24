# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Frames: what a capture hands out for one received frame, and how they are made from a block.

A frame owns a copy of its stored bytes and is valid forever. Its contract is attribute access. Nothing of the
radiotap header is decoded until it is asked for, and then once.
"""
import gc
import struct
import sys
import unittest
import zlib

import fakekernel
import rtap_vendor_vectors
from rtl8814au import _schema, manifest, radiotap
from rtl8814au._capture import _py, bpf
from rtl8814au._capture.frame import Frame, PyFrame
from rtl8814au._capture.ring import Ring

BLOCK = 4096
# two headers the driver's builder emits: legacy 1 Mbit/s without signal, and OFDM 54 Mbit/s with FCS and signal
OURS = rtap_vendor_vectors.OURS
LEGACY = bytes.fromhex('00001200' '0e480000' '00' '02' '8509' 'a000' '00' '00' '0000')
OFDM = bytes.fromhex('00001200' '2e480000' '10' '6c' '6414' '4001' 'c9' '00' '0000')
ACK = bytes.fromhex('d4000000' '020000000001')
BEACON = bytes.fromhex('80000000' 'ffffffffffff' '020000000002' '020000000002' '0000') + bytes(12)


def with_fcs(dot11):
    return dot11 + struct.pack('<I', zlib.crc32(dot11))


FRAMES = [(LEGACY + ACK, 28, 1765238400, 123456789),
          (OFDM, 18 + 40, 1765238400, 123457000),                      # cut to its header in the kernel
          (OFDM + with_fcs(BEACON), 18 + 40, 1765238401, 5)]


def block(frames=FRAMES, tp_mac=96):
    buf = bytearray(BLOCK)
    fakekernel.write_block(buf, 0, frames, tp_mac=tp_mac)
    return buf


def made(frames=FRAMES, start=0, limit=1000, **kw):
    return _py.frames(block(frames, **kw), 0, BLOCK, start, limit, PyFrame)


class FromABlock(unittest.TestCase):
    def test_one_frame_per_stored_frame(self):
        out = made()
        self.assertEqual(len(out), 3)
        for frame, (data, wire, sec, nsec) in zip(out, FRAMES):
            self.assertIsInstance(frame, Frame)
            self.assertEqual((frame.ts_ns, frame.len, frame.cap_len, frame.data),
                             (sec * 10**9 + nsec, wire, len(data), data))
            self.assertIs(type(frame.data), bytes)
            self.assertEqual(frame.ts_source, 'kernel-rx')

    def test_a_frame_owns_its_bytes(self):
        buf = block()
        frame = _py.frames(buf, 0, BLOCK, 0, 1, PyFrame)[0]
        buf[:] = bytes(len(buf))                                # the block is refilled by the kernel
        self.assertEqual(frame.data, LEGACY + ACK)
        self.assertEqual(frame.rtap['freq'], 2437)

    def test_a_window_of_the_block(self):
        self.assertEqual([f.len for f in made(start=1)], [58, 58])
        self.assertEqual([f.cap_len for f in made(limit=2)], [28, 18])
        self.assertEqual([f.cap_len for f in made(start=1, limit=1)], [18])
        self.assertEqual(made(start=3), [])
        self.assertEqual(made(limit=0), [])
        self.assertEqual(made(frames=[]), [])

    def test_the_data_offset_is_read_from_every_frame(self):
        for tp_mac in (74, 82, 88, 96):
            self.assertEqual([f.data for f in made(tp_mac=tp_mac)], [f[0] for f in FRAMES])

    def test_a_block_that_lies_makes_no_frames(self):
        buf = block()
        struct.pack_into('=I', buf, 12, 4)                      # one frame more than the chain has
        with self.assertRaises(_py.RingCorrupt):
            _py.frames(buf, 0, BLOCK, 0, 10, PyFrame)

    def test_the_contract_is_attribute_access(self):
        frame = made()[0]
        self.assertNotIsInstance(frame, tuple)
        with self.assertRaises(TypeError):
            frame[0]
        with self.assertRaises(TypeError):
            iter(frame)
        self.assertFalse(hasattr(frame, '__dict__'))            # five slots and nothing else per frame


class OnARing(unittest.TestCase):
    def test_making_frames_leaves_no_view_of_the_ring(self):
        fk = fakekernel.FakeKernel()
        ring = Ring(fk, block_bytes=BLOCK, blocks=4, retire_ms=25, program=bpf.capture_program(803, 'full'), clock=fk.clock)
        self.addCleanup(ring.close)
        for data, wire, sec, nsec in FRAMES:
            fk.deliver(data, wire, sec, nsec)
        fk.tick()
        block = ring.next(10)
        out = _py.frames(block._lease, block.base, BLOCK, 0, 10, PyFrame)
        self.assertEqual(ring.exports(), 1)                     # the lease, and nothing the frames hold on to
        ring.release()                                          # so the block goes back without a complaint
        self.assertEqual([f.data for f in out], [f[0] for f in FRAMES])
        self.assertEqual(out[2].rtap['signal_dbm'], -55)

    def test_a_refused_block_leaves_no_view_either(self):
        fk = fakekernel.FakeKernel()
        ring = Ring(fk, block_bytes=BLOCK, blocks=4, retire_ms=25, program=bpf.capture_program(803, 'full'), clock=fk.clock)
        self.addCleanup(ring.close)
        fk.deliver(LEGACY + ACK)
        fk.deliver(LEGACY + ACK)
        fk.tick()
        block = ring.next(10)
        struct.pack_into('=I', fk.mm, 48, 16)                   # the first frame's next offset: into itself
        try:
            _py.frames(block._lease, block.base, BLOCK, 0, 10, PyFrame)
        except _py.RingCorrupt as error:
            kept = error                                        # the traceback keeps the walk's locals alive
        self.assertEqual(kept.reason, 'chain')
        self.assertEqual(ring.exports(), 1)
        ring.release()


class Radiotap(unittest.TestCase):
    def setUp(self):
        self.calls = []
        real = radiotap.parse_rx

        def counted(buf, off=0):
            self.calls.append(1)
            return real(buf, off)
        radiotap.parse_rx = counted
        self.addCleanup(setattr, radiotap, 'parse_rx', real)

    def test_nothing_is_decoded_until_asked(self):
        out = made()
        [(f.ts_ns, f.len, f.cap_len, f.data) for f in out]
        self.assertEqual(self.calls, [])

    def test_the_header_is_looked_up_once_per_frame(self):
        frame = made()[2]
        self.assertEqual((frame.rtap['freq'], frame.rtap['signal_dbm'], frame.rtap['rate_kbps']), (5220, -55, 54000))
        self.assertIs(frame.rtap, frame.rtap)
        self.assertIsNone(frame.rtap_error)
        self.assertEqual(frame.fcs_len, 4)
        self.assertEqual(len(self.calls), 1)
        self.assertEqual(dict(frame.rtap), frame.rtap.to_dict())

    def test_a_header_the_rule_cannot_follow(self):
        vendor = bytes.fromhex('00000c00' '00000040' '00000000')            # a vendor namespace
        frame = made(frames=[(vendor + ACK, 22, 0, 0)])[0]
        self.assertIsNone(frame.rtap)
        self.assertEqual(frame.rtap_error, 'vendor_namespace')
        self.assertIsNone(frame.rtap)
        self.assertEqual(len(self.calls), 1)                    # the refusal is kept as well
        self.assertEqual(frame.fcs_len, 0)
        self.assertEqual((frame.rtap_raw, frame.dot11), (vendor, ACK))     # its length is still its length

    def test_a_header_with_a_vendor_namespace_is_read(self):
        frame = made(frames=[(OURS + ACK, 54, 0, 0)])[0]
        self.assertIsNone(frame.rtap_error)
        self.assertEqual((frame.rtap['freq'], frame.rtap['signal_dbm']), (5220, -55))
        self.assertEqual(frame.rtap['quality'], rtap_vendor_vectors.QUALITY)
        self.assertIsNone(frame.rtap['vendor'])
        self.assertEqual((frame.rtap_raw, frame.dot11, frame.fcs_len), (OURS, ACK, 4))

    def test_a_header_that_fails_the_shape_check_cannot_be_split(self):
        for data in (b'\x01' + LEGACY[1:] + ACK, LEGACY[:17], b'\x00\x00\x07\x00' + bytes(20), b''):
            frame = made(frames=[(data, max(len(data), 1), 0, 0)])[0]
            self.assertIsNone(frame.rtap)
            self.assertIn(frame.rtap_error, ('short', 'version', 'length', 'truncated'))
            self.assertEqual((frame.rtap_raw, frame.dot11), (data, b''))
            self.assertEqual(frame.fcs_len, 0)


class Parts(unittest.TestCase):
    def test_header_and_802_11_bytes_as_delivered(self):
        ack, cut, beacon = made()
        self.assertEqual((ack.rtap_raw, ack.dot11, ack.fcs_len), (LEGACY, ACK, 0))
        self.assertEqual((cut.rtap_raw, cut.dot11, cut.fcs_len), (OFDM, b'', 4))
        self.assertEqual((beacon.rtap_raw, beacon.dot11), (OFDM, with_fcs(BEACON)))
        # the FCS is in the stored bytes and both lengths count it
        self.assertEqual(struct.unpack('<I', beacon.dot11[-4:])[0], zlib.crc32(beacon.dot11[:-4]))
        self.assertTrue(beacon.rtap['fcs_ok'])

    def test_fcs_len_comes_from_the_flag_alone(self):
        no_flag = made(frames=[(LEGACY + with_fcs(BEACON), 18 + 40, 0, 0)])[0]
        self.assertEqual(no_flag.fcs_len, 0)


class Dropped(unittest.TestCase):
    """A frame is freed the moment the last reference to it goes, without the cycle collector, whatever was
    read from it: nothing a frame keeps leads back to the frame."""

    def freed_at_once(self, frames, read):
        data = frames[0].data
        gc.disable()
        self.addCleanup(gc.enable)
        before = sys.getrefcount(data)
        read(frames[0])
        del frames[:]
        self.assertEqual(sys.getrefcount(data), before - 1)

    def test_a_frame_nobody_read(self):
        self.freed_at_once(made(), lambda frame: None)

    def test_a_frame_whose_header_was_read(self):
        self.freed_at_once(made(), lambda frame: (frame.rtap['freq'], frame.rtap, frame.fcs_len, frame.to_json(True)))

    def test_a_frame_whose_header_was_refused(self):
        vendor = bytes.fromhex('00000c00' '00000040' '00000000')
        for data in (vendor + ACK, LEGACY[:17], b'\x01' + LEGACY[1:]):
            self.freed_at_once(made(frames=[(data, 46, 0, 0)]),
                               lambda frame: (frame.rtap, frame.rtap_error, frame.fcs_len, frame.to_json()))


class Json(unittest.TestCase):
    def setUp(self):
        m = manifest.load()
        self.schema, self.components = m.schemas['Frame'], m.schemas

    def valid(self, doc):
        self.assertEqual(_schema.validate(doc, self.schema, self.components), [])
        return doc

    def test_the_catalogs_frame(self):
        ack, cut, beacon = made()
        doc = self.valid(cut.to_json())
        self.assertEqual(sorted(doc), ['cap_len', 'len', 'rtap', 'ts_ns', 'ts_source'])
        self.assertEqual((doc['ts_ns'], doc['len'], doc['cap_len']), (1765238400123457000, 58, 18))
        self.assertEqual(doc['rtap'], cut.rtap.to_dict())
        self.assertEqual(sorted(doc['rtap']), sorted(radiotap.KEYS))

    def test_with_the_payload(self):
        doc = self.valid(made()[2].to_json(payload=True))
        self.assertEqual((doc['rtap_raw'], doc['dot11'], doc['fcs_len']),
                         (OFDM.hex(), with_fcs(BEACON).hex(), 4))

    def test_a_frame_without_a_readable_header(self):
        frame = made(frames=[(LEGACY[:17], 46, 0, 0)])[0]
        doc = self.valid(frame.to_json())
        self.assertEqual((doc['rtap'], doc['rtap_error']), (None, 'truncated'))
        doc = self.valid(frame.to_json(payload=True))
        self.assertEqual((doc['rtap_raw'], doc['dot11'], doc['fcs_len']), (LEGACY[:17].hex(), '', 0))

    def test_no_error_key_on_a_good_frame(self):
        self.assertNotIn('rtap_error', made()[0].to_json(payload=True))


if __name__ == '__main__':
    unittest.main()
