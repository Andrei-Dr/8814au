# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""radiotap.parse_rx on headers written by hand: what the driver's builder never emits, and every refusal.

Each header is spelled out byte by byte (presence words, then the body with its padding), so that these
vectors share no layout code with the parser.
"""
import struct
import unittest

from rtl8814au import _schema
from rtl8814au import manifest
from rtl8814au import radiotap

EXT, NS, VENDOR = 1 << 31, 1 << 29, 1 << 30
MORE = EXT | NS                         # another presence word follows, numbered from 0 again
B = bytes.fromhex


def hdr(words, body=b'', it_len=None, version=0, pad=0):
    prefix = b''.join(struct.pack('<I', w) for w in words)
    n = 4 + len(prefix) + len(body) if it_len is None else it_len
    return bytes([version, pad]) + struct.pack('<H', n) + prefix + body


def want(it_len, **filled):
    d = dict.fromkeys(radiotap.KEYS)
    d['it_len'] = it_len
    d.update(filled)
    return d


class Shape(unittest.TestCase):
    def test_the_keys_are_the_catalogs_rtap(self):
        shape = manifest.load().schemas['Rtap']
        self.assertEqual(sorted(radiotap.KEYS), sorted(shape['properties']))
        self.assertEqual(sorted(radiotap.KEYS), sorted(shape['required']))

    def test_every_key_reads_the_radiotap_field_the_catalog_names(self):
        m = manifest.load()
        self.assertEqual(radiotap.SOURCE, m.catalog['x-rtap'])

    def test_the_decoded_fields_are_the_ones_the_driver_writes(self):
        bits = manifest.load().radiotap['rx']['bits']
        written = dict((bit, name) for name, bit in bits.items() if name not in ('namespace', 'vendor_namespace', 'ext'))
        self.assertEqual(radiotap.DECODED, written)

    def test_exactly_the_declared_fields_have_raw_values(self):
        # a field decoded without being declared would escape the catalog's closure over api/radiotap.json
        self.assertEqual(set(radiotap._RAW), set(radiotap.DECODED))
        chains = {'chains': 'per_chain', 'it_len': 'header'}
        for key in radiotap.KEYS:
            self.assertIn(radiotap.SOURCE[key], set(radiotap.DECODED.values()) | set(chains.values()), key)

    def test_a_parsed_header_is_a_read_only_mapping(self):
        rtap = radiotap.parse_rx(hdr([1 << 1], B('10')))
        self.assertEqual(len(rtap), len(radiotap.KEYS))
        self.assertEqual(tuple(rtap), radiotap.KEYS)
        self.assertEqual(list(rtap.keys()), list(radiotap.KEYS))
        self.assertIn('freq', rtap)
        self.assertNotIn('undecoded', rtap)
        self.assertIsNone(rtap.get('no_such_key'))
        with self.assertRaises(KeyError):
            rtap['no_such_key']
        with self.assertRaises(TypeError):
            rtap['flags'] = 0
        self.assertEqual(rtap, rtap.to_dict())
        self.assertEqual(rtap.it_len, 9)

    def test_to_dict_is_the_catalogs_rtap(self):
        m = manifest.load()
        for header in (hdr([1 << 1], B('10')), hdr([1 << 19], B('07050f')),
                       hdr([1 << 21], B('4400 04 04 93000000 00 00 0000')),
                       hdr([(1 << 1) | MORE, (1 << 5) | (1 << 11)], B('10 c4 07'))):
            doc = radiotap.parse_rx(header).to_dict()
            self.assertEqual(_schema.validate(doc, m.schemas['Rtap'], m.schemas), [], header.hex())


class Values(unittest.TestCase):
    def check(self, header, expect, undecoded=()):
        rtap = radiotap.parse_rx(header)
        self.assertEqual(rtap.to_dict(), expect, header.hex())
        self.assertEqual(dict(rtap), expect, header.hex())
        self.assertEqual(rtap.undecoded, undecoded, header.hex())

    def test_flags_bits(self):
        self.check(hdr([1 << 1], B('5c')), want(9, flags=0x5c, fcs_included=True, fcs_ok=False, wep=True, frag=True))
        self.check(hdr([1 << 1], B('00')), want(9, flags=0, fcs_included=False, fcs_ok=True, wep=False, frag=False))
        self.check(hdr([1 << 1], B('10')), want(9, flags=0x10, fcs_included=True, fcs_ok=True, wep=False, frag=False))

    def test_rate_is_in_units_of_500_kbps(self):
        self.check(hdr([1 << 2], B('6c')), want(9, rate_kbps=54000))
        self.check(hdr([1 << 2], B('0b')), want(9, rate_kbps=5500))

    def test_channel_band_and_modulation_need_exactly_one_flag(self):
        for freq, flags, band, modulation in ((2412, 0x0080 | 0x0020, '2ghz', 'cck'),
                                              (5180, 0x0100 | 0x0040, '5ghz', 'ofdm'),
                                              (5180, 0x0100 | 0x0400, '5ghz', 'dyn'),
                                              (5955, 0x0000, None, None),
                                              (2412, 0x0180 | 0x0060, None, None),
                                              (2412, 0x0080 | 0x0420, '2ghz', None),
                                              (5180, 0xc100 | 0x0040, '5ghz', 'ofdm')):
            self.check(hdr([1 << 3], struct.pack('<HH', freq, flags)), want(12, freq=freq, band=band, modulation=modulation))

    def test_signal_is_signed_and_antenna_and_rx_flags_follow(self):
        # signal at 8, antenna at 9, RX flags (2 bytes, aligned to 2) at 10
        self.check(hdr([(1 << 5) | (1 << 11) | (1 << 14)], B('d0 03 0200')),
                   want(12, signal_dbm=-48, antenna=3, rx_flags=2))
        self.check(hdr([1 << 5], B('80')), want(9, signal_dbm=-128))
        self.check(hdr([1 << 5], B('7f')), want(9, signal_dbm=127))
        # antenna alone at 8, then a pad byte in front of the RX flags
        self.check(hdr([(1 << 11) | (1 << 14)], B('02 00 3412')), want(12, antenna=2, rx_flags=0x1234))

    def test_mcs_known_bits_decide_what_is_said(self):
        for known, flags, index, expect in ((0x07, 0x05, 15, {'index': 15, 'bw': 40, 'sgi': True}),
                                            (0x07, 0x00, 3, {'index': 3, 'bw': 20, 'sgi': False}),
                                            (0x07, 0x02, 3, {'index': 3, 'bw': 20, 'sgi': False}),      # 20L
                                            (0x07, 0x03, 3, {'index': 3, 'bw': 20, 'sgi': False}),      # 20U
                                            (0x07, 0x01, 3, {'index': 3, 'bw': 40, 'sgi': False}),
                                            (0x06, 0x05, 3, {'index': 3, 'bw': None, 'sgi': True}),
                                            (0x03, 0x05, 3, {'index': 3, 'bw': 40, 'sgi': None}),
                                            (0x02, 0xff, 31, {'index': 31, 'bw': None, 'sgi': None}),
                                            (0x05, 0x05, 3, None),          # the index is not known
                                            (0x00, 0x00, 0, None)):
            self.check(hdr([1 << 19], bytes([known, flags, index])), want(11, mcs=expect))

    def test_vht_known_bits_decide_what_is_said(self):
        # known (2), flags, bandwidth, mcs_nss of users 0..3, coding, group id, partial aid (2)
        for known, flags, bw, user0, expect in ((0x0044, 0x04, 4, 0x93, {'mcs': 9, 'nss': 3, 'bw': 80, 'sgi': True}),
                                                (0x0040, 0x04, 11, 0x01, {'mcs': 0, 'nss': 1, 'bw': 160, 'sgi': None}),
                                                (0x0004, 0x00, 4, 0x72, {'mcs': 7, 'nss': 2, 'bw': None, 'sgi': False}),
                                                (0x0044, 0x00, 0, 0x11, {'mcs': 1, 'nss': 1, 'bw': 20, 'sgi': False}),
                                                (0x0044, 0x00, 1, 0x11, {'mcs': 1, 'nss': 1, 'bw': 40, 'sgi': False}),
                                                (0x0044, 0x00, 5, 0x11, {'mcs': 1, 'nss': 1, 'bw': None, 'sgi': False}),
                                                (0x0000, 0xff, 4, 0x84, {'mcs': 8, 'nss': 4, 'bw': None, 'sgi': None}),
                                                (0x0044, 0x04, 4, 0x90, None)):       # user 0 has no stream
            body = struct.pack('<HBB', known, flags, bw) + bytes([user0, 0x21, 0x32, 0x43]) + B('0f 3f ffff')
            self.check(hdr([1 << 21], body), want(20, vht=expect))

    def test_ampdu_reference(self):
        # reference (4), flags (2), delimiter CRC, reserved
        self.check(hdr([1 << 20], B('efbeadde 0100 55 00')), want(16, ampdu_ref=0xdeadbeef))

    def test_a_field_this_driver_never_sends_in_front_moves_the_rest(self):
        # TSFT (8 bytes at 8), flags at 16, a pad byte, channel at 18
        header = hdr([(1 << 0) | (1 << 1) | (1 << 3)], B('0102030405060708 10 00 3c14 4001'))
        self.check(header, want(22, flags=0x10, fcs_included=True, fcs_ok=True, wep=False, frag=False,
                                freq=5180, band='5ghz', modulation='ofdm'), undecoded=((0, 0),))

    def test_fields_that_are_not_decoded_are_stepped_over_with_their_alignment(self):
        # flags 8, pad, FHSS 10..12, lock quality 12..14, antenna 14, pad, XChannel (aligned to 4) 16..24
        header = hdr([(1 << 1) | (1 << 4) | (1 << 7) | (1 << 11) | (1 << 18)],
                     B('10 00 aaaa bbbb 02 00 cccccccccccccccc'))
        self.check(header, want(24, flags=0x10, fcs_included=True, fcs_ok=True, wep=False, frag=False, antenna=2),
                   undecoded=((0, 4), (0, 7), (0, 18)))

    def test_one_extra_word_with_signal_and_antenna_is_one_chain(self):
        header = hdr([(1 << 1) | MORE, (1 << 5) | (1 << 11) | MORE, (1 << 5) | (1 << 11)], B('10 c4 07 c3 01'))
        self.check(header, want(21, flags=0x10, fcs_included=True, fcs_ok=True, wep=False, frag=False,
                                chains=[{'antenna': 7, 'signal_dbm': -60}, {'antenna': 1, 'signal_dbm': -61}]))

    def test_an_extra_word_with_other_fields_is_not_a_chain(self):
        flags = dict(flags=0x10, fcs_included=True, fcs_ok=True, wep=False, frag=False)
        self.check(hdr([(1 << 1) | MORE, 1 << 5], B('10 c4')), want(14, **flags), undecoded=((1, 5),))
        self.check(hdr([(1 << 1) | MORE, (1 << 5) | (1 << 6) | (1 << 11)], B('10 c4 a0 07')), want(16, **flags),
                   undecoded=((1, 5), (1, 6), (1, 11)))
        self.check(hdr([(1 << 1) | MORE, 0], B('10')), want(13, **flags))
        # a namespace bit with no word behind it changes nothing
        self.check(hdr([(1 << 1) | NS], B('10')), want(9, **flags))
        # a chain word between two words that are not chains keeps its place
        self.check(hdr([(1 << 1) | MORE, (1 << 6) | MORE, (1 << 5) | (1 << 11)], B('10 a0 c4 07')),
                   want(20, chains=[{'antenna': 7, 'signal_dbm': -60}], **flags), undecoded=((1, 6),))

    def test_sixteen_presence_words_are_read(self):
        self.check(hdr([MORE] * 15 + [0]), want(68))

    def test_the_pad_byte_is_not_checked(self):
        self.check(hdr([1 << 2], B('6c'), pad=0xff), want(9, rate_kbps=54000))

    def test_a_header_inside_a_larger_buffer_is_aligned_from_its_own_start(self):
        header = hdr([(1 << 1) | (1 << 4) | (1 << 7) | (1 << 11) | (1 << 18)],
                     B('10 00 aaaa bbbb 02 00 cccccccccccccccc'))
        expect = radiotap.parse_rx(header).to_dict()
        buf = B('ffffffffff') + header + B('0102030405')
        for view in (buf, bytearray(buf), memoryview(buf)):
            rtap = radiotap.parse_rx(view, 5)
            self.assertEqual(rtap.to_dict(), expect)
            self.assertEqual(dict(rtap), expect)
            self.assertEqual(radiotap.length(view, 5), 24)

    def test_length_reads_the_header_length_without_a_decode(self):
        self.assertEqual(radiotap.length(hdr([1 << 22], bytes(12))), 20)       # the rule would refuse this one
        self.assertEqual(radiotap.length(hdr([1 << 1], B('10')) + bytes(40)), 9)


class Refusals(unittest.TestCase):
    def refuse(self, reason, header, off=0):
        for call in (radiotap.parse_rx, radiotap._parse_uncached):
            with self.assertRaises(radiotap.RadiotapError) as caught:
                call(header, off)
            self.assertEqual(caught.exception.reason, reason, header.hex())
            self.assertTrue(str(caught.exception).startswith(reason + ': '), str(caught.exception))

    def test_short(self):
        good = hdr([1 << 1], B('10'))
        self.refuse('short', b'')
        self.refuse('short', good[:7])
        self.refuse('short', good, off=2)
        self.refuse('short', good, off=len(good) + 4)

    def test_version(self):
        self.refuse('version', hdr([1 << 1], B('10'), version=1))

    def test_length_below_a_header(self):
        self.refuse('length', hdr([1 << 1], B('10'), it_len=7))
        self.refuse('length', hdr([1 << 1], B('10'), it_len=0))

    def test_truncated(self):
        self.refuse('truncated', hdr([1 << 1], B('10'))[:-1])
        self.refuse('truncated', hdr([1 << 1], B('10'), it_len=0xffff))

    def test_presence_words_past_the_header(self):
        self.refuse('presence', hdr([(1 << 1) | MORE], B('10')))
        self.refuse('presence', hdr([MORE, MORE], B('000000'), it_len=15))

    def test_a_seventeenth_presence_word(self):
        self.refuse('presence', hdr([MORE] * 16 + [0]))

    def test_vendor_namespace(self):
        self.refuse('vendor_namespace', hdr([(1 << 1) | VENDOR], B('10')))
        self.refuse('vendor_namespace', hdr([(1 << 1) | MORE, VENDOR | EXT, 0], B('10 000000 0000000000')))

    def test_an_extended_word_without_a_namespace(self):
        self.refuse('ext_without_namespace', hdr([(1 << 1) | EXT, 0], B('10')))

    def test_a_field_outside_the_table(self):
        self.refuse('unknown_field', hdr([1 << 22], bytes(12)))
        self.refuse('unknown_field', hdr([1 << 28], bytes(4)))
        self.refuse('unknown_field', hdr([(1 << 1) | MORE, 1 << 23], bytes(13)))

    def test_a_field_past_the_header(self):
        self.refuse('field_past_header', hdr([1 << 1]))
        self.refuse('field_past_header', hdr([1 << 3], B('6c0980')))
        # the pad in front of an aligned field counts: flags 8, channel would start at 10 and end at 14
        self.refuse('field_past_header', hdr([(1 << 1) | (1 << 3)], B('10 6c0980 00')))

    def test_bytes_behind_the_last_field(self):
        self.refuse('length_mismatch', hdr([1 << 1], B('1000')))
        self.refuse('length_mismatch', hdr([0], B('00')))

    def test_the_checks_run_in_one_order(self):
        self.refuse('version', hdr([1 << 1], B('10'), version=1, it_len=3))
        self.refuse('length', hdr([1 << 1], B('10'), it_len=4))
        self.refuse('truncated', hdr([(1 << 1) | MORE], B('10'), it_len=200))
        # the presence words are all read before the first field is placed
        self.refuse('vendor_namespace', hdr([(1 << 22) | MORE, VENDOR], bytes(12)))
        self.refuse('presence', hdr([(1 << 22) | MORE], bytes(2)))
        self.refuse('vendor_namespace', hdr([(1 << 1) | VENDOR | EXT, 0], B('10')))
        # fields are placed in bit order, each checked as it is reached
        self.refuse('field_past_header', hdr([(1 << 3) | (1 << 25)], B('00')))
        self.refuse('unknown_field', hdr([(1 << 1) | (1 << 25)], B('10')))

    def test_length_refuses_what_the_shape_check_refuses(self):
        for reason, header in (('short', B('000009')), ('version', hdr([1 << 1], B('10'), version=2)),
                               ('length', hdr([1 << 1], B('10'), it_len=7)),
                               ('truncated', hdr([1 << 1], B('10'))[:-1])):
            with self.assertRaises(radiotap.RadiotapError) as caught:
                radiotap.length(header)
            self.assertEqual(caught.exception.reason, reason)

    def test_a_refusal_is_a_value_error(self):
        self.assertTrue(issubclass(radiotap.RadiotapError, ValueError))


if __name__ == '__main__':
    unittest.main()
