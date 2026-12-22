# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The radiotap TX header of an injected frame: builder, validator, and the reading of frame sources.

monitor.inject asks for a transmit vector as a small dict (the five keys of TX_KEYS) and this module turns it
into the radiotap header the driver's injection path reads (api/radiotap.json tx.fields: flags, tx_flags,
data_retries, rate, mcs, vht) and refuses everything it cannot express. check_tx answers the normalized dict
(every key present, the asked sub-fields filled with their defaults) and build_tx_header writes that: a field
sits at its radiotap alignment, in presence-bit order, so the header is byte-stable. Nothing here reads the
kernel: the band and the tuned width the validator needs are arguments, from the interface's own state.

The numbers are the kernel's radiotap definitions, include/net/ieee80211_radiotap.h (the driver parses the
header with the kernel's iterator, so the kernel's bits are the contract); each carries its uAPI name.
"""
import struct

from .errors import Rtl8814auError

# include/net/ieee80211_radiotap.h, enum ieee80211_radiotap_presence (the presence bit of each field)
IEEE80211_RADIOTAP_TSFT = 0              # include/net/ieee80211_radiotap.h
IEEE80211_RADIOTAP_FLAGS = 1             # include/net/ieee80211_radiotap.h
IEEE80211_RADIOTAP_RATE = 2              # include/net/ieee80211_radiotap.h
IEEE80211_RADIOTAP_TX_FLAGS = 15         # include/net/ieee80211_radiotap.h
IEEE80211_RADIOTAP_DATA_RETRIES = 17     # include/net/ieee80211_radiotap.h
IEEE80211_RADIOTAP_MCS = 19              # include/net/ieee80211_radiotap.h
IEEE80211_RADIOTAP_VHT = 21              # include/net/ieee80211_radiotap.h
IEEE80211_RADIOTAP_EXT = 31              # include/net/ieee80211_radiotap.h (another presence word follows)

# include/net/ieee80211_radiotap.h, enum ieee80211_radiotap_flags
IEEE80211_RADIOTAP_F_FCS = 0x10          # include/net/ieee80211_radiotap.h
# include/net/ieee80211_radiotap.h, enum ieee80211_radiotap_tx_flags
IEEE80211_RADIOTAP_F_TX_NOACK = 0x0008   # include/net/ieee80211_radiotap.h

# include/net/ieee80211_radiotap.h, enum ieee80211_radiotap_mcs_have
IEEE80211_RADIOTAP_MCS_HAVE_BW = 0x01    # include/net/ieee80211_radiotap.h
IEEE80211_RADIOTAP_MCS_HAVE_MCS = 0x02   # include/net/ieee80211_radiotap.h
IEEE80211_RADIOTAP_MCS_HAVE_GI = 0x04    # include/net/ieee80211_radiotap.h
IEEE80211_RADIOTAP_MCS_HAVE_FEC = 0x10   # include/net/ieee80211_radiotap.h
IEEE80211_RADIOTAP_MCS_HAVE_STBC = 0x20  # include/net/ieee80211_radiotap.h
# include/net/ieee80211_radiotap.h, enum ieee80211_radiotap_mcs_flags
IEEE80211_RADIOTAP_MCS_BW_40 = 0x01      # include/net/ieee80211_radiotap.h
IEEE80211_RADIOTAP_MCS_SGI = 0x04        # include/net/ieee80211_radiotap.h
IEEE80211_RADIOTAP_MCS_FEC_LDPC = 0x10   # include/net/ieee80211_radiotap.h
IEEE80211_RADIOTAP_MCS_STBC_SHIFT = 5    # include/net/ieee80211_radiotap.h

# include/net/ieee80211_radiotap.h, enum ieee80211_radiotap_vht_known
IEEE80211_RADIOTAP_VHT_KNOWN_STBC = 0x0001       # include/net/ieee80211_radiotap.h
IEEE80211_RADIOTAP_VHT_KNOWN_GI = 0x0004         # include/net/ieee80211_radiotap.h
IEEE80211_RADIOTAP_VHT_KNOWN_BANDWIDTH = 0x0040  # include/net/ieee80211_radiotap.h
# include/net/ieee80211_radiotap.h, enum ieee80211_radiotap_vht_flags
IEEE80211_RADIOTAP_VHT_FLAG_STBC = 0x01          # include/net/ieee80211_radiotap.h
IEEE80211_RADIOTAP_VHT_FLAG_SGI = 0x04           # include/net/ieee80211_radiotap.h
# include/net/ieee80211_radiotap.h, enum ieee80211_radiotap_vht_coding
IEEE80211_RADIOTAP_CODING_LDPC_USER0 = 0x01      # include/net/ieee80211_radiotap.h

# what the SDK writes into the known word of the VHT field: it always says STBC, GI and bandwidth
_VHT_KNOWN = (IEEE80211_RADIOTAP_VHT_KNOWN_STBC | IEEE80211_RADIOTAP_VHT_KNOWN_GI
              | IEEE80211_RADIOTAP_VHT_KNOWN_BANDWIDTH)
# the bandwidth byte of the VHT field: 0, 1, 4 for 20, 40, 80 MHz (the driver refuses every other value,
# the sideband encodings and 160 MHz alike, core/rtw_xmit.c rtw_inject_resolve_rate)
_VHT_BW_BYTE = {20: 0, 40: 1, 80: 4}

TX_KEYS = ('rate_kbps', 'mcs', 'vht', 'no_ack', 'retries')
MCS_KEYS = ('index', 'bw', 'sgi', 'ldpc', 'stbc')
VHT_KEYS = ('mcs', 'nss', 'bw', 'sgi', 'ldpc', 'stbc')
# the rates the driver takes in the RATE field (rtw_inject_legacy_rate, core/rtw_xmit.c): 1/2/5.5/11 Mbit/s
# CCK and 6..54 Mbit/s OFDM, in the order the refusal names them
LEGACY_RATES = (1000, 2000, 5500, 11000, 6000, 9000, 12000, 18000, 24000, 36000, 48000, 54000)
CCK_RATES = (1000, 2000, 5500, 11000)
# RTW_INJECT_MIN_FRAME_LEN (core/rtw_xmit.c): an ACK is the shortest frame the driver sends
MIN_FRAME_LEN = 10
# RTW_INJECT_RETRY_LIMIT_MAX (core/rtw_xmit.c): the descriptor's DATA_RETRY_LIMIT field is 6 bits wide
MAX_RETRIES = 63


def _bad(msg):
    return Rtl8814auError('invalid_argument', msg)


def _whole(v, lo, hi, what, want):
    if isinstance(v, bool) or not isinstance(v, int):
        raise _bad('tx.%s %r is not an integer' % (what, v))
    if not lo <= v <= hi:
        raise _bad('tx.%s %d: %s' % (what, v, want))
    return v


def _flag(v, what):
    if not isinstance(v, bool):
        raise _bad('tx.%s %r is not True or False' % (what, v))
    return v


def _unknown(got, allowed, where):
    extra = sorted(set(got) - set(allowed))
    if extra:
        raise _bad("'%s' is not a field of %s (the %d it takes: %s)"
                   % ("', '".join(extra), where, len(allowed), ', '.join(allowed)))


def _mcs_shape(mcs):
    """The HT rate MCS normalized, its sub-fields defaulted; everything wrong with it at any channel refused."""
    if not isinstance(mcs, dict):
        raise _bad('tx.mcs %r is not an object of the fields it takes (%s)' % (mcs, ', '.join(MCS_KEYS)))
    _unknown(mcs, MCS_KEYS, 'tx.mcs')
    if 'index' not in mcs:
        raise _bad("tx.mcs: 'index' is missing")
    index = _whole(mcs['index'], 0, 31, 'mcs.index', 'an HT MCS is 0 to 31')
    bw = mcs.get('bw', 20)
    if bw not in (20, 40):
        raise _bad('tx.mcs.bw %r: HT MCS is sent at 20 or 40 MHz' % (bw,))
    stbc = _whole(mcs.get('stbc', 0), 0, 3, 'mcs.stbc', 'STBC is 0 to 3')
    streams = index // 8 + 1
    if stbc and stbc != streams:
        raise _bad('tx.mcs.stbc %d: STBC carries the frame on all its streams (%d for MCS %d), or 0 to say none'
                   % (stbc, streams, index))
    return {'index': index, 'bw': bw, 'sgi': _flag(mcs.get('sgi', False), 'mcs.sgi'),
            'ldpc': _flag(mcs.get('ldpc', False), 'mcs.ldpc'), 'stbc': stbc}


def _vht_shape(vht):
    """The VHT rate VHT normalized, its sub-fields defaulted; everything wrong with it at any channel refused."""
    if not isinstance(vht, dict):
        raise _bad('tx.vht %r is not an object of the fields it takes (%s)' % (vht, ', '.join(VHT_KEYS)))
    _unknown(vht, VHT_KEYS, 'tx.vht')
    for k in ('mcs', 'nss'):
        if k not in vht:
            raise _bad('tx.vht: %r is missing' % (k,))
    mcs = _whole(vht['mcs'], 0, 9, 'vht.mcs', 'a VHT MCS is 0 to 9')
    nss = _whole(vht['nss'], 1, 4, 'vht.nss', 'a VHT frame carries 1 to 4 streams')
    bw = vht.get('bw', 20)
    if bw not in _VHT_BW_BYTE:
        raise _bad('tx.vht.bw %r: VHT is injected at 20, 40 or 80 MHz' % (bw,))
    # IEEE Std 802.11 leaves MCS 9 undefined at 20 MHz except for 3 streams, and MCS 6 undefined at 80 MHz
    # for 3 streams (the driver refuses both, rtw_inject_resolve_rate, core/rtw_xmit.c)
    if mcs == 9 and bw == 20 and nss != 3:
        raise _bad('tx.vht: VHT MCS 9 at 20 MHz is defined for 3 streams only, not %d' % (nss,))
    if mcs == 6 and bw == 80 and nss == 3:
        raise _bad('tx.vht: VHT MCS 6 at 80 MHz is not defined for 3 streams')
    return {'mcs': mcs, 'nss': nss, 'bw': bw, 'sgi': _flag(vht.get('sgi', False), 'vht.sgi'),
            'ldpc': _flag(vht.get('ldpc', False), 'vht.ldpc'), 'stbc': _flag(vht.get('stbc', False), 'vht.stbc')}


def check_tx_shape(tx):
    """TX (the asked transmit vector) normalized for build_tx_header as far as TX alone tells: every key
    present, each sub-field filled with its default. Whatever the driver cannot send as asked on any channel is
    invalid_argument naming the bad part, in check_tx's order and words: not an object, an unknown key, two
    rate kinds, a rate off the twelve, a no_ack that is not True or False, a retry count past the 6-bit
    descriptor field, no_ack together with retries, an MCS or VHT field out of range, the VHT combinations IEEE
    leaves undefined. The band and the tuned width are check_tx_channel's to judge."""
    if not isinstance(tx, dict):
        raise _bad('tx %r is not an object of the fields it takes (%s)' % (tx, ', '.join(TX_KEYS)))
    _unknown(tx, TX_KEYS, 'tx')
    kinds = [k for k in ('rate_kbps', 'mcs', 'vht') if k in tx]
    if len(kinds) > 1:
        raise _bad('tx asks %d rates (%s): a frame goes out at one rate' % (len(kinds), ' and '.join(kinds)))
    rate = None
    if 'rate_kbps' in tx:
        rate = _whole(tx['rate_kbps'], 1000, 54000, 'rate_kbps',
                      'the rates the driver sends are %s' % ' '.join(str(r) for r in LEGACY_RATES))
        if rate not in LEGACY_RATES:
            raise _bad('tx.rate_kbps %d is not a rate the driver sends (%s)'
                       % (rate, ' '.join(str(r) for r in LEGACY_RATES)))
    no_ack = _flag(tx['no_ack'], 'no_ack') if 'no_ack' in tx else False
    retries = _whole(tx['retries'], 0, MAX_RETRIES, 'retries',
                     'the descriptor\'s retry limit is %d to %d' % (0, MAX_RETRIES)) if 'retries' in tx else None
    if no_ack and retries is not None:
        raise _bad('tx.no_ack and tx.retries exclude each other: no_ack is one attempt that expects no ACK, '
                   'retries counts attempts up to one')
    return {'rate_kbps': rate,
            'mcs': _mcs_shape(tx['mcs']) if 'mcs' in tx else None,
            'vht': _vht_shape(tx['vht']) if 'vht' in tx else None,
            'no_ack': no_ack, 'retries': retries}


def check_tx_channel(ntx, band, width_mhz):
    """NTX (a vector check_tx_shape normalized) as it stands against the interface's BAND ('2ghz', '5ghz') and
    its tuned WIDTH_MHZ: CCK on 5 GHz, VHT on 2.4 GHz and an MCS or VHT width wider than the tuned channel are
    invalid_argument naming the bad part. Answers NTX."""
    rate, mcs, vht = ntx['rate_kbps'], ntx['mcs'], ntx['vht']
    if band == '5ghz' and rate in CCK_RATES:
        raise _bad('tx.rate_kbps %d is a CCK rate and 5 GHz has no CCK (the driver refuses it)' % (rate,))
    if mcs is not None and mcs['bw'] > width_mhz:
        raise _bad('tx.mcs.bw %d is wider than the %d MHz channel this interface is tuned to'
                   % (mcs['bw'], width_mhz))
    if vht is not None and band != '5ghz':
        raise _bad('tx.vht on a 2.4 GHz interface: VHT is 5 GHz only')
    if vht is not None and vht['bw'] > width_mhz:
        raise _bad('tx.vht.bw %d is wider than the %d MHz channel this interface is tuned to'
                   % (vht['bw'], width_mhz))
    return ntx


def check_tx(tx, band, width_mhz):
    """TX (the asked transmit vector) normalized for build_tx_header against the interface's BAND ('2ghz',
    '5ghz') and its tuned WIDTH_MHZ: every key present, each sub-field filled with its default. Anything the
    driver cannot send as asked is invalid_argument naming the bad part: first what TX alone shows
    (check_tx_shape), then what the band and the tuned width show (check_tx_channel)."""
    return check_tx_channel(check_tx_shape(tx), band, width_mhz)


def build_tx_header(tx):
    """The radiotap TX header of the normalized TX (the output of check_tx): the presence bits of the fields
    it asked for, each written at its radiotap alignment in presence-bit order. Nothing asked is an 8-byte
    header with present 0, and the driver then sends once at the band's management rate."""
    fields = []
    if tx.get('rate_kbps') is not None:
        fields.append((IEEE80211_RADIOTAP_RATE, 1, struct.pack('<B', tx['rate_kbps'] // 500)))
    if tx.get('no_ack'):
        fields.append((IEEE80211_RADIOTAP_TX_FLAGS, 2, struct.pack('<H', IEEE80211_RADIOTAP_F_TX_NOACK)))
    if tx.get('retries') is not None:
        fields.append((IEEE80211_RADIOTAP_DATA_RETRIES, 1, struct.pack('<B', tx['retries'])))
    mcs = tx.get('mcs')
    if mcs is not None:
        known = (IEEE80211_RADIOTAP_MCS_HAVE_MCS | IEEE80211_RADIOTAP_MCS_HAVE_BW
                 | IEEE80211_RADIOTAP_MCS_HAVE_GI)
        flags = IEEE80211_RADIOTAP_MCS_BW_40 if mcs['bw'] == 40 else 0
        if mcs['sgi']:
            flags |= IEEE80211_RADIOTAP_MCS_SGI
        if mcs['ldpc']:
            known |= IEEE80211_RADIOTAP_MCS_HAVE_FEC
            flags |= IEEE80211_RADIOTAP_MCS_FEC_LDPC
        if mcs['stbc']:
            known |= IEEE80211_RADIOTAP_MCS_HAVE_STBC
            flags |= mcs['stbc'] << IEEE80211_RADIOTAP_MCS_STBC_SHIFT
        fields.append((IEEE80211_RADIOTAP_MCS, 1, struct.pack('<BBB', known, flags, mcs['index'])))
    vht = tx.get('vht')
    if vht is not None:
        flags = 0
        if vht['sgi']:
            flags |= IEEE80211_RADIOTAP_VHT_FLAG_SGI
        if vht['stbc']:
            flags |= IEEE80211_RADIOTAP_VHT_FLAG_STBC
        coding = IEEE80211_RADIOTAP_CODING_LDPC_USER0 if vht['ldpc'] else 0
        fields.append((IEEE80211_RADIOTAP_VHT, 2,
                       struct.pack('<HBB4sBBH', _VHT_KNOWN, flags, _VHT_BW_BYTE[vht['bw']],
                                   bytes((vht['mcs'] << 4 | vht['nss'], 0, 0, 0)), coding, 0, 0)))
    body = bytearray()
    present = 0
    for bit, align, data in sorted(fields):
        pad = -len(body) % align
        body += bytes(pad)
        body += data
        present |= 1 << bit
    return struct.pack('<BBHI', 0, 0, 8 + len(body), present) + bytes(body)


def parse_frames(frames):
    """The hex text of each 802.11 frame (no FCS) as bytes. Anything that is not side-by-side hex, or shorter
    than an ACK, is invalid_argument naming the frame."""
    out = []
    for f in frames:
        if not isinstance(f, str):
            raise _bad('a frame is %r, not the hex text of one 802.11 frame' % (f,))
        if f[:2] in ('0x', '0X'):
            raise _bad('%r is not a frame in hex: the 0x prefix of C, not of this op' % (f,))
        if any(c.isspace() for c in f) or ':' in f:
            raise _bad('%r is not a frame in hex: bytes side by side, no spaces and no colons' % (f,))
        if len(f) % 2:
            raise _bad('%r is not a frame in hex: an odd number of digits' % (f,))
        try:
            b = bytes.fromhex(f)
        except ValueError:
            raise _bad('%r is not a frame in hex' % (f,)) from None
        if len(b) < MIN_FRAME_LEN:
            raise _bad('%s is %d bytes: the shortest frame that can be sent is an ACK of %d'
                       % (f, len(b), MIN_FRAME_LEN))
        out.append(b)
    return out


def strip_radiotap(data):
    """The 802.11 bytes of a captured (radiotap) frame: the header stepped over by its own length, its FCS
    removed when the flags say the frame carries one (the hardware appends its own). A header that does not
    agree with the bytes is invalid_argument."""
    if len(data) < 8:
        raise _bad('a captured frame starts with %d bytes, not a radiotap header of 8' % (len(data),))
    if data[0] != 0:
        raise _bad('a captured frame says radiotap version %d, not 0' % (data[0],))
    it_len = struct.unpack_from('<H', data, 2)[0]
    if it_len < 8 or it_len > len(data):
        raise _bad('a captured frame\'s radiotap header says %d bytes and the frame holds %d'
                   % (it_len, len(data)))
    present = struct.unpack_from('<I', data, 4)[0]
    off = 8
    word = present
    while word & (1 << IEEE80211_RADIOTAP_EXT):
        # bit 31: another presence word follows and the fields start behind the last one, as the kernel's
        # ieee80211_get_radiotap_len counts them (the TSFT/FLAGS bits stay in the first word)
        if off + 4 > it_len:
            raise _bad('a captured frame\'s radiotap header announces a presence extension at %d, past its '
                       '%d bytes' % (off, it_len))
        word = struct.unpack_from('<I', data, off)[0]
        off += 4
    if present & (1 << IEEE80211_RADIOTAP_TSFT):
        off = ((off + 7) & ~7) + 8  # the TSFT is a u64 aligned to 8, so the field behind it starts after it
    if present & (1 << IEEE80211_RADIOTAP_FLAGS):
        if off + 1 > it_len:
            raise _bad('a captured frame\'s radiotap header announces its flags at %d, past its %d bytes'
                       % (off, it_len))
        if data[off] & IEEE80211_RADIOTAP_F_FCS:
            return bytes(data[it_len:-4]) if len(data) >= it_len + 4 else b''
    return bytes(data[it_len:])
