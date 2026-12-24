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
from rtap_vendor_vectors import (OUR_BLOCK, OUR_HEADER, OURS, OURS_FIELDS, OURS_WITH_CHAINS, QUALITY, STRANGER,
                                 STRANGER_BLOCK)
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
        # chains read the per-chain words, it_len the header, vendor and quality the vendor namespace bit, which
        # opens a block the reader decodes by its own table (_QUALITY_GROUPS) and no field of DECODED
        others = {'chains': 'per_chain', 'it_len': 'header', 'vendor': 'vendor_namespace', 'quality': 'vendor_namespace'}
        for key in radiotap.KEYS:
            self.assertIn(radiotap.SOURCE[key], set(radiotap.DECODED.values()) | set(others.values()), key)

    def test_the_block_the_reader_decodes_is_the_one_the_facts_describe(self):
        vendor = manifest.load().radiotap['rx']['vendor']
        # the members of the block (valid, snr[4], evm[4], sig_evm, cfo_short[2], cfo_tail[2]) and one spare byte
        self.assertEqual(radiotap._QUALITY.size + 1, vendor['len'])
        self.assertEqual(sorted(group for _, _, _, group, _ in radiotap._QUALITY_GROUPS), sorted(vendor['valid_bits']))
        # the bits of a group follow each other, and no two groups share one
        used = [vendor['valid_bits'][group] + i for _, _, count, group, _ in radiotap._QUALITY_GROUPS
                for i in range(count)]
        self.assertEqual(len(used), len(set(used)))
        self.assertLessEqual(max(used), 15)         # the valid mask is 16 bits
        # the vectors of these tests name the block the facts name
        self.assertEqual('%02x:%02x:%02x' % tuple(OURS[22:25]), vendor['oui'])
        self.assertEqual((OURS[25], OURS[26] | OURS[27] << 8), (vendor['sub_namespace'], vendor['len']))
        self.assertEqual(vendor['field'], 0)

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


class VendorNamespace(unittest.TestCase):
    """A vendor namespace in a header: every standard field reads as without it, our block is decoded, a
    stranger's is reported by OUI, sub-namespace and its bytes, and none of it is an error."""

    def read(self, header):
        rtap = radiotap.parse_rx(header)
        self.assertEqual(rtap.to_dict(), radiotap._parse_uncached(header).to_dict())
        self.assertEqual(dict(rtap), rtap.to_dict())
        for key in radiotap.KEYS:
            self.assertEqual(rtap[key], rtap.to_dict()[key], key)
        return rtap

    def test_the_block_of_the_driver_is_decoded(self):
        rtap = self.read(OURS)
        self.assertEqual(rtap.to_dict(), want(44, quality=QUALITY, **OURS_FIELDS))
        self.assertEqual(rtap.undecoded, ())

    def test_the_block_behind_per_chain_words(self):
        fields = dict(OURS_FIELDS, antenna=None)
        chains = [{'antenna': 0, 'signal_dbm': -50}, {'antenna': 1, 'signal_dbm': -52}]
        self.assertEqual(self.read(OURS_WITH_CHAINS).to_dict(), want(56, quality=QUALITY, chains=chains, **fields))

    def test_the_standard_fields_read_as_without_the_block(self):
        plain = hdr([(1 << 1) | (1 << 2) | (1 << 3) | (1 << 5) | (1 << 11) | (1 << 14)],
                    B('10 6c 6414 4001 c9 00 0000'))
        self.assertEqual(self.read(plain).to_dict(), want(18, **OURS_FIELDS))
        ours = self.read(OURS)
        for key, value in OURS_FIELDS.items():
            self.assertEqual(ours[key], value, key)

    def test_a_value_whose_valid_bit_is_clear_reads_none(self):
        # valid 0 and every byte set: nothing was measured, so nothing is said
        header = OURS[:28] + B('0000') + bytes([0x55]) * 14
        self.assertEqual(self.read(header)['quality'],
                         {'valid': 0, 'snr_db': [None] * 4, 'evm_db': [None] * 4, 'sig_evm_db': None,
                          'cfo_short_khz': [None] * 2, 'cfo_tail_khz': [None] * 2})

    def test_every_valid_bit_has_its_value(self):
        # valid 0x1fff: all four paths, all four streams, the signal field, both offsets of both estimates
        # snr 2 4 6 8, evm 10 12 14 16, sig_evm 18, cfo_short 20 1, cfo_tail -1 3, spare; steps 0.5 dB, 312.5 kHz / 128
        header = OURS[:28] + B('ff1f') + B('02 04 06 08 0a 0c 0e 10 12 14 01 ff 03 80')
        step = 312.5 / 128
        self.assertEqual(self.read(header)['quality'],
                         {'valid': 0x1fff, 'snr_db': [1.0, 2.0, 3.0, 4.0], 'evm_db': [5.0, 6.0, 7.0, 8.0],
                          'sig_evm_db': 9.0, 'cfo_short_khz': [20 * step, 1 * step],
                          'cfo_tail_khz': [-1 * step, 3 * step]})

    def test_a_strangers_block_is_reported_with_its_bytes(self):
        rtap = self.read(STRANGER)
        self.assertEqual(rtap.to_dict(), want(24, flags=0x10, fcs_included=True, fcs_ok=True, wep=False, frag=False,
                                              vendor=[STRANGER_BLOCK]))
        self.assertEqual(rtap.undecoded, ())

    def test_the_two_halves_of_our_name_make_a_stranger_of_each_other(self):
        # the same sub-namespace under another OUI, and our OUI under another sub-namespace
        for header in (OURS[:22] + B('00e04d') + OURS[25:], OURS[:22] + OURS[22:25] + B('15') + OURS[26:]):
            rtap = self.read(header)
            self.assertIsNone(rtap['quality'])
            self.assertEqual([b['length'] for b in rtap['vendor']], [16])
            self.assertEqual(rtap['vendor'][0]['raw'], OUR_BLOCK.hex())

    def test_our_name_without_the_blocks_field_is_not_decoded(self):
        header = OURS[:8] + B('00000000') + OURS[12:]
        rtap = self.read(header)
        self.assertIsNone(rtap['quality'])
        self.assertEqual(rtap['vendor'], [{'oui': '00:e0:4c', 'sub_namespace': 20, 'length': 16,
                                           'raw': OUR_BLOCK.hex(), 'truncated': False}])

    def test_a_longer_block_than_ours_is_decoded_from_its_start(self):
        # a later release may append fields: skip length 18, two more bytes
        header = bytearray(OURS + B('abcd'))
        header[2] += 2
        header[26] = 18
        self.assertEqual(self.read(bytes(header))['quality'], QUALITY)

    def test_two_namespaces_each_aligned_behind_the_other(self):
        # presence: flags and a vendor namespace; its word and another vendor namespace; its word
        # flags 16, pad, header A at 18: 11:22:33, 7, 3 bytes at 24; pad at 27; our header at 28, block at 34
        header = hdr([(1 << 1) | VENDOR | EXT, 1 | VENDOR | EXT, 1],
                     B('10 00 112233 07 0300 aabbcc 00') + OUR_HEADER + OUR_BLOCK)
        rtap = self.read(header)
        self.assertEqual(rtap['vendor'], [dict(STRANGER_BLOCK, length=3, raw='aabbcc')])
        self.assertEqual(rtap['quality'], QUALITY)

    def test_the_radiotap_namespace_resumes_behind_the_vendors_bytes(self):
        # flags 16, pad, the stranger's header at 18 and its 2 bytes at 24, then a chain word: signal at 26
        header = hdr([(1 << 1) | VENDOR | EXT, 1 | MORE, (1 << 5) | (1 << 11)],
                     B('10 00 112233 07 0200 aabb c4 07'))
        rtap = self.read(header)
        self.assertEqual(rtap['chains'], [{'antenna': 7, 'signal_dbm': -60}])
        self.assertEqual(rtap['vendor'], [dict(STRANGER_BLOCK, length=2, raw='aabb')])

    def test_a_vendor_namespace_may_run_over_several_words(self):
        # the second word of the namespace carries no bit of the radiotap kind: it continues the vendor's own
        header = hdr([(1 << 1) | VENDOR | EXT, 1 | EXT, 1 << 1], B('10 00 112233 07 0100 aa'))
        self.assertEqual(self.read(header)['vendor'], [dict(STRANGER_BLOCK, length=1, raw='aa')])

    def test_a_vendor_bit_with_no_word_behind_it_reports_its_block(self):
        header = hdr([(1 << 1) | VENDOR], B('10 00 112233 07 0400 aabbccdd'))
        self.assertEqual(self.read(header)['vendor'], [STRANGER_BLOCK])
        # and it is never ours: nothing says that the block has the driver's field
        ours = hdr([(1 << 1) | VENDOR], B('10 00') + OUR_HEADER + OUR_BLOCK)
        rtap = self.read(ours)
        self.assertIsNone(rtap['quality'])
        self.assertEqual(rtap['vendor'][0]['length'], 16)

    def test_an_empty_block_is_a_block(self):
        header = hdr([(1 << 1) | VENDOR | EXT, 1], B('10 00 112233 07 0000'))
        self.assertEqual(self.read(header)['vendor'], [dict(STRANGER_BLOCK, length=0, raw='')])

    def test_a_long_block_is_cut_for_the_report_and_says_so(self):
        body = bytes(i % 251 for i in range(300))
        rtap = self.read(hdr([(1 << 1) | VENDOR | EXT, 1], B('10 00 112233 07 2c01') + body))
        block = rtap['vendor'][0]
        self.assertEqual((block['length'], block['truncated'], len(block['raw'])), (300, True, 128))
        self.assertEqual(block['raw'], body[:64].hex())

    def test_a_header_without_a_vendor_namespace_reads_none(self):
        self.assertEqual(self.read(hdr([(1 << 1)], B('10')))['vendor'], None)
        self.assertEqual(self.read(hdr([(1 << 1)], B('10')))['quality'], None)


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

    def test_a_vendor_bit_with_no_word_and_no_header_behind_it(self):
        # a vendor bit with no presence word behind it is fine (the next tests), but its header must be there
        self.refuse('vendor_namespace', hdr([(1 << 1) | VENDOR], B('10')))
        self.refuse('vendor_namespace', hdr([(1 << 1) | MORE, VENDOR], B('10 0000 0000')))

    def test_both_namespace_bits_in_one_word(self):
        self.refuse('vendor_namespace', hdr([(1 << 1) | VENDOR | MORE, 1], B('10 00 112233 07 0000')))

    def test_a_truncated_vendor_header(self):
        # flags at 12, the header would lie at 14..20: only 5 bytes of it are inside it_len
        self.refuse('vendor_namespace', hdr([(1 << 1) | VENDOR | EXT, 1], B('10 00 112233 07')))
        self.refuse('vendor_namespace', hdr([(1 << 1) | VENDOR | EXT, 1], B('10')))

    def test_a_skip_length_past_the_header(self):
        self.refuse('vendor_namespace', hdr([(1 << 1) | VENDOR | EXT, 1], B('10 00 112233 07 0500 aabbccdd')))
        self.refuse('vendor_namespace', hdr([(1 << 1) | VENDOR | EXT, 1], B('10 00 112233 07 ffff aabbccdd')))
        # ours: the length the block says, 16, with 15 bytes behind it
        self.refuse('vendor_namespace', OURS[:-1][:2] + B('2b00') + OURS[4:-1])

    def test_our_block_shorter_than_its_layout(self):
        # the length field and the bytes agree (15), but the block has 16
        header = bytearray(OURS[:-1])
        header[2], header[26] = 43, 15
        self.refuse('vendor_namespace', bytes(header))

    def test_bytes_behind_the_vendor_block(self):
        self.refuse('length_mismatch', hdr([(1 << 1) | VENDOR | EXT, 1], B('10 00 112233 07 0200 aabbcc')))
        self.refuse('length_mismatch', hdr([(1 << 1) | MORE, VENDOR | EXT, 0], B('10 000000 0000000000')))

    def test_a_chain_of_vendor_words_that_never_ends(self):
        self.refuse('presence', hdr([(1 << 1) | VENDOR | EXT] + [EXT] * 16, B('10 00 112233 07 0000')))

    def test_a_radiotap_word_behind_a_vendor_that_continues_without_a_namespace_bit(self):
        self.refuse('ext_without_namespace', hdr([(1 << 1) | VENDOR | EXT, 1 | MORE, EXT], B('10 00 112233 07 0000')))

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
        self.refuse('vendor_namespace', hdr([(1 << 22) | MORE, VENDOR | MORE], bytes(12)))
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
