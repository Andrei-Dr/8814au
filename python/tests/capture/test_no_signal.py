# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""no_signal(): how a frame stands on signal, read from the presence words of its radiotap header alone."""
import struct
import unittest

from rtl8814au._capture import _py
from rtl8814au._capture._py import NO_SIGNAL_AMPDU, NO_SIGNAL_NONE, NO_SIGNAL_UNKNOWN

SIGNAL, AMPDU, RADIOTAP_NS, VENDOR_NS, EXT = 1 << 5, 1 << 20, 1 << 29, 1 << 30, 1 << 31


def header(*words, pad=8):
    """A radiotap header with these presence words and PAD bytes of fields behind them."""
    it_len = 4 + 4 * len(words) + pad
    return struct.pack('<BBH', 0, 0, it_len) + b''.join(struct.pack('<I', w) for w in words) + bytes(pad)


def judge(data, wire=None, cap=None):
    wire = len(data) + 24 if wire is None else wire
    return _py.no_signal(data, 0, len(data) if cap is None else cap, wire)


class NoSignal(unittest.TestCase):
    def test_a_signal_in_the_first_word(self):
        self.assertEqual(judge(header(SIGNAL)), NO_SIGNAL_NONE)
        self.assertEqual(judge(header(SIGNAL | AMPDU)), NO_SIGNAL_NONE)

    def test_no_signal_with_and_without_an_ampdu_status(self):
        self.assertEqual(judge(header(1 << 1)), NO_SIGNAL_UNKNOWN)          # flags only
        self.assertEqual(judge(header(AMPDU)), NO_SIGNAL_AMPDU)

    def test_a_per_chain_signal_behind_a_radiotap_namespace_word(self):
        # the driver's layout: word 0 without a combined signal, the next radiotap namespace with one per chain
        self.assertEqual(judge(header(AMPDU | RADIOTAP_NS | EXT, SIGNAL | (1 << 11))), NO_SIGNAL_NONE)

    def test_bit_5_of_a_continued_namespace_is_field_37_not_a_signal(self):
        self.assertEqual(judge(header(AMPDU | EXT, SIGNAL)), NO_SIGNAL_AMPDU)

    def test_bit_5_of_a_vendor_namespace_is_no_signal(self):
        self.assertEqual(judge(header(VENDOR_NS | EXT, SIGNAL)), NO_SIGNAL_UNKNOWN)
        # and back into the radiotap namespace behind the vendor's
        self.assertEqual(judge(header(VENDOR_NS | EXT, RADIOTAP_NS | EXT, SIGNAL)), NO_SIGNAL_NONE)

    def test_the_ampdu_status_counts_only_in_the_first_word(self):
        self.assertEqual(judge(header(RADIOTAP_NS | EXT, AMPDU)), NO_SIGNAL_UNKNOWN)

    def test_headers_that_cannot_be_judged(self):
        good = header(AMPDU)
        self.assertEqual(judge(good, cap=len(good) - 1), NO_SIGNAL_NONE)                 # not all stored
        self.assertEqual(judge(good, wire=len(good) - 1), NO_SIGNAL_NONE)                # longer than the frame
        self.assertEqual(judge(b'\x01' + good[1:]), NO_SIGNAL_NONE)                       # version
        self.assertEqual(judge(struct.pack('<BBHI', 0, 0, 7, AMPDU) + bytes(8)), NO_SIGNAL_NONE)   # it_len < 8
        self.assertEqual(judge(good[:7]), NO_SIGNAL_NONE)                                 # under 8 bytes
        self.assertEqual(judge(header(AMPDU | EXT, pad=0)), NO_SIGNAL_NONE)               # chain leaves it
        self.assertEqual(judge(header(*([EXT] * 16 + [0]))), NO_SIGNAL_NONE)             # past 16 words
        self.assertEqual(judge(header(*([EXT] * 15 + [0]))), NO_SIGNAL_UNKNOWN)          # 16 words: judged

    def test_an_offset_into_a_larger_buffer(self):
        data = bytes(5) + header(AMPDU)
        self.assertEqual(_py.no_signal(data, 5, len(data) - 5, len(data)), NO_SIGNAL_AMPDU)


if __name__ == '__main__':
    unittest.main()
