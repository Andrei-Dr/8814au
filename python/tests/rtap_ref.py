# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""A second radiotap reader, for the tests only: a plain walk of one header, values read as it goes.

It is written from the radiotap field definitions and from the list of refusals the SDK documents, not from
rtl8814au.radiotap, and shares nothing with it: its own field table, its own byte reads, its own meaning of
each value. The driver's builder can only say what VALID headers must read; this walker is the second opinion
on everything else, most of all on which headers are refused and why. It is never shipped.

walk(buf, off) returns (the 17 Rtap keys as a dict, the stepped-over fields as (word, bit)) or raises Refused.
"""

KEYS = ('it_len', 'flags', 'fcs_included', 'fcs_ok', 'wep', 'frag', 'freq', 'band', 'modulation', 'rate_kbps',
        'mcs', 'vht', 'signal_dbm', 'antenna', 'chains', 'ampdu_ref', 'rx_flags')

# field number: (bytes, alignment), radiotap fields 0 to 21
SIZES = {0: (8, 8), 1: (1, 1), 2: (1, 1), 3: (4, 2), 4: (2, 2), 5: (1, 1), 6: (1, 1), 7: (2, 2), 8: (2, 2),
         9: (2, 2), 10: (1, 1), 11: (1, 1), 12: (1, 1), 13: (1, 1), 14: (2, 2), 15: (2, 2), 16: (1, 1), 17: (1, 1),
         18: (8, 4), 19: (3, 1), 20: (8, 4), 21: (12, 2)}
MAX_WORDS = 16


class Refused(Exception):
    def __init__(self, reason):
        Exception.__init__(self, reason)
        self.reason = reason


def _le(raw):
    return int.from_bytes(raw, 'little')


def _signed(byte):
    return byte - 256 if byte >= 128 else byte


def _flags(raw, out):
    value = raw[0]
    out['flags'] = value
    out['fcs_included'] = value & 0x10 != 0
    out['fcs_ok'] = value & 0x40 == 0
    out['wep'] = value & 0x04 != 0
    out['frag'] = value & 0x08 != 0


def _rate(raw, out):
    out['rate_kbps'] = raw[0] * 500


def _channel(raw, out):
    out['freq'] = _le(raw[0:2])
    flags = _le(raw[2:4])
    two, five = flags & 0x0080 != 0, flags & 0x0100 != 0
    out['band'] = '2ghz' if two and not five else '5ghz' if five and not two else None
    kinds = [name for mask, name in ((0x0020, 'cck'), (0x0040, 'ofdm'), (0x0400, 'dyn')) if flags & mask]
    out['modulation'] = kinds[0] if len(kinds) == 1 else None


def _signal(raw, out):
    out['signal_dbm'] = _signed(raw[0])


def _antenna(raw, out):
    out['antenna'] = raw[0]


def _rx_flags(raw, out):
    out['rx_flags'] = _le(raw)


def _mcs(raw, out):
    known, flags, index = raw[0], raw[1], raw[2]
    if known & 0x02 == 0:
        return
    bw = None
    if known & 0x01:
        bw = 40 if flags & 0x03 == 1 else 20
    sgi = None
    if known & 0x04:
        sgi = flags & 0x04 != 0
    out['mcs'] = {'index': index, 'bw': bw, 'sgi': sgi}


def _ampdu(raw, out):
    out['ampdu_ref'] = _le(raw[0:4])


def _vht(raw, out):
    known, flags, code, user0 = _le(raw[0:2]), raw[2], raw[3], raw[4]
    if user0 % 16 == 0:
        return
    bw = None
    if known & 0x0040:
        bw = {0: 20, 1: 40, 4: 80, 11: 160}.get(code)
    sgi = None
    if known & 0x0004:
        sgi = flags & 0x04 != 0
    out['vht'] = {'mcs': user0 // 16, 'nss': user0 % 16, 'bw': bw, 'sgi': sgi}


FIRST_WORD = {1: _flags, 2: _rate, 3: _channel, 5: _signal, 11: _antenna, 14: _rx_flags, 19: _mcs, 20: _ampdu,
              21: _vht}


def walk(buf, off=0):
    data = bytes(buf[off:])
    if len(data) < 8:
        raise Refused('short')
    if data[0] != 0:
        raise Refused('version')
    it_len = _le(data[2:4])
    if it_len < 8:
        raise Refused('length')
    if it_len > len(data):
        raise Refused('truncated')

    words = []
    pos = 4
    more = True
    while more:
        if len(words) >= MAX_WORDS or pos + 4 > it_len:
            raise Refused('presence')
        word = _le(data[pos:pos + 4])
        pos += 4
        if word >> 30 & 1:
            raise Refused('vendor_namespace')
        more = word >> 31 == 1
        if more and not word >> 29 & 1:
            raise Refused('ext_without_namespace')
        words.append(word)

    out = dict.fromkeys(KEYS)
    out['it_len'] = it_len
    chains, stepped = [], []
    for number, word in enumerate(words):
        present = [bit for bit in range(29) if word >> bit & 1]
        is_chain = number > 0 and present == [5, 11]
        chain = {}
        for bit in present:
            if bit not in SIZES:
                raise Refused('unknown_field')
            size, align = SIZES[bit]
            while pos % align:
                pos += 1
            if pos + size > it_len:
                raise Refused('field_past_header')
            raw = data[pos:pos + size]
            pos += size
            if number == 0 and bit in FIRST_WORD:
                FIRST_WORD[bit](raw, out)
            elif is_chain and bit == 5:
                chain['signal_dbm'] = _signed(raw[0])
            elif is_chain:
                chain['antenna'] = raw[0]
            else:
                stepped.append((number, bit))
        if is_chain:
            chains.append(chain)
    if pos != it_len:
        raise Refused('length_mismatch')
    if chains:
        out['chains'] = chains
    return out, tuple(stepped)
