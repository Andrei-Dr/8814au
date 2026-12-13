# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""rtl8814au._exchange.match: the rule an exchange collects its answers with, field by field.

match() reads 802.11 bytes (no radiotap, no FCS) and nothing else; every rule key is optional and the keys
are ANDed. An empty rule means "answers addressed to us": addr1 equal to the request's addr2, when a request
is given. A bad rule is invalid_argument naming the key; a frame too short to carry a field simply does not
match, never an exception. The frames are the fixtures' locally administered addresses.
"""
import pytest

from rtl8814au import _exchange
from rtl8814au.errors import Rtl8814auError

TA = '02:00:00:00:00:01'
BROADCAST = 'ff:ff:ff:ff:ff:ff'


def mgmt(subtype, addr1, addr2, addr3=None, seq=0, body=b''):
    """A 3-address management frame (no ToDS/FromDS) with SEQ and a body, as bytes."""
    fc = (subtype << 4)
    sc = seq << 4
    return (bytes([fc, 0]) + b'\x00\x00' + bytes.fromhex(addr1.replace(':', ''))
            + bytes.fromhex(addr2.replace(':', ''))
            + bytes.fromhex((addr3 or addr2).replace(':', ''))
            + bytes([sc & 0xFF, sc >> 8]) + body)


# a probe request: broadcast RA, TA 02:00:00:00:00:01 (the request whose answers the default rule collects)
PROBE = mgmt(4, BROADCAST, TA)
# a probe response: addressed to the probe's TA, seq 100
RESP = mgmt(5, TA, '02:00:00:00:00:02', seq=100)
# a beacon (subtype 8), broadcast
BEACON = mgmt(8, BROADCAST, '02:00:00:00:00:03')
# an action frame (subtype 13, ToDS) whose category 0, action 0 carry dialog token 7, then 8
ACTION7 = mgmt(13, BROADCAST, TA, seq=0, body=b'\x00\x00\x07')
ACTION8 = mgmt(13, BROADCAST, TA, seq=0, body=b'\x00\x00\x08')
# a frame too short for any address, seq or body to be read
TINY = b'\x40\x00\x3c\x00\xff\xff\xff\xff\xff'


def bad(rule, frame=PROBE, contains=None):
    with pytest.raises(Rtl8814auError) as e:
        _exchange.match(rule, frame, PROBE)
    assert e.value.code == 'invalid_argument'
    if contains is not None:
        assert contains in e.value.message
    return e.value.message


# ---- the rule table, row by row -------------------------------------------------------------------------

def test_the_empty_rule_answers_the_requests_own_addr2():
    assert _exchange.match({}, RESP, PROBE) is True


def test_the_empty_rule_does_not_take_a_frame_addressed_elsewhere():
    assert _exchange.match({}, BEACON, PROBE) is False


def test_the_type_and_subtype_of_a_probe_response():
    assert _exchange.match({'type': 0, 'subtype': 5}, RESP) is True


def test_the_type_and_subtype_miss_a_beacon():
    assert _exchange.match({'type': 0, 'subtype': 5}, BEACON) is False


def test_an_addr1_written_in_capitals_matches():
    assert _exchange.match({'addr1': TA.upper()}, RESP) is True


def test_the_seq_of_the_frame_matches_its_own_number():
    assert _exchange.match({'seq': 100}, RESP) is True
    assert _exchange.match({'seq': 101}, RESP) is False


def test_the_dialog_token_of_an_action_frame():
    assert _exchange.match({'dialog_token': 7}, ACTION7) is True
    assert _exchange.match({'dialog_token': 7}, ACTION8) is False


def test_an_action_no_ack_frame_carries_its_dialog_token():
    # IEEE Std 802.11-2020 Table 9-1: subtype 1110 is Action No Ack. The rule is positional (the byte behind
    # category and action); category 3 action 0 (ADDBA Request) carries its dialog token there.
    no_ack = mgmt(14, BROADCAST, TA, body=b'\x03\x00\x07')
    assert _exchange.match({'dialog_token': 7}, no_ack) is True
    assert _exchange.match({'dialog_token': 8}, no_ack) is False


def test_a_deauthentication_frame_carries_no_dialog_token():
    # subtype 1100 is Deauthentication: reason code 7, then an element (ID 76, the MME) whose first byte is 7
    deauth = mgmt(12, BROADCAST, TA, body=b'\x07\x00\x4c\x10')
    assert _exchange.match({'dialog_token': 76}, deauth) is False
    assert _exchange.match({'type': 0, 'subtype': 12}, deauth) is True


def test_a_probe_response_carries_no_dialog_token():
    assert _exchange.match({'dialog_token': 7}, RESP) is False


def test_an_unknown_key_is_refused_naming_it():
    bad({'foo': 1}, contains='foo')


def test_values_out_of_their_range_are_refused():
    bad({'seq': 4096}, contains='seq')
    bad({'subtype': 16}, contains='subtype')
    bad({'type': 3}, contains='type')
    bad({'dialog_token': 256}, contains='dialog_token')


def test_a_mac_that_is_not_the_colon_form_is_refused():
    bad({'addr1': 'zz'}, contains='addr1')


# ---- what is refused as a rule even before any frame is looked at ----------------------------------------

def test_a_rule_key_with_a_non_number_is_refused():
    for key, v in (('type', '0'), ('subtype', None), ('seq', 1.5), ('dialog_token', '7')):
        bad({key: v}, contains=key)


def test_a_bool_is_not_a_number_to_the_rule():
    bad({'type': True}, contains='type')


def test_a_rule_that_is_not_an_object_is_refused():
    for v in (None, 'seq', [('type', 0)], 5):
        with pytest.raises(Rtl8814auError) as e:
            _exchange.match(v, PROBE, PROBE)
        assert e.value.code == 'invalid_argument'


def test_a_mac_with_the_wrong_number_of_groups_is_refused():
    bad({'addr2': '02:00:00:00:00'}, contains='addr2')
    bad({'addr3': '02:00:00:00:00:01:02'}, contains='addr3')


# ---- frames too short to carry a field never raise ---------------------------------------------------------

def test_a_frame_too_short_matches_no_rule_at_all():
    for rule in ({}, {'type': 0}, {'type': 0, 'subtype': 4}, {'addr1': BROADCAST}, {'seq': 0},
                 {'dialog_token': 7}):
        assert _exchange.match(rule, TINY, PROBE) is False, rule


def test_a_frame_too_short_still_validates_the_rule_first():
    bad({'foo': 1}, frame=TINY, contains='foo')


# ---- the keys AND -----------------------------------------------------------------------------------------

def test_all_the_keys_must_hold_together():
    rule = {'type': 0, 'subtype': 5, 'addr1': TA, 'addr2': '02:00:00:00:00:02', 'seq': 100}
    assert _exchange.match(rule, RESP) is True
    assert _exchange.match(dict(rule, seq=101), RESP) is False
    assert _exchange.match(dict(rule, addr1=BROADCAST), RESP) is False


def test_addr2_and_addr3_are_read_where_the_frame_carries_them():
    assert _exchange.match({'addr2': TA}, PROBE) is True
    assert _exchange.match({'addr3': TA}, PROBE) is True
    assert _exchange.match({'addr2': TA}, RESP) is False


def test_a_dialog_token_is_not_read_past_the_frame_that_is_there():
    # an action frame cut behind its category: no exception, no match
    assert _exchange.match({'dialog_token': 7}, ACTION7[:25]) is False


def test_a_request_without_an_addr2_leaves_the_empty_rule_matching_nothing():
    assert _exchange.match({}, RESP, PROBE[:14]) is False
    assert _exchange.match({}, RESP) is False
