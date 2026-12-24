# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""radiotap.parse_rx against the driver's own header builder over its whole input domain."""
import os
import unittest

import rtap_oracle
from rtl8814au import _schema
from rtl8814au import manifest
from rtl8814au import radiotap


class Oracle(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.vectors = rtap_oracle.vectors()

    def test_the_whole_input_domain_is_there(self):
        self.assertEqual(len(self.vectors), rtap_oracle.LINES)
        self.assertGreater(sum(1 for _, v in self.vectors if not v['driver_test']), 0)

    def test_every_header_decodes_to_the_values_that_went_in(self):
        for header, v in self.vectors:
            want = rtap_oracle.expected(header, v)
            got = radiotap.parse_rx(header).to_dict()
            if got != want:
                self.fail('header %s built from %r\n got  %r\n want %r' % (header.hex(), v, got, want))

    def test_the_uncached_rule_reads_the_same(self):
        for header, v in self.vectors:
            want = rtap_oracle.expected(header, v)
            got = radiotap._parse_uncached(header).to_dict()
            if got != want:
                self.fail('header %s built from %r\n got  %r\n want %r' % (header.hex(), v, got, want))

    def test_each_key_read_alone_equals_the_whole_dict(self):
        for header, v in self.vectors:
            rtap = radiotap.parse_rx(header)
            whole = rtap.to_dict()
            for key in radiotap.KEYS:
                if rtap[key] != whole[key]:
                    self.fail('header %s key %s: alone %r, in the dict %r' % (header.hex(), key, rtap[key], whole[key]))
            self.assertEqual(dict(rtap), whole)

    def test_nothing_of_a_driver_header_is_stepped_over(self):
        for header, _ in self.vectors:
            self.assertEqual(radiotap.parse_rx(header).undecoded, (), header.hex())

    def test_the_first_8_bytes_name_the_layout(self):
        # the driver writes its layout decision into the frame: version, pad, it_len and the first presence word
        for subset in (self.vectors, [(h, v) for h, v in self.vectors if v['driver_test']]):
            by_key = {}
            for header, _ in subset:
                prefix_end = 8
                while header[prefix_end - 1] & 0x80:        # bit 31 of the last presence word read: one more follows
                    prefix_end += 4
                table = radiotap._parse_uncached(header)._layout.table
                by_key.setdefault(header[:8], set()).add((header[8:prefix_end], table))
            self.assertEqual(len(by_key), rtap_oracle.LAYOUTS)
            ambiguous = [k.hex() for k, layouts in by_key.items() if len(layouts) != 1]
            self.assertEqual(ambiguous, [], 'first 8 bytes that name more than one layout')

    def test_every_key_is_filled_by_some_header_and_empty_in_another(self):
        seen, missing = set(), set()
        for header, _ in self.vectors:
            for key, value in radiotap.parse_rx(header).to_dict().items():
                (missing if value is None else seen).add(key)
        # the builder is run without quality values, so no header of it has a vendor namespace: vendor and quality
        # are filled by the headers of test_radiotap_rx.py and the tshark differential
        vendor = {'vendor', 'quality'}
        self.assertEqual(seen, set(radiotap.KEYS) - vendor)
        # always there in this driver's headers: the header itself, FLAGS, CHANNEL and RX_FLAGS
        self.assertEqual(missing, set(radiotap.KEYS) - {'it_len', 'flags', 'fcs_included', 'fcs_ok', 'wep', 'frag',
                                                         'freq', 'band', 'modulation', 'rx_flags'})

    def test_one_header_per_layout_is_the_catalogs_rtap(self):
        m = manifest.load()
        shape = m.schemas['Rtap']
        done = set()
        for header, _ in self.vectors:
            if header[:8] in done:
                continue
            done.add(header[:8])
            self.assertEqual(_schema.validate(radiotap.parse_rx(header).to_dict(), shape, m.schemas), [], header.hex())
        self.assertEqual(len(done), rtap_oracle.LAYOUTS)


class OracleMustRun(unittest.TestCase):
    """Outside a checkout the oracle is not there and its tests skip; a gate may not accept that."""

    def setUp(self):
        self.saved = (rtap_oracle._TOOL, rtap_oracle._cache, os.environ.pop('RTL8814AU_REQUIRE_LINUX', None))
        rtap_oracle._TOOL = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'no-such-directory')
        rtap_oracle._cache = None

    def tearDown(self):
        rtap_oracle._TOOL, rtap_oracle._cache, flag = self.saved
        os.environ.pop('RTL8814AU_REQUIRE_LINUX', None)
        if flag is not None:
            os.environ['RTL8814AU_REQUIRE_LINUX'] = flag

    def test_without_the_drivers_tools_the_oracle_tests_skip(self):
        with self.assertRaises(unittest.SkipTest):
            rtap_oracle.vectors()

    def test_where_nothing_may_skip_a_missing_oracle_fails(self):
        os.environ['RTL8814AU_REQUIRE_LINUX'] = '1'
        with self.assertRaises(AssertionError):
            rtap_oracle.vectors()


if __name__ == '__main__':
    unittest.main()
