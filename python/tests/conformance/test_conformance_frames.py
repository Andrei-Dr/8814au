# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Frames cut at capture: radiotap and the 802.11 MAC header only, every address replaced."""
import struct
import unittest

from rtl8814au.conformance.frames import FrameScrubber, header_len

# a minimal radiotap header: version 0, length 12, one present word (flags + rate), flags 0x10 (FCS at the end)
RTAP = struct.pack('<BBHI', 0, 0, 12, 0x6) + b'\x10\x02\x00\x00'
A = bytes.fromhex('001122334455')
B = bytes.fromhex('00aabbccddee')
C = bytes.fromhex('0123456789ab')  # a group address (I/G bit set)
BC = b'\xff' * 6


def fc(ftype, sub, flags=0):
    return struct.pack('<H', (ftype << 2) | (sub << 4) | (flags << 8))


def beacon():
    """A beacon: header (24) then a body with an SSID element, then an FCS."""
    return RTAP + fc(0, 8) + b'\0\0' + BC + A + A + b'\x10\x00' + b'\0' * 12 + b'\x00\x07HomeNet' + b'FCS!'


class Cut(unittest.TestCase):
    def test_header_lengths_follow_frame_control(self):
        self.assertEqual(header_len(struct.unpack('<H', fc(0, 8))[0]), 24)  # beacon
        self.assertEqual(header_len(struct.unpack('<H', fc(0, 8, 0x80))[0]), 28)  # +HTC
        self.assertEqual(header_len(struct.unpack('<H', fc(1, 13))[0]), 10)  # ACK
        self.assertEqual(header_len(struct.unpack('<H', fc(1, 11))[0]), 16)  # RTS
        self.assertEqual(header_len(struct.unpack('<H', fc(2, 0))[0]), 24)  # data
        self.assertEqual(header_len(struct.unpack('<H', fc(2, 8))[0]), 26)  # QoS data
        self.assertEqual(header_len(struct.unpack('<H', fc(2, 8, 0x03))[0]), 32)  # QoS data, 4 addresses
        self.assertEqual(header_len(struct.unpack('<H', fc(2, 8, 0x83))[0]), 36)  # and HT control
        self.assertEqual(header_len(struct.unpack('<H', fc(2, 0, 0x80))[0]), 24)  # order bit without QoS: no HTC
        for f in (fc(3, 0), fc(1, 7), fc(1, 6), struct.pack('<H', 1)):  # extension, wrapper, ext, version 1
            self.assertIsNone(header_len(struct.unpack('<H', f)[0]), f.hex())

    def test_a_beacon_keeps_its_header_and_nothing_after(self):
        s = FrameScrubber()
        out = s.scrub(beacon())
        self.assertEqual(len(out), len(RTAP) + 24)
        self.assertEqual(out[:len(RTAP)], RTAP)
        h = out[len(RTAP):]
        self.assertEqual((h[4:10], h[10:16], h[16:22]), (BC, bytes.fromhex('020000000001'),
                                                         bytes.fromhex('020000000001')))
        self.assertNotIn(b'HomeNet', out)

    def test_addresses_are_numbered_per_kind_in_order_of_first_sight(self):
        s = FrameScrubber()
        d = s.scrub(RTAP + fc(2, 0, 0x03) + b'\0\0' + A + B + C + b'\0\0' + A + b'payload')
        h = d[len(RTAP):]
        self.assertEqual(len(h), 30)
        self.assertEqual([h[o:o + 6].hex() for o in (4, 10, 16, 24)],
                         ['020000000001', '020000000002', '030000000001', '020000000001'])
        ack = s.scrub(RTAP + fc(1, 13) + b'\0\0' + B + b'FCS!')
        self.assertEqual(ack[len(RTAP):].hex(), (fc(1, 13) + b'\0\0').hex() + '020000000002')

    def test_frames_it_cannot_size_or_with_a_vendor_namespace_are_dropped_and_counted(self):
        s = FrameScrubber()
        vendor = struct.pack('<BBHI', 0, 0, 8, 1 << 30)
        self.assertIsNone(s.scrub(vendor + fc(0, 8) + b'\0' * 22))
        self.assertIsNone(s.scrub(RTAP + fc(3, 0) + b'\0' * 30))
        self.assertIsNone(s.scrub(RTAP + fc(0, 8) + b'\0' * 10))
        self.assertIsNone(s.scrub(b'\x01' + RTAP[1:] + fc(0, 8) + b'\0' * 22))
        self.assertEqual(sum(s.dropped.values()), 4)
        self.assertEqual(sorted(s.dropped), ['a header this does not size', 'not radiotap version 0',
                                             'radiotap vendor namespace', 'shorter than its header'])


if __name__ == '__main__':
    unittest.main()
