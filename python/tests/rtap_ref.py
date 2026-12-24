# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""A second radiotap reader, for the tests only: a plain walk of one header, values read as it goes.

It is written from the radiotap field definitions and from the list of refusals the SDK documents, not from
rtl8814au.radiotap, and shares nothing with it: its own field table, its own byte reads, its own meaning of
each value. The driver's builder can only say what VALID headers must read; this walker is the second opinion
on everything else, most of all on which headers are refused and why. It is never shipped.

walk(buf, off) returns (the 19 Rtap keys as a dict, the stepped-over fields as (word, bit)) or raises Refused.

A vendor namespace is walked as radiotap defines it: the bit in a presence word says that the next word is the
vendor's; the namespace header (OUI, sub-namespace, skip length) lies where the fields of the word with that bit
end, aligned to 2, and the skip length bytes behind it are all the vendor's fields, whatever its words say.
Whose block it is comes from api/radiotap.json (rx.vendor); the block's members are written out here from the
driver's header comment.
"""
from rtl8814au import manifest

KEYS = ('it_len', 'flags', 'fcs_included', 'fcs_ok', 'wep', 'frag', 'freq', 'band', 'modulation', 'rate_kbps',
        'mcs', 'vht', 'signal_dbm', 'antenna', 'chains', 'ampdu_ref', 'rx_flags', 'vendor', 'quality')

# field number: (bytes, alignment), radiotap fields 0 to 21
SIZES = {0: (8, 8), 1: (1, 1), 2: (1, 1), 3: (4, 2), 4: (2, 2), 5: (1, 1), 6: (1, 1), 7: (2, 2), 8: (2, 2),
         9: (2, 2), 10: (1, 1), 11: (1, 1), 12: (1, 1), 13: (1, 1), 14: (2, 2), 15: (2, 2), 16: (1, 1), 17: (1, 1),
         18: (8, 4), 19: (3, 1), 20: (8, 4), 21: (12, 2)}
MAX_WORDS = 16
RAW_BYTES = 64                  # of a vendor block that is not decoded, as many are reported
# our block: key, offset, count, the valid-bit group of api/radiotap.json, the unit of one step
QUALITY = (('snr_db', 2, 4, 'snr', 0.5), ('evm_db', 6, 4, 'evm', 0.5), ('sig_evm_db', 10, 1, 'sig_evm', 0.5),
           ('cfo_short_khz', 11, 2, 'cfo_short', 312.5 / 128), ('cfo_tail_khz', 13, 2, 'cfo_tail', 312.5 / 128))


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


def _quality(raw, bits):
    valid = _le(raw[0:2])
    out = {'valid': valid}
    for name, start, count, group, unit in QUALITY:
        values = [_signed(raw[start + i]) * unit if valid >> (bits[group] + i) & 1 else None for i in range(count)]
        out[name] = values[0] if count == 1 else values
    return out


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

    words, space = [], []
    pos = 4
    more, current, vendors = True, 'radiotap', 0
    while more:
        if len(words) >= MAX_WORDS or pos + 4 > it_len:
            raise Refused('presence')
        word = _le(data[pos:pos + 4])
        pos += 4
        words.append(word)
        space.append(current)
        more = word >> 31 == 1
        if word >> 30 & 1:
            if word >> 29 & 1:
                raise Refused('vendor_namespace')
            vendors += 1
            current = vendors
        elif more and word >> 29 & 1:
            current = 'radiotap'
        elif more and current == 'radiotap':
            raise Refused('ext_without_namespace')

    out = dict.fromkeys(KEYS)
    out['it_len'] = it_len
    chains, stepped, strangers = [], [], []
    facts = manifest.load().radiotap['rx']['vendor']
    for number, word in enumerate(words):
        present = [bit for bit in range(29) if word >> bit & 1] if space[number] == 'radiotap' else []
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
        if word >> 30 & 1:
            pos += pos % 2
            if pos + 6 > it_len:
                raise Refused('vendor_namespace')
            oui = ':'.join('%02x' % byte for byte in data[pos:pos + 3])
            sub_namespace, skip = data[pos + 3], _le(data[pos + 4:pos + 6])
            pos += 6
            if pos + skip > it_len:
                raise Refused('vendor_namespace')
            block = data[pos:pos + skip]
            pos += skip
            ours = (facts is not None and oui == facts['oui'] and sub_namespace == facts['sub_namespace']
                    and number + 1 < len(words) and words[number + 1] >> facts['field'] & 1
                    and out['quality'] is None)
            if ours:
                if skip < facts['len']:
                    raise Refused('vendor_namespace')
                out['quality'] = _quality(block, facts['valid_bits'])
            else:
                strangers.append({'oui': oui, 'sub_namespace': sub_namespace, 'length': skip,
                                  'raw': block[:RAW_BYTES].hex(), 'truncated': skip > RAW_BYTES})
    if pos != it_len:
        raise Refused('length_mismatch')
    if chains:
        out['chains'] = chains
    if strangers:
        out['vendor'] = strangers
    return out, tuple(stepped)
