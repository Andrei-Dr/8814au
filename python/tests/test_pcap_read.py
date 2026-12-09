# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Reading capture files: pcap in both byte orders and both clock resolutions, and pcapng.

The files are laid out here from the formats' own definitions (the libpcap file format, the pcapng
specification), by a small writer of the tests' own that can say what the SDK's writer never says: the other
byte order, microseconds, another link type. A file the SDK wrote must read back to its frames and write again
to the same bytes.
"""
import os
import shutil
import struct
import tempfile
import unittest

from rtl8814au import pcap
from rtl8814au._capture.frame import Frame
from rtl8814au.errors import CaptureError

OFDM = bytes.fromhex('00001200' '2e480000' '10' '6c' '6414' '4001' 'c9' '00' '0000')       # flags: FCS included
NOFCS = bytes.fromhex('00001200' '2e480000' '00' '6c' '6414' '4001' 'c9' '00' '0000')
ACK = bytes.fromhex('d4000000' '020000000001')
FCS = bytes.fromhex('a1b2c3d4')
TS = 1765238400 * 10**9 + 123456789
INFO = {'rtw_api': '1.0+000000000000', 'srcversion': '0123456789ABCDEF0123456'}


def pcap_file(order, records, linktype=127, snaplen=262144, nano=True):
    """A pcap file in byte order '<' or '>'; records: (ts_ns, orig_len, stored bytes)."""
    out = [struct.pack(order + 'IHHiIII', 0xa1b23c4d if nano else 0xa1b2c3d4, 2, 4, 0, 0, snaplen, linktype)]
    for ts, orig, data in records:
        frac = ts % 10**9 if nano else ts % 10**9 // 1000
        out.append(struct.pack(order + 'IIII', ts // 10**9, frac, len(data), orig) + data)
    return b''.join(out)


def block(order, kind, body):
    body += bytes(-len(body) % 4)
    return struct.pack(order + 'II', kind, 12 + len(body)) + body + struct.pack(order + 'I', 12 + len(body))


def option(order, code, value):
    return struct.pack(order + 'HH', code, len(value)) + value + bytes(-len(value) % 4)


def pcapng_file(order, records, linktype=127, tsresol=None, extra=b'', tsoffset=None):
    """A pcapng file in byte order order: a section, one interface, then extra blocks, then one enhanced
    packet block per record; tsresol is the if_tsresol byte (None: no option, microseconds), tsoffset the
    if_tsoffset value (seconds, or raw bytes to write as the option's value; None: no option)."""
    shb = block(order, 0x0a0d0d0a, struct.pack(order + 'IHHq', 0x1a2b3c4d, 1, 0, -1))
    opts = b'' if tsresol is None else option(order, 9, bytes([tsresol]))
    if tsoffset is not None:
        opts += option(order, 14, tsoffset if isinstance(tsoffset, bytes) else struct.pack(order + 'q', tsoffset))
    opts += struct.pack(order + 'HH', 0, 0) if opts else b''
    idb = block(order, 1, struct.pack(order + 'HHI', linktype, 0, 262144) + opts)
    out = [shb, idb, extra]
    for ticks, orig, data in records:
        out.append(block(order, 6, struct.pack(order + 'IIIII', 0, ticks >> 32, ticks & 0xffffffff, len(data), orig)
                         + data))
    return b''.join(out)


FRAMES = [OFDM + ACK + FCS, NOFCS + ACK, OFDM + ACK + FCS + b'\x00' * 300]


class Pcap(unittest.TestCase):
    def check(self, got, records):
        self.assertEqual(got.ended, 'end_of_file')
        self.assertEqual(len(got.frames), len(records))
        for frame, (ts, orig, data) in zip(got.frames, records):
            self.assertIsInstance(frame, Frame)
            self.assertEqual((frame.ts_ns, frame.len, frame.cap_len, frame.data), (ts, orig, len(data), data))

    def test_nanoseconds_in_both_byte_orders(self):
        records = [(TS + i, len(f), f) for i, f in enumerate(FRAMES)]
        for order in '<>':
            got = pcap.parse(pcap_file(order, records, snaplen=1000))
            self.assertEqual((got.format, got.linktype, got.snaplen), ('pcap', 127, 1000), order)
            self.check(got, records)

    def test_microseconds_in_both_byte_orders(self):
        records = [(TS - TS % 1000 + 1000 * i, len(f), f) for i, f in enumerate(FRAMES)]
        for order in '<>':
            self.check(pcap.parse(pcap_file(order, records, nano=False)), records)

    def test_what_the_sdk_writes_reads_back_and_writes_again_to_the_same_bytes(self):
        data = pcap.pcap_header(100) + b''.join(pcap.pcap_record(TS + i, len(f) + 7, f[:100])
                                                 for i, f in enumerate(FRAMES))
        got = pcap.parse(data)
        self.check(got, [(TS + i, len(f) + 7, f[:100]) for i, f in enumerate(FRAMES)])
        again = pcap.pcap_header(got.snaplen) + b''.join(pcap.pcap_record(f.ts_ns, f.len, f.data) for f in got.frames)
        self.assertEqual(again, data)


class Pcapng(unittest.TestCase):
    def test_what_the_sdk_writes_reads_back_and_writes_again_to_the_same_bytes(self):
        head = pcap.pcapng_header(262144, 'wlan1', INFO, 'subtype beacon')
        data = head + b''.join(pcap.pcapng_record(TS + i, len(f), f) for i, f in enumerate(FRAMES))
        got = pcap.parse(data)
        self.assertEqual((got.format, got.linktype, got.snaplen, got.ended), ('pcapng', 127, 262144, 'end_of_file'))
        self.assertEqual([(f.ts_ns, f.len, f.data) for f in got.frames],
                         [(TS + i, len(f), f) for i, f in enumerate(FRAMES)])
        self.assertTrue(got.about['userappl'].startswith('rtl8814au '))
        self.assertEqual((got.about['if_name'], got.about['info'], got.about['filter']), ('wlan1', INFO, 'subtype beacon'))
        again = pcap.pcapng_header(got.snaplen, got.about['if_name'], got.about['info'], got.about['filter'])
        again += b''.join(pcap.pcapng_record(f.ts_ns, f.len, f.data) for f in got.frames)
        self.assertEqual(again, data)

    def test_both_byte_orders_and_every_clock_resolution(self):
        # if_tsresol: 10^-n for n below 128, 2^-(n - 128) above; without the option, microseconds
        for tsresol, ticks, ns in ((None, 1765238400123456, 1765238400123456000), (6, 7, 7000), (9, TS, TS),
                                   (3, 5, 5000000), (128 + 10, 1024 * 3 + 512, 3 * 10**9 + 5 * 10**8)):
            for order in '<>':
                got = pcap.parse(pcapng_file(order, [(ticks, len(ACK), NOFCS + ACK)], tsresol=tsresol))
                self.assertEqual([f.ts_ns for f in got.frames], [ns], (tsresol, order))

    def test_the_interface_time_offset_is_added(self):
        # if_tsoffset: seconds to add to every timestamp of the interface (signed)
        for offset in (100, -5, 0):
            for order in '<>':
                got = pcap.parse(pcapng_file(order, [(TS, 30, NOFCS + ACK)], tsresol=9, tsoffset=offset))
                self.assertEqual([f.ts_ns for f in got.frames], [TS + offset * 10**9], (offset, order))

    def test_a_time_offset_that_is_not_eight_bytes_is_refused(self):
        with self.assertRaises(CaptureError) as caught:
            pcap.parse(pcapng_file('<', [(TS, 30, NOFCS + ACK)], tsresol=9, tsoffset=b'\x01\x02\x03\x04'))
        self.assertEqual(caught.exception.code, 'invalid_argument')

    def test_blocks_the_sdk_does_not_write_are_stepped_over(self):
        # a name resolution block and an interface statistics block, as dumpcap writes them
        extra = block('<', 4, struct.pack('<HH', 0, 0)) + block('<', 5, struct.pack('<III', 0, 0, 0))
        got = pcap.parse(pcapng_file('<', [(TS, 30, NOFCS + ACK)], tsresol=9, extra=extra))
        self.assertEqual(len(got.frames), 1)

    def test_simple_packet_blocks_are_refused_not_skipped(self):
        # a simple packet block holds a frame without a timestamp: stepping over it would lose the frame silently
        spb = block('<', 3, struct.pack('<I', 30) + NOFCS + ACK)
        with self.assertRaises(CaptureError) as caught:
            pcap.parse(pcapng_file('<', [(TS, 30, NOFCS + ACK)], tsresol=9, extra=spb))
        self.assertEqual(caught.exception.code, 'invalid_argument')

    def test_a_section_without_an_interface_is_refused(self):
        shb = block('<', 0x0a0d0d0a, struct.pack('<IHHq', 0x1a2b3c4d, 1, 0, -1))
        with self.assertRaises(CaptureError) as caught:
            pcap.parse(shb)
        self.assertEqual(caught.exception.code, 'invalid_argument')

    def test_any_buffer_of_the_bytes_is_read(self):
        import array
        data = pcap.pcapng_header() + pcap.pcapng_record(TS, 30, NOFCS + ACK)
        for buf in (bytearray(data), memoryview(data), array.array('I', data[:len(data) // 4 * 4])):
            self.assertEqual(len(pcap.parse(buf).frames), 1, type(buf))

    def test_a_packet_of_an_interface_that_was_never_described_is_refused(self):
        data = pcapng_file('<', [(TS, 30, NOFCS + ACK)], tsresol=9)
        bad = data.replace(struct.pack('<IIIII', 0, TS >> 32, TS & 0xffffffff, len(NOFCS + ACK), 30),
                           struct.pack('<IIIII', 1, TS >> 32, TS & 0xffffffff, len(NOFCS + ACK), 30))
        with self.assertRaises(CaptureError) as caught:
            pcap.parse(bad)
        self.assertEqual(caught.exception.code, 'invalid_argument')


class OtherLinkTypes(unittest.TestCase):
    def test_a_file_that_is_not_radiotap_is_refused(self):
        for data in (pcap_file('<', [(TS, 30, ACK)], linktype=105), pcapng_file('<', [(TS, 30, ACK)], linktype=105)):
            with self.assertRaises(CaptureError) as caught:
                pcap.parse(data)
            self.assertEqual(caught.exception.code, pcap.OTHER_LINKTYPE_CODE)
            self.assertIn('link type 105 (not radiotap)', caught.exception.message)

    def test_the_refusal_code_is_one_the_sdk_has_and_not_a_capability_gap(self):
        # unsupported is the code of a capability the adapter lacks; a file says nothing about the adapter
        self.assertIn(pcap.OTHER_LINKTYPE_CODE, CaptureError.CODES)
        self.assertNotEqual(pcap.OTHER_LINKTYPE_CODE, 'unsupported')

    def test_or_reported_without_a_frame(self):
        for fmt, data in (('pcap', pcap_file('>', [(TS, 30, ACK)], linktype=105)),
                          ('pcapng', pcapng_file('>', [(TS, 30, ACK)], linktype=105))):
            got = pcap.parse(data, on_other_linktype='report')
            self.assertEqual((got.format, got.linktype, got.frames, got.ended), (fmt, 105, [], 'other_linktype'))

    def test_report_or_refuse_only(self):
        with self.assertRaises(CaptureError) as caught:
            pcap.parse(pcap_file('<', []), on_other_linktype='ignore')
        self.assertEqual(caught.exception.code, 'invalid_argument')


class RobustWalk(unittest.TestCase):
    def test_a_record_that_runs_past_the_end_ends_the_walk_with_the_frames_so_far(self):
        records = [(TS + i, len(f), f) for i, f in enumerate(FRAMES)]
        for fmt, data in (('pcap', pcap_file('<', records)), ('pcapng', pcapng_file('<', records, tsresol=9))):
            whole = pcap.parse(data)
            last = len(FRAMES[-1])
            for cut in (1, 4, last, last + 10):                 # inside the data, at its start, inside the header
                got = pcap.parse(data[:-cut])
                self.assertEqual((got.ended, [f.data for f in got.frames]), ('file_truncated', FRAMES[:2]), (fmt, cut))
            self.assertEqual(len(whole.frames), 3)

    def test_records_are_stepped_by_the_stored_length_and_no_length_is_corrected(self):
        # an orig_len that is not the stored length, in both directions, and an FCS that the flags do not announce
        records = [(TS, 9000, OFDM + ACK), (TS + 1, 3, NOFCS + ACK + FCS), (TS + 2, len(OFDM + ACK + FCS), OFDM + ACK + FCS)]
        for data in (pcap_file('<', records), pcapng_file('<', records, tsresol=9)):
            got = pcap.parse(data)
            self.assertEqual([(f.len, f.cap_len) for f in got.frames],
                             [(9000, len(OFDM + ACK)), (3, len(NOFCS + ACK + FCS)), (len(OFDM + ACK + FCS),) * 2])
            # fcs_len comes from the radiotap flags and from nothing else
            self.assertEqual([f.fcs_len for f in got.frames], [4, 0, 4])
            self.assertEqual(got.frames[1].dot11, ACK + FCS)

    def test_a_file_that_is_not_a_capture_file_is_refused(self):
        for data in (b'', b'GIF89a' + bytes(40), bytes(24), pcap_file('<', [])[:20]):
            with self.assertRaises(CaptureError) as caught:
                pcap.parse(data)
            self.assertEqual(caught.exception.code, 'invalid_argument', data[:8])

    def test_a_pcapng_block_that_lies_about_its_length_is_refused(self):
        data = pcapng_file('<', [(TS, 30, NOFCS + ACK)], tsresol=9)
        last = struct.unpack_from('<I', data, len(data) - 4)[0]                         # the last block's length
        for bad in (data[:-4] + struct.pack('<I', last + 4),                              # the two lengths differ
                    data[:-last] + struct.pack('<II', 6, last - 3) + data[8 - last:]):     # not a multiple of 4
            with self.assertRaises(CaptureError) as caught:
                pcap.parse(bad)
            self.assertEqual(caught.exception.code, 'invalid_argument')


class Files(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.mkdtemp(prefix='rtl8814au-read-')
        self.addCleanup(shutil.rmtree, self.dir, True)

    def test_read_takes_a_path(self):
        path = os.path.join(self.dir, 'a.pcapng')
        with open(path, 'wb') as f:
            f.write(pcap.pcapng_header() + pcap.pcapng_record(TS, 30, NOFCS + ACK))
        got = pcap.read(path)
        self.assertEqual((got.path, got.format, len(got.frames)), (path, 'pcapng', 1))
        self.assertEqual(got.frames[0].rtap['freq'], 5220)

    def test_a_path_that_cannot_be_read(self):
        for path, code in ((os.path.join(self.dir, 'none.pcap'), 'invalid_argument'), (self.dir, 'invalid_argument')):
            with self.assertRaises(CaptureError) as caught:
                pcap.read(path)
            self.assertEqual(caught.exception.code, code, path)


if __name__ == '__main__':
    unittest.main()
