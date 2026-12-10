# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Capture files as the SDK writes them: the pcap and pcapng headers and the layout of one record.

Every expectation is written out from the formats' own definitions (the libpcap file format; the pcapng
specification's section header, interface description and enhanced packet blocks), with a small block walker
of the tests' own. That tcpdump and tshark read such files without a complaint is test_capture_files.py.
"""
import struct
import unittest

import rtl8814au
from rtl8814au import pcap

OFDM = bytes.fromhex('00001200' '2e480000' '10' '6c' '6414' '4001' 'c9' '00' '0000')
ACK = bytes.fromhex('d4000000' '020000000001')
TS = 1765238400 * 10**9 + 123456789


def blocks(data):
    """The blocks of a pcapng byte string as (type, body). Each block says its length at both ends."""
    out, at = [], 0
    while at < len(data):
        kind, total = struct.unpack_from('=II', data, at)
        assert total % 4 == 0 and total >= 12 and at + total <= len(data), (at, total)
        assert struct.unpack_from('=I', data, at + total - 4)[0] == total, 'the two lengths of a block differ'
        out.append((kind, data[at + 8:at + total - 4]))
        at += total
    return out


def options(body):
    """The options at the end of a block body as [(code, value)], up to and without the end-of-options mark."""
    out, at = [], 0
    while True:
        code, size = struct.unpack_from('=HH', body, at)
        at += 4
        if code == 0:
            assert size == 0 and at == len(body), 'the options do not end the block'
            return out
        out.append((code, body[at:at + size]))
        at += (size + 3) & ~3


class Pcap(unittest.TestCase):
    def test_the_file_header(self):
        # magic for nanosecond timestamps, version 2.4, no time zone offset, no accuracy, snap length, link type
        self.assertEqual(pcap.pcap_header(), struct.pack('=IHHiIII', 0xa1b23c4d, 2, 4, 0, 0, 262144, 127))
        self.assertEqual(pcap.pcap_header(96), struct.pack('=IHHiIII', 0xa1b23c4d, 2, 4, 0, 0, 96, 127))
        self.assertEqual(len(pcap.pcap_header()), 24)

    def test_a_record(self):
        frame = OFDM + ACK
        self.assertEqual(pcap.pcap_record(TS, 300, frame),
                         struct.pack('=IIII', 1765238400, 123456789, len(frame), 300) + frame)

    def test_a_record_of_nothing(self):
        self.assertEqual(pcap.pcap_record(0, 0, b''), bytes(16))


class Pcapng(unittest.TestCase):
    def test_the_section_header_names_the_writer(self):
        (kind, body), _ = blocks(pcap.pcapng_header())
        self.assertEqual(kind, 0x0a0d0d0a)
        magic, major, minor, length = struct.unpack_from('=IHHq', body, 0)
        self.assertEqual((magic, major, minor, length), (0x1a2b3c4d, 1, 0, -1))
        credit = 'rtl8814au %s (%s)' % (rtl8814au.__version__, rtl8814au.__url__)
        self.assertEqual(options(body[16:]), [(4, credit.encode())])            # shb_userappl
        self.assertIn('https://github.com/Andrei-Dr/8814au', credit)

    def test_the_interface_block_without_anything_given(self):
        _, (kind, body) = blocks(pcap.pcapng_header())
        self.assertEqual(kind, 1)
        self.assertEqual(struct.unpack_from('=HHI', body, 0), (127, 0, 262144))
        self.assertEqual(options(body[8:]), [(9, b'\x09')])                     # if_tsresol: nanoseconds

    def test_the_interface_block_says_which_module_captured(self):
        info = {'srcversion': '0123456789ABCDEF0123456', 'rtw_api': '1.0+6145f1643d3b',
                'monitor_flags': 'fcsfail=honored,control=accepted_ignored'}
        _, (_, body) = blocks(pcap.pcapng_header(snaplen=64, ifname='wlan1', info=info))
        self.assertEqual(struct.unpack_from('=HHI', body, 0), (127, 0, 64))
        self.assertEqual(options(body[8:]), [
            (2, b'wlan1'),                                                      # if_name
            (3, b'monitor_flags=fcsfail=honored,control=accepted_ignored; rtw_api=1.0+6145f1643d3b; '
                b'srcversion=0123456789ABCDEF0123456'),                         # if_description, keys in order
            (9, b'\x09')])

    def test_the_description_reads_back(self):
        info = {'b': 'two=2', 'a': 'one', 'c.d-e_f': ''}
        self.assertEqual(pcap.parse_description(pcap.describe(info)), info)
        self.assertEqual(pcap.describe({}), '')
        self.assertEqual(pcap.parse_description(''), {})

    def test_what_a_description_cannot_carry_is_refused(self):
        for info in ({'a b': 'x'}, {'a=b': 'x'}, {'': 'x'}, {'a': 'x; y'}, {'a': 'x\ny'}, {'a': 1}, {1: 'a'},
                     {'a': 'x\x00'}):
            with self.assertRaises(ValueError, msg=repr(info)):
                pcap.describe(info)

    def test_the_same_input_gives_the_same_bytes(self):
        a = pcap.pcapng_header(96, 'mon0', {'x': '1', 'y': '2'})
        b = pcap.pcapng_header(96, 'mon0', {'y': '2', 'x': '1'})
        self.assertEqual(a, b)
        self.assertEqual(len(a) % 4, 0)

    def test_a_packet_block(self):
        for frame in (OFDM + ACK, OFDM + ACK + b'\x01', OFDM + ACK + b'\x01\x02', OFDM + ACK + b'\x01\x02\x03', b''):
            (kind, body), = blocks(pcap.pcapng_record(TS, 300, frame))
            self.assertEqual(kind, 6)
            ifid, hi, lo, cap, wire = struct.unpack_from('=IIIII', body, 0)
            self.assertEqual((ifid, hi << 32 | lo, cap, wire), (0, TS, len(frame), 300))
            self.assertEqual(body[20:20 + cap], frame)
            self.assertEqual(body[20 + cap:], bytes(-cap % 4))                  # padded to 32 bits, no options

    def test_a_file_is_its_header_and_its_records(self):
        data = pcap.pcapng_header() + pcap.pcapng_record(TS, 28, OFDM + ACK) + pcap.pcapng_record(TS + 1, 18, OFDM)
        self.assertEqual([kind for kind, _ in blocks(data)], [0x0a0d0d0a, 1, 6, 6])

    def test_the_snap_length_is_a_positive_whole_number(self):
        for bad in (0, -1, 1.5, '96', None, True):
            with self.assertRaises(ValueError, msg=repr(bad)):
                pcap.pcap_header(bad)
            with self.assertRaises(ValueError, msg=repr(bad)):
                pcap.pcapng_header(bad)


if __name__ == '__main__':
    unittest.main()
