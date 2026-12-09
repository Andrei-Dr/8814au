# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The monitor.capture cases' own file readers, on files built here byte by byte (never by the SDK's writer)."""
import struct
import unittest

from rtl8814au.conformance.cases.monitor_capture import read_pcap, read_pcapng

FRAME = b'\x00\x00\x08\x00\x00\x00\x00\x00' + b'\xd4\x00\x00\x00' + b'\x02\x00\x00\x00\x00\x01'


def pcap(order='<', magic=0xa1b23c4d, link=127, frames=(FRAME, FRAME)):
    out = struct.pack(order + 'IHHiIII', magic, 2, 4, 0, 0, 65535, link)
    for f in frames:
        out += struct.pack(order + 'IIII', 1, 2, len(f), len(f)) + f
    return out


def block(typ, body, order='<'):
    pad = body + b'\0' * (-len(body) % 4)
    n = 12 + len(pad)
    return struct.pack(order + 'II', typ, n) + pad + struct.pack(order + 'I', n)


def pcapng(order='<', link=127, frames=(FRAME,)):
    out = block(0x0a0d0d0a, struct.pack(order + 'IHHq', 0x1a2b3c4d, 1, 0, -1), order)
    out += block(1, struct.pack(order + 'HHI', link, 0, 0), order)
    for f in frames:
        out += block(6, struct.pack(order + 'IIIII', 0, 0, 1, len(f), len(f)) + f, order)
    return out


class Readers(unittest.TestCase):
    def test_pcap_both_byte_orders(self):
        for order in '<>':
            self.assertEqual(read_pcap(pcap(order)), (127, [len(FRAME)] * 2))
        self.assertEqual(read_pcap(pcap(magic=0xa1b2c3d4, frames=())), (127, []))

    def test_pcap_cut_record_is_an_error(self):
        with self.assertRaisesRegex(ValueError, 'cut'):
            read_pcap(pcap()[:-3])
        with self.assertRaisesRegex(ValueError, 'not a pcap'):
            read_pcap(b'\0' * 24)

    def test_pcapng_both_byte_orders(self):
        for order in '<>':
            self.assertEqual(read_pcapng(pcapng(order, frames=(FRAME, FRAME, FRAME))), ([127], [len(FRAME)] * 3))

    def test_pcapng_bad_trailer_is_an_error(self):
        data = bytearray(pcapng())
        data[-1] ^= 1
        with self.assertRaisesRegex(ValueError, 'does not hold'):
            read_pcapng(bytes(data))
        with self.assertRaisesRegex(ValueError, 'not a pcapng'):
            read_pcapng(pcap())


if __name__ == '__main__':
    unittest.main()
