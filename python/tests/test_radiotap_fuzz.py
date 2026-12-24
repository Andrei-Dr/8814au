# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Mutated radiotap headers through every reader: they must agree on the values, on accept or refuse, and on
the reason.

Two comparisons, each for a different kind of mistake:
- the rule against the second, independent reader of rtap_ref.py: mistakes in the rule itself (a bound, an
  alignment, the order of the checks, the meaning of a value);
- parse_rx with a warm memo against the uncached rule: keying mistakes (which bytes name a layout, when a
  remembered layout may serve). These two share the rule, so only a warm memo and mutations that keep the
  first 8 bytes can tell them apart; the test counts both outcomes so that it cannot pass by never hitting.

Seeded and repeatable. RTL8814AU_FUZZ_N sets the number of mutated headers (default 100000),
RTL8814AU_FUZZ_SEED the seed. rtap_corpus.txt holds headers that once made two readers differ; they are
replayed first.
"""
import os
import random
import struct
import unittest

import rtap_oracle
import rtap_ref
from rtap_vendor_vectors import OUR_BLOCK, OUR_HEADER, OURS, OURS_WITH_CHAINS, STRANGER, STRANGER_WITH_FIELDS, STRANGER_WITHOUT_WORD
from rtl8814au import radiotap

N = int(os.environ.get('RTL8814AU_FUZZ_N', '100000'))
SEED = int(os.environ.get('RTL8814AU_FUZZ_SEED', '8814'))
CORPUS = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'rtap_corpus.txt')
REASONS = ('short', 'version', 'length', 'truncated', 'presence', 'vendor_namespace', 'ext_without_namespace',
           'unknown_field', 'field_past_header', 'length_mismatch')
MORE = (1 << 31) | (1 << 29)
VENDOR = (1 << 30) | (1 << 31)


def hdr(words, body=b''):
    prefix = b''.join(struct.pack('<I', w) for w in words)
    return struct.pack('<BBH', 0, 0, 4 + len(prefix) + len(body)) + prefix + body


# shapes the driver never emits, so that mutations start from them too
HAND = (
    hdr([1 << 1], b'\x10'),
    hdr([(1 << 0) | (1 << 1) | (1 << 3)], bytes(range(8)) + b'\x10\x00\x3c\x14\x40\x01'),
    hdr([(1 << 1) | (1 << 4) | (1 << 7) | (1 << 11) | (1 << 18)], b'\x10\x00\xaa\xaa\xbb\xbb\x02\x00' + bytes(8)),
    hdr([(1 << 1) | MORE, 1 << 5], b'\x10\xc4'),
    hdr([(1 << 1) | MORE, (1 << 6) | MORE, (1 << 5) | (1 << 11)], b'\x10\xa0\xc4\x07'),
    hdr([1 << 19], b'\x07\x05\x0f'),
    hdr([1 << 21], b'\x44\x00\x04\x04\x93\x00\x00\x00\x00\x00\x00\x00'),
    hdr([MORE] * 15 + [0]),
    hdr([(1 << 2) | (1 << 5) | (1 << 14) | (1 << 20)], b'\x6c\xc4\x02\x00' + bytes(8)),
    # vendor namespaces: ours (with and without per-chain words), a stranger's, two in a row with the second's
    # header aligned behind the first's odd length, the radiotap namespace again behind one, a vendor's own
    # second word, and the empty block
    OURS,
    OURS_WITH_CHAINS,
    STRANGER,
    STRANGER_WITH_FIELDS,
    STRANGER_WITHOUT_WORD,
    hdr([(1 << 1) | VENDOR, 1 | VENDOR, 1], b'\x10\x00\x11\x22\x33\x07\x03\x00\xaa\xbb\xcc\x00' + OUR_HEADER + OUR_BLOCK),
    hdr([(1 << 1) | VENDOR, 1 | MORE, (1 << 5) | (1 << 11)], b'\x10\x00\x11\x22\x33\x07\x02\x00\xaa\xbb\xc4\x07'),
    hdr([(1 << 1) | VENDOR, 1 | (1 << 31), 1 << 1], b'\x10\x00\x11\x22\x33\x07\x01\x00\xaa'),
    hdr([(1 << 1) | VENDOR, 1], b'\x10\x00\x11\x22\x33\x07\x00\x00'),
)


def corpus():
    out = []
    with open(CORPUS) as f:
        for line in f:
            line = line.split('#')[0].strip()
            if line:
                out.append(bytes.fromhex(line))
    return out


def seeds():
    out = list(HAND) + corpus()
    try:
        vectors = rtap_oracle.vectors()
    except unittest.SkipTest:
        return out
    seen = set()
    for header, _ in vectors:
        if header[:8] not in seen:              # one header per layout of the driver
            seen.add(header[:8])
            out.append(header)
    return out


def mutate(rng, header, keep_key=False):
    """One to three changes. keep_key leaves the first 8 bytes alone (the memo's key)."""
    b = bytearray(header)
    low = 8 if keep_key else 0
    for _ in range(rng.choice((1, 1, 1, 2, 3))):
        kind = rng.randrange(9)
        if kind == 0 and len(b) > low:                          # flip one bit
            b[rng.randrange(low, len(b))] ^= 1 << rng.randrange(8)
        elif kind == 1 and len(b) > low:                        # replace one byte
            b[rng.randrange(low, len(b))] = rng.randrange(256)
        elif kind == 2 and len(b) >= 4 and not keep_key:        # move it_len
            it_len = struct.unpack_from('<H', b, 2)[0] + rng.choice((-9, -4, -2, -1, 1, 2, 3, 4, 8, 12))
            struct.pack_into('<H', b, 2, it_len & 0xffff)
        elif kind == 3:                                         # cut the buffer
            del b[rng.randrange(len(b) + 1):]
        elif kind == 4:                                         # bytes behind the header
            b += bytes(rng.randrange(256) for _ in range(rng.randrange(1, 13)))
        elif kind == 5 and len(b) >= 12:                        # flip a bit of some presence word
            first = 2 if keep_key else 1
            if len(b) >= 4 * first + 4:
                at = 4 * rng.randrange(first, min(len(b) // 4, 6))
                b[at + rng.randrange(4)] ^= 1 << rng.randrange(8)
        elif kind == 6 and len(b) >= 8:                         # insert bytes into the body
            n = rng.randrange(1, 5)
            at = rng.randrange(8, len(b) + 1)
            b[at:at] = bytes(rng.randrange(256) for _ in range(n))
            if not keep_key and rng.random() < 0.7:
                struct.pack_into('<H', b, 2, (struct.unpack_from('<H', b, 2)[0] + n) & 0xffff)
        elif kind == 7 and len(b) > 9:                          # take bytes out of the body
            n = min(rng.randrange(1, 5), len(b) - 8)
            at = rng.randrange(8, len(b) - n + 1)
            del b[at:at + n]
            if not keep_key and rng.random() < 0.7:
                struct.pack_into('<H', b, 2, (struct.unpack_from('<H', b, 2)[0] - n) & 0xffff)
        elif kind == 8 and len(b) >= 8 and not keep_key:        # announce exactly what is there
            struct.pack_into('<H', b, 2, len(b) & 0xffff)
    return bytes(b)


def by_rule(parse, buf, off=0):
    try:
        rtap = parse(buf, off)
    except radiotap.RadiotapError as e:
        return ('refused', e.reason)
    return ('read', rtap.to_dict(), rtap.undecoded)


def by_second_reader(buf, off=0):
    try:
        values, stepped = rtap_ref.walk(buf, off)
    except rtap_ref.Refused as e:
        return ('refused', e.reason)
    return ('read', values, stepped)


def remembered(layout):
    return any(layout is kept for kept in radiotap._MEMO.values())


class Fuzz(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.seeds = seeds()

    def setUp(self):
        radiotap._MEMO.clear()

    def tearDown(self):
        radiotap._MEMO.clear()

    def agree(self, header, off=0):
        """Rule, second reader and memo on one buffer; returns the rule's outcome."""
        rule = by_rule(radiotap._parse_uncached, header, off)
        second = by_second_reader(header, off)
        if rule != second:
            self.fail('the rule and the second reader differ on %s at %d\n rule   %r\n second %r'
                      % (header.hex(), off, rule, second))
        memo = by_rule(radiotap.parse_rx, header, off)
        if memo != rule:
            self.fail('parse_rx and the uncached rule differ on %s at %d\n parse_rx %r\n rule     %r'
                      % (header.hex(), off, memo, rule))
        return rule

    def test_the_corpus_and_the_seeds(self):
        self.assertGreaterEqual(len(self.seeds), len(HAND))
        for header in self.seeds:
            self.agree(header)

    def test_the_rule_and_the_second_reader_agree(self):
        rng = random.Random(SEED)
        outcomes = dict.fromkeys(REASONS + ('read',), 0)
        for i in range(N):
            m = mutate(rng, rng.choice(self.seeds))
            rule = by_rule(radiotap._parse_uncached, m)
            second = by_second_reader(m)
            if rule != second:
                self.fail('mutation %d (seed %d): the rule and the second reader differ on %s\n rule   %r\n second %r'
                          % (i, SEED, m.hex(), rule, second))
            if rule[0] == 'refused':
                outcomes[rule[1]] += 1
                continue
            outcomes['read'] += 1
            values = rule[1]
            # nothing is read behind it_len: the same header with nothing behind it reads the same
            exact = m[:values['it_len']]
            rtap = radiotap._parse_uncached(exact)
            self.assertEqual(rtap.to_dict(), values, m.hex())
            for key in radiotap.KEYS:
                if rtap[key] != values[key]:
                    self.fail('mutation %d: key %s alone reads %r, the dict has %r, header %s'
                              % (i, key, rtap[key], values[key], m.hex()))
            if i % 16 == 0:                     # and at an offset inside a larger buffer
                off = rng.randrange(1, 9)
                buf = bytes(rng.randrange(256) for _ in range(off)) + m
                self.assertEqual(by_rule(radiotap._parse_uncached, buf, off), rule, m.hex())
                self.assertEqual(by_second_reader(buf, off), rule, m.hex())
        # the run must have exercised every outcome, or it proved less than it says
        self.assertEqual([name for name, n in outcomes.items() if n == 0], [], outcomes)
        self.assertGreater(outcomes['read'], N // 20, outcomes)

    def test_a_warm_memo_and_the_rule_agree(self):
        rng = random.Random(SEED + 1)
        served = declined = fresh = 0
        for start in range(0, N, 1000):
            radiotap._MEMO.clear()
            for header in self.seeds:               # warm: every seed shape is remembered
                radiotap.parse_rx(header)
            self.assertLessEqual(len(self.seeds), radiotap.MEMO_CAP)
            for i in range(start, min(start + 1000, N)):
                m = mutate(rng, rng.choice(self.seeds), keep_key=i % 2 == 0)
                known = len(m) >= 8 and struct.unpack_from('<Q', m)[0] in radiotap._MEMO
                try:
                    rtap = radiotap.parse_rx(m)
                    memo = ('read', rtap.to_dict(), rtap.undecoded)
                except radiotap.RadiotapError as e:
                    rtap, memo = None, ('refused', e.reason)
                rule = by_rule(radiotap._parse_uncached, m)
                if memo != rule:
                    self.fail('mutation %d (seed %d): parse_rx and the uncached rule differ on %s\n parse_rx %r\n rule     %r'
                              % (i, SEED + 1, m.hex(), memo, rule))
                if not known:
                    fresh += 1
                elif rtap is not None and remembered(rtap._layout):
                    served += 1
                else:
                    declined += 1
        # all three paths ran: a remembered layout served, one was found and not used, and the rule ran fresh
        self.assertGreater(served, N // 10, (served, declined, fresh))
        self.assertGreater(declined, N // 100, (served, declined, fresh))
        self.assertGreater(fresh, N // 100, (served, declined, fresh))


if __name__ == '__main__':
    unittest.main()
