# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""What the driver honors in a TX header beyond the rate: protection (RTS/CTS, CTS-to-self), a narrower frame in a
part of the tuned channel, the VHT group id and partial AID; byte for byte against include/net/ieee80211_radiotap.h,
and what the driver passes over (api/radiotap.json tx.ignored) named, never refused."""
import pytest

from rtl8814au import _inject
from rtl8814au.errors import Rtl8814auError

FACTS = {'ignored': [{'request': r, 'fields': [], 'when': 'x'} for r in
                     ('tx_power', 'rts_retries', 'antenna', 'short_preamble', 'ht_greenfield', 'vht_group',
                      'subchannel', 'rts')],
         'limits': {'group_id_max': 63, 'partial_aid_max': 511}}
UNICAST = bytes.fromhex('d0000000' '020000000001' '020000000002' '020000000002' '0000')
GROUP = bytes.fromhex('d0000000' 'ffffffffffff' '020000000002' '020000000002' '0000')


def hexs(b):
    return ' '.join('%02x' % x for x in b)


def header(tx, band='2ghz', width=20):
    return hexs(_inject.build_tx_header(_inject.check_tx(tx, band, width)))


def bad(tx, band='2ghz', width=20):
    with pytest.raises(Rtl8814auError) as e:
        _inject.check_tx(tx, band, width)
    assert e.value.code == 'invalid_argument'
    return e.value.message


def ignored(tx, frames=(UNICAST,), band='5ghz', width=80, facts=FACTS):
    return [r for r, _ in _inject.ignored_requests(_inject.check_tx(tx, band, width), list(frames), width, facts)]


# ---- protection ----

def test_rts_is_tx_flags_0004():
    assert header({'protect': 'rts'}) == '00 00 0a 00 00 80 00 00 04 00'


def test_cts_to_self_is_tx_flags_0002():
    assert header({'protect': 'cts'}) == '00 00 0a 00 00 80 00 00 02 00'


def test_protection_and_no_ack_share_the_tx_flags_word():
    assert header({'protect': 'rts', 'no_ack': True}) == '00 00 0a 00 00 80 00 00 0c 00'
    assert header({'protect': 'cts', 'no_ack': True}) == '00 00 0a 00 00 80 00 00 0a 00'


def test_no_protection_writes_what_it_wrote_before():
    assert header({}) == '00 00 08 00 00 00 00 00'
    assert header({'protect': None, 'no_ack': True}) == '00 00 0a 00 00 80 00 00 08 00'


def test_an_unknown_protection_is_refused_naming_both():
    m = bad({'protect': 'rtscts'})
    assert 'rtscts' in m and "'rts'" in m and "'cts'" in m


def test_rts_is_named_as_passed_over_for_group_and_no_ack_frames_and_not_refused():
    assert ignored({'protect': 'rts'}) == []
    assert ignored({'protect': 'rts'}, frames=(GROUP,)) == ['rts']
    assert ignored({'protect': 'rts', 'no_ack': True}) == ['rts']
    assert ignored({'protect': 'rts'}, frames=(UNICAST[:9],)) == ['rts']
    assert ignored({'protect': 'cts'}, frames=(GROUP,)) == []
    assert ignored({'protect': 'cts', 'no_ack': True}) == []


# ---- HT: a 20 MHz frame in a half of 40 MHz ----

def test_ht_lower_and_upper_are_mcs_bw_20l_and_20u():
    assert header({'mcs': {'index': 3, 'sideband': 'lower'}}, width=40) == '00 00 0b 00 00 00 08 00 07 02 03'
    assert header({'mcs': {'index': 3, 'sideband': 'upper'}}, width=40) == '00 00 0b 00 00 00 08 00 07 03 03'


def test_ht_sideband_keeps_the_other_flags():
    assert header({'mcs': {'index': 3, 'sideband': 'upper', 'sgi': True}}, width=40) == \
        '00 00 0b 00 00 00 08 00 07 07 03'


def test_ht_sideband_off_a_40_mhz_tuning_is_sent_and_named_not_refused():
    for width in (20, 80):
        assert _inject.check_tx({'mcs': {'index': 0, 'sideband': 'lower'}}, '5ghz', width)['mcs']['sideband'] == \
            'lower'
        assert ignored({'mcs': {'index': 0, 'sideband': 'lower'}}, width=width) == ['subchannel']
    assert ignored({'mcs': {'index': 0, 'sideband': 'lower'}}, width=40) == []


def test_ht_sideband_needs_a_20_mhz_frame_and_a_half():
    assert 'bw 40' in bad({'mcs': {'index': 0, 'bw': 40, 'sideband': 'lower'}}, width=40)
    assert 'middle' in bad({'mcs': {'index': 0, 'sideband': 'middle'}}, width=40)


# ---- VHT: a narrower frame in a part of the tuned channel ----

@pytest.mark.parametrize('bw,sideband,width,byte', [
    (20, 'lower', 40, 2), (20, 'upper', 40, 3), (40, 'lower', 80, 5), (40, 'upper', 80, 6),
    (20, 'll', 80, 7), (20, 'lu', 80, 8), (20, 'ul', 80, 9), (20, 'uu', 80, 10)])
def test_vht_part_is_its_bandwidth_byte(bw, sideband, width, byte):
    h = _inject.build_tx_header(_inject.check_tx({'vht': {'mcs': 0, 'nss': 1, 'bw': bw, 'sideband': sideband}},
                                                 '5ghz', width))
    # VHT sits at offset 8 (align 2): known u16, flags u8, then the bandwidth byte
    assert h[11] == byte


@pytest.mark.parametrize('bw,sideband,width', [
    (20, 'lower', 80), (20, 'll', 40), (40, 'lower', 40), (80, 'lower', 80), (20, 'lower', 20), (40, 'll', 80)])
def test_vht_part_the_tuning_does_not_have_is_refused(bw, sideband, width):
    assert repr(sideband) in bad({'vht': {'mcs': 0, 'nss': 1, 'bw': bw, 'sideband': sideband}}, '5ghz', width)


def test_vht_without_a_part_writes_what_it_wrote_before():
    assert header({'vht': {'mcs': 4, 'nss': 2, 'bw': 80}}, '5ghz', 80) == \
        '00 00 14 00 00 00 20 00 45 00 00 04 42 00 00 00 00 00 00 00'


# ---- VHT group id and partial AID ----

def test_group_id_and_partial_aid_are_known_and_written():
    h = header({'vht': {'mcs': 4, 'nss': 2, 'group_id': 63, 'partial_aid': 0x1ff}}, '5ghz', 80)
    assert h == '00 00 14 00 00 00 20 00 c5 01 00 00 42 00 00 00 00 3f ff 01'


def test_group_id_alone_says_only_its_known_bit():
    h = header({'vht': {'mcs': 4, 'nss': 2, 'group_id': 1}}, '5ghz', 80)
    assert h == '00 00 14 00 00 00 20 00 c5 00 00 00 42 00 00 00 00 01 00 00'


def test_group_id_past_the_descriptor_is_sent_and_named_not_refused():
    assert ignored({'vht': {'mcs': 0, 'nss': 1, 'group_id': 64}}) == ['vht_group']
    assert ignored({'vht': {'mcs': 0, 'nss': 1, 'partial_aid': 512}}) == ['vht_group']
    assert ignored({'vht': {'mcs': 0, 'nss': 1, 'group_id': 63, 'partial_aid': 511}}) == []


def test_the_limits_are_the_facts_not_the_sdk():
    narrow = dict(FACTS, limits={'group_id_max': 7, 'partial_aid_max': 15})
    assert ignored({'vht': {'mcs': 0, 'nss': 1, 'group_id': 8}}, facts=narrow) == ['vht_group']
    assert ignored({'vht': {'mcs': 0, 'nss': 1, 'group_id': 8}}) == []


def test_group_id_and_partial_aid_past_the_field_are_refused():
    assert '255' in bad({'vht': {'mcs': 0, 'nss': 1, 'group_id': 256}}, '5ghz', 80)
    assert '65535' in bad({'vht': {'mcs': 0, 'nss': 1, 'partial_aid': 65536}}, '5ghz', 80)
    assert 'not an integer' in bad({'vht': {'mcs': 0, 'nss': 1, 'group_id': True}}, '5ghz', 80)


# ---- the report follows the driver's list ----

def test_a_request_the_driver_does_not_list_is_not_named():
    facts = dict(FACTS, ignored=[x for x in FACTS['ignored'] if x['request'] != 'rts'])
    assert ignored({'protect': 'rts', 'no_ack': True}, facts=facts) == []


def test_what_the_sdk_names_is_what_this_build_lists():
    # the generated facts of the driver this SDK ships with: every request ignored_requests can name is one of
    # tx.ignored, and the bounds are the ones the driver's descriptor fill checks
    from rtl8814au.manifest import load
    tx = load().radiotap['tx']
    assert {'rts', 'subchannel', 'vht_group'} <= set(x['request'] for x in tx['ignored'])
    every = {'protect': 'rts', 'no_ack': True, 'mcs': {'index': 0, 'sideband': 'lower'}}
    assert [r for r, _ in _inject.ignored_requests(_inject.check_tx(every, '5ghz', 80), [GROUP], 80, tx)] == \
        ['subchannel', 'rts']
    over = {'vht': {'mcs': 0, 'nss': 1, 'group_id': tx['limits']['group_id_max'] + 1}}
    assert [r for r, _ in _inject.ignored_requests(_inject.check_tx(over, '5ghz', 80), [UNICAST], 80, tx)] == \
        ['vht_group']


def test_requests_are_named_in_the_order_of_the_list():
    tx = {'protect': 'rts', 'no_ack': True, 'mcs': {'index': 0, 'sideband': 'upper'}}
    assert ignored(tx, width=20) == ['subchannel', 'rts']
