# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The layout memo of radiotap.parse_rx: the rule runs once per header shape, and a remembered layout is
used only for a header it is exact for.

A header's first 8 bytes (version, pad, it_len, first presence word) are the memo's key. Every probe below is
made against a WARM memo: a keying mistake shows only when a remembered layout is found for a header it does
not fit.
"""
import struct
import unittest

import rtap_oracle
from rtap_vendor_vectors import OURS, QUALITY, STRANGER
from rtl8814au import radiotap

EXT, NS = 1 << 31, 1 << 29
MORE = EXT | NS
B = bytes.fromhex


def hdr(words, body=b'', it_len=None, version=0, pad=0):
    prefix = b''.join(struct.pack('<I', w) for w in words)
    n = 4 + len(prefix) + len(body) if it_len is None else it_len
    return bytes([version, pad]) + struct.pack('<H', n) + prefix + body


CHAIN = hdr([(1 << 1) | MORE, (1 << 5) | (1 << 11)], B('10 c4 07'))        # flags, then one chain


def remembered(rtap):
    return any(rtap._layout is layout for layout in radiotap._MEMO.values())


class Memo(unittest.TestCase):
    def setUp(self):
        radiotap._MEMO.clear()

    def tearDown(self):
        radiotap._MEMO.clear()

    def test_the_rule_runs_once_per_shape(self):
        first = radiotap.parse_rx(CHAIN)
        again = radiotap.parse_rx(CHAIN)
        self.assertIs(first._layout, again._layout)
        self.assertEqual(len(radiotap._MEMO), 1)
        self.assertIsNot(radiotap._parse_uncached(CHAIN)._layout, radiotap._parse_uncached(CHAIN)._layout)

    def test_a_vendor_header_is_part_of_the_shape(self):
        # the same first 8 bytes and the same presence words, another OUI: the remembered layout of our block
        # must not decode a stranger's, nor the other way round
        stranger = OURS[:22] + bytes.fromhex('112233') + OURS[25:]
        other_name = OURS[:25] + bytes.fromhex('15') + OURS[26:]
        for first, second, quality in ((OURS, stranger, None), (stranger, OURS, QUALITY), (OURS, other_name, None)):
            radiotap._MEMO.clear()
            self.assertEqual(radiotap.parse_rx(first)['quality'] is None, first is stranger)
            rtap = radiotap.parse_rx(second)
            self.assertEqual(rtap['quality'], quality)
            self.assertEqual(rtap['vendor'] is None, quality is not None)
            self.assertEqual(rtap.to_dict(), radiotap._parse_uncached(second).to_dict())

    def test_a_vendor_header_of_another_length_is_not_served_from_the_memo(self):
        radiotap.parse_rx(STRANGER)
        # the same it_len and presence words: 4 bytes of block become 2 bytes and 2 bytes behind it
        other = bytearray(STRANGER)
        other[18] = 2
        with self.assertRaises(radiotap.RadiotapError) as caught:
            radiotap.parse_rx(bytes(other))
        self.assertEqual(caught.exception.reason, 'length_mismatch')

    def test_same_shape_other_values_is_a_hit(self):
        radiotap.parse_rx(CHAIN)
        other = hdr([(1 << 1) | MORE, (1 << 5) | (1 << 11)], B('50 b0 02'))
        rtap = radiotap.parse_rx(other)
        self.assertTrue(remembered(rtap))
        self.assertEqual(len(radiotap._MEMO), 1)
        self.assertEqual((rtap['flags'], rtap['fcs_ok'], rtap['chains']), (0x50, False, [{'antenna': 2, 'signal_dbm': -80}]))

    def test_a_hit_inside_a_larger_buffer_and_for_every_buffer_type(self):
        radiotap.parse_rx(CHAIN)
        buf = B('ffffffffff') + CHAIN + B('0102030405')
        for view in (buf, bytearray(buf), memoryview(buf)):
            rtap = radiotap.parse_rx(view, 5)
            self.assertTrue(remembered(rtap))
            self.assertEqual(rtap.to_dict(), radiotap._parse_uncached(CHAIN).to_dict())
        self.assertEqual(len(radiotap._MEMO), 1)

    def test_a_hit_is_not_used_for_a_buffer_shorter_than_the_header(self):
        radiotap.parse_rx(CHAIN)
        for cut in (CHAIN[:-1], CHAIN[:12], CHAIN[:8]):
            with self.assertRaises(radiotap.RadiotapError) as caught:
                radiotap.parse_rx(cut)
            self.assertEqual(caught.exception.reason, 'truncated')
        buf = B('ffff') + CHAIN[:-1]
        with self.assertRaises(radiotap.RadiotapError) as caught:
            radiotap.parse_rx(buf, 2)
        self.assertEqual(caught.exception.reason, 'truncated')

    def test_a_hit_is_not_used_when_the_later_presence_words_differ(self):
        # same first 8 bytes as CHAIN (it_len 15, the same first word), another second word: signal and noise
        other = hdr([(1 << 1) | MORE, (1 << 5) | (1 << 6)], B('10 c4 a0'))
        self.assertEqual(other[:8], CHAIN[:8])
        radiotap.parse_rx(CHAIN)
        rtap = radiotap.parse_rx(other)
        self.assertFalse(remembered(rtap))
        self.assertIsNone(rtap['chains'])
        self.assertEqual(rtap.to_dict(), radiotap._parse_uncached(other).to_dict())
        self.assertEqual(rtap.undecoded, ((1, 5), (1, 6)))
        # nothing was replaced: the first shape is still the remembered one, and still read right
        self.assertEqual(len(radiotap._MEMO), 1)
        back = radiotap.parse_rx(CHAIN)
        self.assertTrue(remembered(back))
        self.assertEqual(back['chains'], [{'antenna': 7, 'signal_dbm': -60}])

    def test_the_header_length_is_part_of_the_key(self):
        radiotap.parse_rx(hdr([1 << 1], B('10')))
        # the same presence word with one byte more announced: the rule refuses it, a remembered layout must not serve it
        with self.assertRaises(radiotap.RadiotapError) as caught:
            radiotap.parse_rx(hdr([1 << 1], B('1000')))
        self.assertEqual(caught.exception.reason, 'length_mismatch')

    def test_the_version_byte_is_part_of_the_key(self):
        radiotap.parse_rx(CHAIN)
        with self.assertRaises(radiotap.RadiotapError) as caught:
            radiotap.parse_rx(b'\x01' + CHAIN[1:])
        self.assertEqual(caught.exception.reason, 'version')

    def test_the_first_presence_word_is_part_of_the_key(self):
        radiotap.parse_rx(hdr([1 << 5], B('c4')))
        rtap = radiotap.parse_rx(hdr([1 << 11], B('c4')))
        self.assertEqual((rtap['signal_dbm'], rtap['antenna']), (None, 0xc4))
        self.assertEqual(len(radiotap._MEMO), 2)

    def test_a_refused_header_is_never_remembered(self):
        for bad in (hdr([1 << 22], bytes(12)), hdr([1 << 1], B('1000')), CHAIN[:9]):
            for _ in range(2):
                with self.assertRaises(radiotap.RadiotapError):
                    radiotap.parse_rx(bad)
        self.assertEqual(len(radiotap._MEMO), 0)

    def test_the_memo_never_exceeds_its_cap(self):
        # the pad byte is in the key and is not checked: 256 keys per shape
        for word in (1 << 2, 1 << 5, 1 << 11):
            for pad in range(256):
                radiotap.parse_rx(hdr([word], B('6c'), pad=pad))
                self.assertLessEqual(len(radiotap._MEMO), radiotap.MEMO_CAP)

    def test_a_full_memo_starts_over(self):
        # shapes that never come again must not keep the ones in use out for good
        for pad in range(radiotap.MEMO_CAP):
            radiotap.parse_rx(hdr([1 << 2], B('6c'), pad=pad))
        self.assertEqual(len(radiotap._MEMO), radiotap.MEMO_CAP)
        rtap = radiotap.parse_rx(CHAIN)
        self.assertEqual(len(radiotap._MEMO), 1)
        self.assertTrue(remembered(rtap))
        self.assertTrue(remembered(radiotap.parse_rx(CHAIN)))
        self.assertEqual(rtap.to_dict(), radiotap._parse_uncached(CHAIN).to_dict())
        # a shape from before is compiled again when it returns, and reads the same
        again = radiotap.parse_rx(hdr([1 << 2], B('0b'), pad=7))
        self.assertEqual(again['rate_kbps'], 5500)
        self.assertEqual(len(radiotap._MEMO), 2)

    def test_the_cap_leaves_room_for_every_layout_of_the_driver(self):
        self.assertGreaterEqual(radiotap.MEMO_CAP, 2 * rtap_oracle.LAYOUTS)


class MemoAgainstTheBuilder(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.vectors = rtap_oracle.vectors()

    def setUp(self):
        radiotap._MEMO.clear()

    def tearDown(self):
        radiotap._MEMO.clear()

    def test_remembered_and_uncached_read_every_header_alike(self):
        hits = 0
        for header, v in self.vectors:
            rtap = radiotap.parse_rx(header)
            hits += remembered(rtap)
            want = rtap_oracle.expected(header, v)
            if rtap.to_dict() != want or radiotap._parse_uncached(header).to_dict() != want:
                self.fail('header %s: remembered %r, uncached %r, want %r'
                          % (header.hex(), rtap.to_dict(), radiotap._parse_uncached(header).to_dict(), want))
        # one layout per shape of the driver, and every header was served from it
        self.assertEqual(len(radiotap._MEMO), rtap_oracle.LAYOUTS)
        self.assertEqual(hits, len(self.vectors))

    def test_a_second_pass_compiles_nothing(self):
        for header, _ in self.vectors:
            radiotap.parse_rx(header)
        layouts = dict(radiotap._MEMO)
        for header, _ in self.vectors:
            radiotap.parse_rx(header)
        self.assertEqual(len(radiotap._MEMO), rtap_oracle.LAYOUTS)
        for key, layout in radiotap._MEMO.items():
            self.assertIs(layout, layouts[key])


if __name__ == '__main__':
    unittest.main()
