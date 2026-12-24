# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Radiotap headers of received frames: one rule, and values read only when asked for.

The driver parses a frame once (its RX descriptor and PHY status) and writes the result in front of the frame
as a radiotap header. This module reads that result; it computes no value again. Where each value lies
follows from the header's presence words by the radiotap rule, and that rule lives here once (_plan). It
reads no value: its outcome is a layout, the offsets of the fields of one header shape.

    rtap = radiotap.parse_rx(frame_bytes)     # finds the layout; decodes nothing yet
    rtap['signal_dbm'], rtap['freq']          # each key is read at its offset when asked for
    rtap.to_dict()                            # all keys at once: the catalog's Rtap

The keys are the catalog's (api/openrpc.json, schema Rtap); a key whose field the header did not carry is
None, never 0. A header the rule cannot follow raises RadiotapError with one of a closed list of reasons and
is never read by guesswork. Limits: no field above VHT (21), no bytes behind the last field.

A vendor namespace is followed as radiotap defines it and is no reason to refuse a header. The presence word
with bit 30 says that the next word is the vendor's; the six-byte namespace header (OUI, sub-namespace, skip
length) lies where the fields of that word end, aligned to 2, and the skip length bytes behind it are all the
vendor's fields, whatever its words say; the radiotap namespace goes on behind them. What the header says in
a block is read lazily, like every key:

    rtap['quality']     the driver's own block (the OUI and sub-namespace of api/radiotap.json rx.vendor),
                        decoded: the values the PHY measured, each None where its valid bit is clear
    rtap['vendor']      every other block as OUI, sub-namespace, length and its first bytes as hex
"""
import functools
import struct
from collections.abc import Mapping
from operator import itemgetter

from . import manifest

__all__ = ['KEYS', 'SOURCE', 'DECODED', 'RadiotapError', 'RadiotapRx', 'parse_rx', 'length']

KEYS = ('it_len', 'flags', 'fcs_included', 'fcs_ok', 'wep', 'frag', 'freq', 'band', 'modulation', 'rate_kbps',
        'mcs', 'vht', 'signal_dbm', 'antenna', 'chains', 'ampdu_ref', 'rx_flags', 'vendor', 'quality')

# key -> the radiotap field it is read from (the catalog's x-rtap says the same)
SOURCE = {'it_len': 'header', 'flags': 'flags', 'fcs_included': 'flags', 'fcs_ok': 'flags', 'wep': 'flags',
          'frag': 'flags', 'freq': 'channel', 'band': 'channel', 'modulation': 'channel', 'rate_kbps': 'rate',
          'mcs': 'mcs', 'vht': 'vht', 'signal_dbm': 'dbm_antsignal', 'antenna': 'antenna', 'chains': 'per_chain',
          'ampdu_ref': 'ampdu_status', 'rx_flags': 'rx_flags', 'vendor': 'vendor_namespace',
          'quality': 'vendor_namespace'}

# presence bit -> name, for the fields that are decoded (the ones the driver writes: api/radiotap.json)
DECODED = {1: 'flags', 2: 'rate', 3: 'channel', 5: 'dbm_antsignal', 11: 'antenna', 14: 'rx_flags', 19: 'mcs',
           20: 'ampdu_status', 21: 'vht'}

# Radiotap fields 0..21 as (size, alignment): TSFT, flags, rate, channel, FHSS, dBm antenna signal, dBm antenna
# noise, lock quality, TX attenuation, dB TX attenuation, dBm TX power, antenna, dB antenna signal, dB antenna
# noise, RX flags, TX flags, RTS retries, data retries, XChannel, MCS, A-MPDU status, VHT.
_FIELDS = ((8, 8), (1, 1), (1, 1), (4, 2), (2, 2), (1, 1), (1, 1), (2, 2), (2, 2), (2, 2), (1, 1), (1, 1),
           (1, 1), (1, 1), (2, 2), (2, 2), (1, 1), (1, 1), (8, 4), (3, 1), (8, 4), (12, 2))
_EXT, _VENDOR, _NAMESPACE = 0x80000000, 0x40000000, 0x20000000
_FIELD_BITS = 0x1fffffff
_MAX_WORDS = 16
_RAW_BYTES = 64                         # of a vendor block this module does not decode, as many are reported

# The driver's quality block (include/rtw_rx_radiotap.h: the layout comment above RTW_RX_RTAP_OUI_0, the writes in
# rtw_rx_rtap_build()): valid mask, snr[4], evm[4], sig_evm, cfo_short[2], cfo_tail[2] and a spare byte. The OUI,
# the sub-namespace, the field number, the length and the valid bit of each group are api/radiotap.json's
# rx.vendor, read where a block is met; only the order of the members is written here. Steps: 0.5 dB, and
# 312.5 kHz / 128 for the offsets.
_QUALITY = struct.Struct('<H4b4bb2b2b')
_QUALITY_GROUPS = (('snr_db', 1, 4, 'snr', 0.5), ('evm_db', 5, 4, 'evm', 0.5), ('sig_evm_db', 9, 1, 'sig_evm', 0.5),
                   ('cfo_short_khz', 10, 2, 'cfo_short', 312.5 / 128), ('cfo_tail_khz', 12, 2, 'cfo_tail', 312.5 / 128))

# The raw record: one slot per value taken from a header, None when its field is absent. Per-chain values
# follow the fixed slots as (signal, antenna) pairs.
(_FLAGS, _RATE, _FREQ, _CHAN, _SIGNAL, _ANTENNA, _RX_FLAGS, _MCS_KNOWN, _MCS_FLAGS, _MCS_INDEX, _AMPDU_REF,
 _VHT_KNOWN, _VHT_FLAGS, _VHT_BW, _VHT_USER0) = range(15)
_FIXED = 15

# decoded field (presence bit) -> its raw values as (slot, offset inside the field, struct code)
_RAW = {
    1: ((_FLAGS, 0, 'B'),),
    2: ((_RATE, 0, 'B'),),
    3: ((_FREQ, 0, 'H'), (_CHAN, 2, 'H')),
    5: ((_SIGNAL, 0, 'b'),),
    11: ((_ANTENNA, 0, 'B'),),
    14: ((_RX_FLAGS, 0, 'H'),),
    19: ((_MCS_KNOWN, 0, 'B'), (_MCS_FLAGS, 1, 'B'), (_MCS_INDEX, 2, 'B')),
    20: ((_AMPDU_REF, 0, 'I'),),
    21: ((_VHT_KNOWN, 0, 'H'), (_VHT_FLAGS, 2, 'B'), (_VHT_BW, 3, 'B'), (_VHT_USER0, 4, 'B')),
}
_SIZE = {'B': 1, 'b': 1, 'H': 2, 'I': 4}
_KIND = {'B': 0, 'b': 1, 'H': 2, 'I': 3}        # a struct code as the capture helper's apply() names it
_PACKED_HEAD, _PACKED_VALUE = struct.Struct('<HH'), struct.Struct('<BBH')
_U32 = struct.Struct('<I').unpack_from
_S8 = struct.Struct('<b').unpack_from
_NONE = (None,)


class RadiotapError(ValueError):
    """A header the rule cannot follow. reason is one of: short, version, length, truncated, presence,
    vendor_namespace, ext_without_namespace, unknown_field, field_past_header, length_mismatch. A header with a
    vendor namespace is refused as vendor_namespace only when the namespace itself cannot be followed: its bit
    together with the radiotap namespace bit, its header or its skip length not
    inside it_len, or a block of the driver's own that is shorter than its layout."""

    def __init__(self, reason, detail):
        ValueError.__init__(self, '%s: %s' % (reason, detail))
        self.reason = reason


# ---- what a raw value means: one definition each, used by the single-key readers and by to_dict() ----

def _fcs_included(flags):
    return bool(flags & 0x10)


def _fcs_ok(flags):
    return not flags & 0x40


def _wep(flags):
    return bool(flags & 0x04)


def _frag(flags):
    return bool(flags & 0x08)


_BAND = {0x0080: '2ghz', 0x0100: '5ghz'}
_MODULATION = {0x0020: 'cck', 0x0040: 'ofdm', 0x0400: 'dyn'}


def _band(chan_flags):
    return _BAND.get(chan_flags & 0x0180)


def _modulation(chan_flags):
    return _MODULATION.get(chan_flags & 0x0460)


def _rate_kbps(rate):
    return rate * 500


_MCS_BW_MHZ = (20, 40, 20, 20)          # 20, 40, 20L, 20U


def _mcs(known, flags, index):
    if not known & 0x02:                # the index itself is not known
        return None
    return {'index': index,
            'bw': _MCS_BW_MHZ[flags & 0x03] if known & 0x01 else None,
            'sgi': bool(flags & 0x04) if known & 0x04 else None}


_VHT_BW_MHZ = {0: 20, 1: 40, 4: 80, 11: 160}        # the codes without a sideband


def _vht(known, flags, bw, user0):
    nss = user0 & 0x0f
    if not nss:                         # user 0 carries no stream
        return None
    return {'mcs': user0 >> 4, 'nss': nss,
            'bw': _VHT_BW_MHZ.get(bw) if known & 0x0040 else None,
            'sgi': bool(flags & 0x04) if known & 0x0004 else None}


def _named(it_len, r):
    """A raw record as the catalog's Rtap."""
    flags, chan, rate, n = r[_FLAGS], r[_CHAN], r[_RATE], len(r)
    return {
        'it_len': it_len,
        'flags': flags,
        'fcs_included': None if flags is None else _fcs_included(flags),
        'fcs_ok': None if flags is None else _fcs_ok(flags),
        'wep': None if flags is None else _wep(flags),
        'frag': None if flags is None else _frag(flags),
        'freq': r[_FREQ],
        'band': None if chan is None else _band(chan),
        'modulation': None if chan is None else _modulation(chan),
        'rate_kbps': None if rate is None else _rate_kbps(rate),
        'mcs': None if r[_MCS_KNOWN] is None else _mcs(r[_MCS_KNOWN], r[_MCS_FLAGS], r[_MCS_INDEX]),
        'vht': None if r[_VHT_KNOWN] is None else _vht(r[_VHT_KNOWN], r[_VHT_FLAGS], r[_VHT_BW], r[_VHT_USER0]),
        'signal_dbm': r[_SIGNAL],
        'antenna': r[_ANTENNA],
        'chains': None if n == _FIXED else [{'antenna': r[i + 1], 'signal_dbm': r[i]} for i in range(_FIXED, n, 2)],
        'ampdu_ref': r[_AMPDU_REF],
        'rx_flags': r[_RX_FLAGS],
    }


# key -> (first raw slot, struct code of the raw values it needs, value function or None for the value as is)
_WIRING = (
    ('flags', _FLAGS, 'B', None),
    ('fcs_included', _FLAGS, 'B', _fcs_included),
    ('fcs_ok', _FLAGS, 'B', _fcs_ok),
    ('wep', _FLAGS, 'B', _wep),
    ('frag', _FLAGS, 'B', _frag),
    ('freq', _FREQ, 'H', None),
    ('band', _CHAN, 'H', _band),
    ('modulation', _CHAN, 'H', _modulation),
    ('rate_kbps', _RATE, 'B', _rate_kbps),
    ('mcs', _MCS_KNOWN, 'BBB', _mcs),
    ('vht', _VHT_KNOWN, 'HBBB', _vht),
    ('signal_dbm', _SIGNAL, 'b', None),
    ('antenna', _ANTENNA, 'B', None),
    ('ampdu_ref', _AMPDU_REF, 'I', None),
    ('rx_flags', _RX_FLAGS, 'H', None),
)
_UNPACK = dict((code, struct.Struct('<' + code).unpack_from) for code in set(w[2] for w in _WIRING))


def _absent(buf, off):
    return None


def _reader(at, code, fn):
    """Read one key: the raw values at `at` bytes into the header, through the key's value function."""
    if code == 'B':
        if fn is None:
            return lambda buf, off: buf[off + at]
        return lambda buf, off: fn(buf[off + at])
    unpack = _UNPACK[code]
    if fn is None:
        return lambda buf, off: unpack(buf, off + at)[0]
    return lambda buf, off: fn(*unpack(buf, off + at))


def _chain_reader(pairs):
    return lambda buf, off: [{'antenna': buf[off + ant], 'signal_dbm': _S8(buf, off + sig)[0]} for sig, ant in pairs]


# ---- whose block it is ----

class _Ours(object):
    """What api/radiotap.json says of the driver's quality block."""
    __slots__ = ('oui', 'sub_namespace', 'field', 'len', 'bits')

    def __init__(self, vendor):
        self.oui = bytes(int(part, 16) for part in vendor['oui'].split(':'))
        self.sub_namespace = vendor['sub_namespace']
        self.field = vendor['field']
        self.len = vendor['len']
        self.bits = vendor['valid_bits']


@functools.lru_cache(maxsize=1)
def _ours():
    """The driver's block as the manifest of this package says it, or None: the driver of this API does not
    write one (rx.vendor is null), or there is no manifest to say. Every block is a stranger's then."""
    try:
        vendor = manifest.load().radiotap['rx']['vendor']
    except manifest.ManifestError:
        return None
    return None if vendor is None else _Ours(vendor)


def _quality(buf, at, bits):
    """The catalog's quality of the block at buf[at:]: each value where its valid bit is set, else None."""
    values = _QUALITY.unpack_from(buf, at)
    valid = values[0]
    out = {'valid': valid}
    for key, first, count, group, step in _QUALITY_GROUPS:
        got = [values[first + i] * step if valid >> (bits[group] + i) & 1 else None for i in range(count)]
        out[key] = got[0] if count == 1 else got
    return out


def _strangers(buf, off, blocks):
    return [{'oui': '%02x:%02x:%02x' % tuple(oui), 'sub_namespace': sub_namespace, 'length': skip,
             'raw': bytes(buf[off + at:off + at + min(skip, _RAW_BYTES)]).hex(), 'truncated': skip > _RAW_BYTES}
            for oui, sub_namespace, at, skip in blocks]


# ---- the rule ----

def length(buf, off=0):
    """The length of the radiotap header at buf[off:], after the shape check: at least 8 bytes there, version 0,
    8 <= it_len <= the bytes there. Splits a frame into header and 802.11 part without decoding anything."""
    if off < 0:
        raise ValueError('off is negative')
    avail = len(buf) - off
    if avail < 8:
        raise RadiotapError('short', '%d bytes, a radiotap header has at least 8' % max(avail, 0))
    if buf[off]:
        raise RadiotapError('version', 'version %d, only 0 exists' % buf[off])
    it_len = buf[off + 2] | buf[off + 3] << 8
    if it_len < 8:
        raise RadiotapError('length', 'it_len %d is below the 8 bytes of the header itself' % it_len)
    if it_len > avail:
        raise RadiotapError('truncated', 'it_len %d, %d bytes available' % (it_len, avail))
    return it_len


def _plan(buf, off):
    """THE radiotap rule: (it_len, length of the presence prefix, [(word, bit, offset)], blocks) for the header at
    buf[off:], offsets counted from the header's start. It reads the presence words and the vendor namespace
    headers and no value. A block is (OUI, sub-namespace, header offset, data offset, skip length, ours): ours
    is True for the first block of the driver's own, whose data is then at least as long as its layout."""
    it_len = length(buf, off)
    words, space = [], []               # the presence words, and the namespace each belongs to (0: radiotap's)
    at = 4
    current, vendors = 0, 0
    while True:
        if len(words) == _MAX_WORDS or at + 4 > it_len:
            raise RadiotapError('presence', 'presence word %d does not lie inside it_len %d (at most %d words)'
                                % (len(words), it_len, _MAX_WORDS))
        word = _U32(buf, off + at)[0]
        at += 4
        words.append(word)
        space.append(current)
        if word & _VENDOR:
            if word & _NAMESPACE:
                raise RadiotapError('vendor_namespace', 'presence word %d opens a vendor namespace and the radiotap '
                                    'namespace' % (len(words) - 1))
            if not word & _EXT:
                break                   # no word of the vendor's behind it: its header and bytes are still there
            vendors += 1
            current = vendors
        elif not word & _EXT:
            break
        elif word & _NAMESPACE:
            current = 0
        elif not current:
            raise RadiotapError('ext_without_namespace',
                                'presence word %d continues without restarting the field numbers' % (len(words) - 1))
    prefix = at
    items, blocks = [], []
    ours = _ours() if any(word & _VENDOR for word in words) else None
    have_ours = False
    for w, word in enumerate(words):
        bits = word & _FIELD_BITS if not space[w] else 0     # a vendor's bits are its own: its skip length covers them
        while bits:
            low = bits & -bits
            bits ^= low
            bit = low.bit_length() - 1
            if bit >= len(_FIELDS):
                raise RadiotapError('unknown_field', 'field %d in presence word %d has no known size' % (bit, w))
            size, align = _FIELDS[bit]
            at = (at + align - 1) & -align
            if at + size > it_len:
                raise RadiotapError('field_past_header', 'field %d of presence word %d ends at %d, it_len is %d'
                                    % (bit, w, at + size, it_len))
            items.append((w, bit, at))
            at += size
        if word & _VENDOR:                  # where this word's fields end: the header of the namespace it opens
            at = (at + 1) & -2
            if at + 6 > it_len:
                raise RadiotapError('vendor_namespace', 'the header of the vendor namespace of presence word %d '
                                    'ends at %d, it_len is %d' % (w + 1, at + 6, it_len))
            skip = buf[off + at + 4] | buf[off + at + 5] << 8
            oui, sub_namespace, data = bytes(buf[off + at:off + at + 3]), buf[off + at + 3], at + 6
            if data + skip > it_len:
                raise RadiotapError('vendor_namespace', 'the vendor namespace of presence word %d has %d bytes '
                                    'behind its header at %d, it_len is %d' % (w + 1, skip, data, it_len))
            first = words[w + 1] if w + 1 < len(words) else 0       # the vendor's first word, if it has one
            mine = (ours is not None and not have_ours and oui == ours.oui and sub_namespace == ours.sub_namespace
                    and first >> ours.field & 1)
            if mine and skip < ours.len:
                raise RadiotapError('vendor_namespace', 'the block of the vendor namespace of presence word %d has '
                                    '%d bytes, its layout has %d' % (w + 1, skip, ours.len))
            have_ours = have_ours or bool(mine)
            blocks.append((oui, sub_namespace, at, data, skip, bool(mine)))
            at = data + skip
    if at != it_len:
        raise RadiotapError('length_mismatch', 'the fields end at %d, it_len is %d' % (at, it_len))
    return it_len, prefix, items, blocks


class _Layout(object):
    """One header shape, compiled from the rule once: where each raw value lies.

    table is the whole truth, a flat tuple of (slot, offset, struct code) in offset order. The single-key
    readers and the one-call unpack of the raw record are both made from it, and so is packed: the same
    table as bytes, for an applier that is not Python (the capture engine's C helper reads the raw record
    from it; it gets the offsets from here and has no rule of its own).
    """
    __slots__ = ('it_len', 'prefix', 'tail', 'vendor_headers', 'has_vendor', 'undecoded', 'table', 'packed',
                 'readers', '_unpack', '_pick')

    def __init__(self, buf, off):
        it_len, prefix, items, blocks = _plan(buf, off)
        by_word = {}
        for w, bit, at in items:
            by_word.setdefault(w, []).append((bit, at))
        table, undecoded, chains = [], [], []
        for w in sorted(by_word):
            fields = by_word[w]
            if w == 0:
                for bit, at in fields:
                    if bit in _RAW:
                        table.extend((slot, at + rel, code) for slot, rel, code in _RAW[bit])
                    else:
                        undecoded.append((0, bit))
            elif [bit for bit, _ in fields] == [5, 11]:
                # a later word with exactly signal and antenna: one chain
                slot = _FIXED + 2 * len(chains)
                table.append((slot, fields[0][1], 'b'))
                table.append((slot + 1, fields[1][1], 'B'))
                chains.append((fields[0][1], fields[1][1]))
            else:
                undecoded.extend((w, bit) for bit, _ in fields)
        self.it_len = it_len
        self.prefix = prefix
        self.tail = bytes(buf[off + 8:off + prefix]) if prefix > 8 else None
        # the namespace headers lie in the body, not behind the presence words: a layout serves a header only if
        # they are the same bytes (OUI and sub-namespace say whose block it is, the skip length where it ends)
        self.vendor_headers = tuple((hat, bytes(buf[off + hat:off + hat + 6])) for _, _, hat, _, _, _ in blocks)
        self.has_vendor = bool(blocks)
        self.undecoded = tuple(undecoded)
        self.table = tuple(table)
        # the slots of the record, then per value its slot, its kind and its offset
        self.packed = _PACKED_HEAD.pack(_FIXED + 2 * len(chains), 0) + b''.join(
            [_PACKED_VALUE.pack(slot, _KIND[code], at) for slot, at, code in table])

        # the raw record in one unpack: pad bytes between the values, then every slot picked (None if absent)
        fmt, pos = ['<'], prefix
        for _, at, code in table:
            if at > pos:
                fmt.append('%dx' % (at - pos))
            fmt.append(code)
            pos = at + _SIZE[code]
        self._unpack = struct.Struct(''.join(fmt)).unpack_from
        position = dict((slot, i) for i, (slot, _, _) in enumerate(table))
        self._pick = itemgetter(*[position.get(slot, len(table)) for slot in range(_FIXED + 2 * len(chains))])

        where = dict((slot, at) for slot, at, _ in table)
        readers = {'it_len': lambda buf, off: it_len}
        for key, slot, code, fn in _WIRING:
            readers[key] = _reader(where[slot], code, fn) if slot in where else _absent
        readers['chains'] = _chain_reader(tuple(chains)) if chains else _absent
        mine = [data for _, _, _, data, _, ours in blocks if ours]
        strangers = tuple((oui, sub_namespace, data, skip) for oui, sub_namespace, _, data, skip, ours in blocks
                          if not ours)
        if mine:
            bits = _ours().bits
            readers['quality'] = lambda buf, off: _quality(buf, off + mine[0], bits)
        else:
            readers['quality'] = _absent
        readers['vendor'] = (lambda buf, off: _strangers(buf, off, strangers)) if strangers else _absent
        self.readers = readers

    def record(self, buf, off):
        return self._pick(self._unpack(buf, off + self.prefix) + _NONE)


class RadiotapRx(Mapping):
    """The radiotap fields of one received frame, as a read-only mapping with the catalog's keys.

    A key is decoded when it is read. to_dict() reads all of them at once and is the cheaper way to get every
    key. undecoded lists the fields the header carries that this module steps over, as (presence word, bit).
    The mapping reads from the buffer it was made over, so that buffer must stay as it is.

    _apply, when set, is a function that reads the raw record in the place of the layout's own unpack:
    apply(layout.packed, buf, off, bytes of the header) -> the record. The capture engine sets it on the
    frames its C helper serves. What the values mean is named here either way.
    """
    __slots__ = ('_layout', '_buf', '_off', '_apply')

    def __init__(self, layout, buf, off):
        self._layout = layout
        self._buf = buf
        self._off = off
        self._apply = None

    def __getitem__(self, key):
        return self._layout.readers[key](self._buf, self._off)

    def __iter__(self):
        return iter(KEYS)

    def __len__(self):
        return len(KEYS)

    def to_dict(self):
        layout, apply = self._layout, self._apply
        record = (layout.record(self._buf, self._off) if apply is None else
                  apply(layout.packed, self._buf, self._off, layout.it_len))
        doc = _named(layout.it_len, record)
        # the vendor namespaces are read from the buffer in either case: they are no slot of the raw record
        doc['vendor'] = layout.readers['vendor'](self._buf, self._off) if layout.has_vendor else None
        doc['quality'] = layout.readers['quality'](self._buf, self._off) if layout.has_vendor else None
        return doc

    @property
    def it_len(self):
        return self._layout.it_len

    @property
    def undecoded(self):
        return self._layout.undecoded

    def __repr__(self):
        return 'RadiotapRx(%r)' % (self.to_dict(),)


def _parse_uncached(buf, off=0):
    """The rule applied to this one header, nothing remembered."""
    return RadiotapRx(_Layout(buf, off), buf, off)


# The driver writes its layout decision into every frame: a header's first 8 bytes (version, pad, it_len and the
# first presence word) name its shape, and this driver has 80 shapes. So the rule runs once per shape and its
# layout is remembered under those 8 bytes. A remembered layout serves a header only if it is exact for it:
# the buffer holds all of it_len, any further presence words are the same, and so are the headers of its
# vendor namespaces (they lie in the body; they say whose block it is and where it ends). Anything else is decoded by the
# rule itself, so the outcome is always the rule's, whichever module or driver wrote the header. The memo holds
# at most MEMO_CAP layouts; when a new shape finds it full it is emptied and refills with the shapes in use, so
# headers that never come again (a file from elsewhere, damaged ones) cannot keep the live shapes out for good.
MEMO_CAP = 256
_MEMO = {}
_KEY = struct.Struct('<Q').unpack_from


def _same_vendor_headers(layout, buf, off):
    for at, raw in layout.vendor_headers:
        if buf[off + at:off + at + 6] != raw:
            return False
    return True


def parse_rx(buf, off=0):
    """The radiotap header at buf[off:] as a RadiotapRx. Raises RadiotapError for a header the rule cannot
    follow; once this has returned, reading a key cannot fail."""
    avail = len(buf) - off
    if avail < 8 or off < 0:
        return _parse_uncached(buf, off)                # the rule says what is wrong
    key = _KEY(buf, off)[0]
    layout = _MEMO.get(key)
    if layout is None:
        layout = _Layout(buf, off)                      # a new shape: the rule runs, once
        if len(_MEMO) >= MEMO_CAP:
            _MEMO.clear()                               # full: start over, the shapes in use return at once
        _MEMO[key] = layout
    elif layout.it_len > avail or (layout.tail is not None and buf[off + 8:off + layout.prefix] != layout.tail):
        return _parse_uncached(buf, off)                # cut short, or other presence words behind the same 8 bytes
    elif layout.vendor_headers and not _same_vendor_headers(layout, buf, off):
        return _parse_uncached(buf, off)                # the same presence words, another vendor's header
    return RadiotapRx(layout, buf, off)
