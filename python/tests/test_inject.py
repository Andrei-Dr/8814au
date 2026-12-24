# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The radiotap TX header of an injected frame, byte for byte, and everything check_tx must refuse.

The golden headers are computed from the honored TX-field table (the set the driver's
rtw_inject_parse_radiotap reads) against include/net/ieee80211_radiotap.h; the refusals are the hostile inputs
of the op: each names the bad part of the request.
"""
import pytest

from rtl8814au import _inject
from rtl8814au.errors import Rtl8814auError


def hexs(b):
    return ' '.join('%02x' % x for x in b)


def header(tx, band='2ghz', width=20):
    return hexs(_inject.build_tx_header(_inject.check_tx(tx, band, width)))


def bad(tx, band='2ghz', width=20):
    with pytest.raises(Rtl8814auError) as e:
        _inject.check_tx(tx, band, width)
    assert e.value.code == 'invalid_argument'
    return e.value.message


# ---- the golden table: every honored field, byte for byte ----

def test_nothing_asked_is_an_empty_present_header():
    assert header({}) == '00 00 08 00 00 00 00 00'


def test_rate_and_no_ack():
    assert header({'rate_kbps': 6000, 'no_ack': True}) == '00 00 0c 00 04 80 00 00 0c 00 08 00'


def test_rate_and_retries():
    assert header({'rate_kbps': 1000, 'retries': 3}) == '00 00 0a 00 04 00 02 00 02 03'


def test_mcs_40_sgi():
    assert header({'mcs': {'index': 7, 'bw': 40, 'sgi': True}}, width=40) == '00 00 0b 00 00 00 08 00 07 05 07'


def test_mcs_ldpc_stbc():
    assert header({'mcs': {'index': 3, 'ldpc': True, 'stbc': 1}}) == '00 00 0b 00 00 00 08 00 37 30 03'


def test_vht_80_with_retries():
    assert header({'vht': {'mcs': 9, 'nss': 2, 'bw': 80}, 'retries': 3}, band='5ghz',
                  width=80) == '00 00 16 00 00 00 22 00 03 00 45 00 00 04 92 00 00 00 00 00 00 00'


def test_vht_sgi_ldpc():
    assert header({'vht': {'mcs': 0, 'nss': 1, 'sgi': True, 'ldpc': True}},
                  band='5ghz') == '00 00 14 00 00 00 20 00 45 00 04 00 01 00 00 00 01 00 00 00'


def test_retries_zero_is_written():
    assert header({'retries': 0}) == '00 00 09 00 00 00 02 00 00'


def test_no_ack_false_writes_no_tx_flags():
    assert header({'no_ack': False}) == '00 00 08 00 00 00 00 00'


# ---- the normalized tx ----

def test_check_tx_fills_the_defaults():
    assert _inject.check_tx({'mcs': {'index': 7}}, '2ghz', 40) == {
        'rate_kbps': None,
        'mcs': {'index': 7, 'bw': 20, 'sgi': False, 'ldpc': False, 'stbc': 0, 'sideband': None},
        'vht': None, 'no_ack': False, 'retries': None, 'protect': None, 'timestamp': False}


def test_check_tx_fills_the_vht_defaults():
    assert _inject.check_tx({'vht': {'mcs': 4, 'nss': 2}}, '5ghz', 80) == {
        'rate_kbps': None, 'mcs': None,
        'vht': {'mcs': 4, 'nss': 2, 'bw': 20, 'sgi': False, 'ldpc': False, 'stbc': False,
                'sideband': None, 'group_id': None, 'partial_aid': None},
        'no_ack': False, 'retries': None, 'protect': None, 'timestamp': False}


# ---- the hostile tx: each refused, the message naming the bad part ----

def test_an_unknown_tx_key_names_it_and_lists_the_five():
    m = bad({'power': 20})
    assert 'power' in m and all(k in m for k in ('rate_kbps', 'mcs', 'vht', 'no_ack', 'retries'))


def test_two_rate_kinds_are_refused():
    assert 'rate_kbps' in bad({'rate_kbps': 6000, 'mcs': {'index': 0}})
    assert 'vht' in bad({'mcs': {'index': 0}, 'vht': {'mcs': 0, 'nss': 1}}, band='5ghz')


def test_a_rate_that_is_not_one_of_the_twelve_lists_them():
    for r in (5000, 0, 54001):
        m = bad({'rate_kbps': r})
        assert str(r) in m
        assert '1000 2000 5500 11000 6000 9000 12000 18000 24000 36000 48000 54000' in m


def test_the_twelve_legal_rates_encode():
    for r in (1000, 2000, 5500, 11000, 6000, 9000, 12000, 18000, 24000, 36000, 48000, 54000):
        h = _inject.check_tx({'rate_kbps': r}, '2ghz', 20)
        assert h['rate_kbps'] == r


@pytest.mark.parametrize('r', [1000, 2000, 5500, 11000])
def test_a_cck_rate_on_5_ghz_is_refused(r):
    m = bad({'rate_kbps': r}, band='5ghz')
    assert 'CCK' in m and str(r) in m


def test_an_ofdm_rate_on_5_ghz_is_allowed():
    assert _inject.check_tx({'rate_kbps': 6000}, '5ghz', 20)['rate_kbps'] == 6000


def test_rate_kbps_must_be_a_plain_integer():
    for v in (True, 1.5, '6000', None):
        assert 'rate_kbps' in bad({'rate_kbps': v})


def test_mcs_index_bounds():
    for i in (32, -1):
        assert 'index' in bad({'mcs': {'index': i}})
    for i in (0, 31):
        assert _inject.check_tx({'mcs': {'index': i}}, '2ghz', 20)['mcs']['index'] == i


def test_mcs_bw_is_20_or_40_and_not_wider_than_the_channel():
    assert 'bw' in bad({'mcs': {'index': 0, 'bw': 80}}, width=40)
    assert 'bw' in bad({'mcs': {'index': 0, 'bw': 40}}, width=20)
    assert _inject.check_tx({'mcs': {'index': 0, 'bw': 40}}, '2ghz', 40)['mcs']['bw'] == 40


def test_mcs_stbc_bounds_and_the_stream_rule():
    assert 'stbc' in bad({'mcs': {'index': 0, 'stbc': 4}})
    assert 'stbc' in bad({'mcs': {'index': 3, 'stbc': 2}})   # MCS 3 is 1 stream
    assert 'stbc' in bad({'mcs': {'index': 0, 'stbc': 3}})
    assert _inject.check_tx({'mcs': {'index': 9, 'stbc': 2}}, '2ghz', 20)['mcs']['stbc'] == 2
    assert _inject.check_tx({'mcs': {'index': 0, 'stbc': 1}}, '2ghz', 20)['mcs']['stbc'] == 1


def test_mcs_must_be_an_object_of_its_keys():
    assert 'mcs' in bad({'mcs': 7})
    assert 'guard' in bad({'mcs': {'index': 0, 'guard': True}})


def test_mcs_flags_must_be_plain_booleans():
    for k in ('sgi', 'ldpc'):
        assert k in bad({'mcs': {'index': 0, k: 'yes'}})
        assert k in bad({'mcs': {'index': 0, k: 1}})


def test_vht_mcs_nss_and_bw_bounds():
    assert 'mcs' in bad({'vht': {'mcs': 10, 'nss': 1}}, band='5ghz')
    for n in (0, 5):
        assert 'nss' in bad({'vht': {'mcs': 0, 'nss': n}}, band='5ghz')
    assert 'bw' in bad({'vht': {'mcs': 0, 'nss': 1, 'bw': 160}}, band='5ghz', width=160)
    assert 'bw' in bad({'vht': {'mcs': 0, 'nss': 1, 'bw': 80}}, band='5ghz', width=40)


def test_vht_on_2_4_ghz_is_refused():
    assert '2.4' in bad({'vht': {'mcs': 0, 'nss': 1}}, band='2ghz')


def test_vht_the_invalid_mcs_bw_nss_combinations():
    assert 'MCS 9' in bad({'vht': {'mcs': 9, 'nss': 2, 'bw': 20}}, band='5ghz')
    assert 'MCS 6' in bad({'vht': {'mcs': 6, 'nss': 3, 'bw': 80}}, band='5ghz', width=80)
    assert _inject.check_tx({'vht': {'mcs': 9, 'nss': 3, 'bw': 20}}, '5ghz', 20)['vht']['nss'] == 3
    assert _inject.check_tx({'vht': {'mcs': 6, 'nss': 2, 'bw': 80}}, '5ghz', 80)['vht']['mcs'] == 6


def test_vht_must_be_an_object_of_its_keys():
    assert 'vht' in bad({'vht': [9, 2]}, band='5ghz')
    assert 'user' in bad({'vht': {'mcs': 0, 'nss': 1, 'user': 2}}, band='5ghz')


def test_no_ack_and_retries_exclude_each_other():
    m = bad({'no_ack': True, 'retries': 3})
    assert 'no_ack' in m and 'retries' in m


def test_retries_bounds():
    assert 'retries' in bad({'retries': 64})
    assert 'retries' in bad({'retries': -1})
    assert 'retries' in bad({'retries': True})
    assert _inject.check_tx({'retries': 0}, '2ghz', 20)['retries'] == 0
    assert _inject.check_tx({'retries': 63}, '2ghz', 20)['retries'] == 63


def test_no_ack_must_be_a_plain_boolean():
    assert 'no_ack' in bad({'no_ack': 1})
    assert 'no_ack' in bad({'no_ack': 'yes'})


def test_tx_must_be_an_object():
    assert 'tx' in bad(['rate_kbps'])


# ---- frame hex text -> bytes ----

PROBE = ('40 00 3c 00 ff ff ff ff ff ff 02 00 00 00 00 01 02 00 00 00 00 01 00 00').replace(' ', '')


def test_frames_are_parsed_as_bytes():
    assert _inject.parse_frames([PROBE]) == [bytes.fromhex(PROBE)]
    assert _inject.parse_frames([PROBE.upper()]) == [bytes.fromhex(PROBE)]


def test_a_frame_of_ten_bytes_is_allowed():
    assert _inject.parse_frames(['aa' * 10])


@pytest.mark.parametrize('f', ['abc', 'zz00', '0x00', 'de ad', 'de:ad', 'deadbeef00' + 'ff' * 4 + '0'])
def test_frame_text_the_parser_refuses(f):
    with pytest.raises(Rtl8814auError) as e:
        _inject.parse_frames([f])
    assert e.value.code == 'invalid_argument' and f in e.value.message


def test_a_nine_byte_frame_is_refused():
    f = 'aa' * 9
    with pytest.raises(Rtl8814auError) as e:
        _inject.parse_frames([f])
    assert e.value.code == 'invalid_argument' and '10' in e.value.message


# ---- the radiotap header of a captured frame: its length and its FCS flag ----

def rtap(present, tail=b'', length=None):
    import struct
    body = struct.pack('<I', present) + tail
    return struct.pack('<BBH', 0, 0, length if length is not None else 4 + len(body)) + body


def test_strip_radiotap_without_fcs():
    raw = rtap(1 << 2, b'\x0c') + b'\x40\x00\x00\x00'
    assert _inject.strip_radiotap(raw) == b'\x40\x00\x00\x00'


def test_strip_radiotap_strips_the_fcs_when_the_flags_say_so():
    flags = (1 << 1) | (1 << 26)
    raw = rtap(flags, b'\x10') + b'\x40\x00\x00\x00abcd'
    assert _inject.strip_radiotap(raw) == b'\x40\x00\x00\x00'


def test_strip_radiotap_after_a_tsft_field():
    import struct
    flags = (1 << 0) | (1 << 1) | (1 << 26)
    raw = rtap(flags, struct.pack('<Q', 12345) + b'\x10') + b'\x40\x00\x00\x00abcd'
    assert _inject.strip_radiotap(raw) == b'\x40\x00\x00\x00'


def test_strip_radiotap_steps_over_a_presence_extension():
    # F-RADTAP-EXT: bit 31 of a presence word (IEEE80211_RADIOTAP_EXT, include/net/ieee80211_radiotap.h)
    # says another presence word follows, and the fields start behind the last one - the kernel's own
    # reader counts a word per extension bit. Here the flags byte sits at 12, not 8: reading the second
    # presence word as the first field made the FCS decision - and the bounds check - on the wrong bytes.
    import struct
    raw = rtap((1 << 1) | (1 << 31), struct.pack('<I', 0) + b'\x10') + b'\x40\x00\x00\x00abcd'
    assert _inject.strip_radiotap(raw) == b'\x40\x00\x00\x00'


def test_strip_radiotap_aligns_the_tsft_behind_a_presence_extension():
    # the same header with a TSFT too: the prefix is 12 bytes, so the u64 aligns to 16 and the flags byte
    # behind it sits at 24 - not the 16 a single-word header would give
    import struct
    raw = rtap((1 << 0) | (1 << 1) | (1 << 31),
               struct.pack('<I', 0) + b'\x00\x00\x00\x00' + struct.pack('<Q', 99) + b'\x10')
    assert len(raw) == 25 and _inject.strip_radiotap(raw + b'\x40\x00\x00\x00abcd') == b'\x40\x00\x00\x00'


def test_strip_radiotap_refuses_a_presence_extension_past_the_header():
    # an extension bit whose next word is not inside it_len is a header that does not agree with its bytes
    with pytest.raises(Rtl8814auError) as e:
        _inject.strip_radiotap(rtap(1 << 31, b'', length=8) + b'\x40\x00')
    assert e.value.code == 'invalid_argument'


def test_strip_radiotap_refuses_a_header_that_overruns():
    with pytest.raises(Rtl8814auError) as e:
        _inject.strip_radiotap(rtap(0, b'', length=40) + b'\x40\x00')
    assert e.value.code == 'invalid_argument'
