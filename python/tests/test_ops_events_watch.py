# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""events.watch over the fake transport: one adapter's MLME, station, channel-switch and MIC events, typed, with
the fields the kernel did not send null and named in absent, the events of another adapter dropped without a
trace, overruns counted, the window bounded by the duration and by max_events, and the clock read from the
subscription. The datagrams D and CONNECT are the golden bytes of test_nl80211_codec.py with only their WIPHY
attribute spliced to the recorded adapter's wiphy (the fake adapter's index comes from the recording, as always)."""
import copy
import struct

import fake
import pytest

from rtl8814au import _schema, _nl80211, ops
from rtl8814au.manifest import load

M = load()
FAMILY = 0x1c   # nl80211's generic netlink family id (the kernel assigns it at boot)
D = bytes.fromhex('280000001c0000000000000000000000300100000800010000000000080003000500000004004700')
CONNECT = bytes.fromhex(
    '440000001c00000000000000000000002e010000080001000000000008000300050000000a000600'
    '02000000000100000600480001000000040041000800f80001000000')


def with_wiphy(raw, idx):
    """A golden message with its first attribute's value (WIPHY, bytes 24 to 28) set to IDX."""
    assert struct.unpack_from('=H', raw, 22)[0] == M.value('nl80211_attrs', 'NL80211_ATTR_WIPHY')
    return raw[:24] + struct.pack('=I', idx) + raw[28:]


DW = with_wiphy(D, fake.WIPHY)     # the golden DISCONNECT of the adapter under test
CW = with_wiphy(CONNECT, fake.WIPHY)


def A(name):
    return M.value('nl80211_attrs', name)


def u32(name, v):
    return _nl80211.tlv(A(name), struct.pack('=I', v))


def u16(name, v):
    return _nl80211.tlv(A(name), struct.pack('=H', v))


def u8(name, v):
    return _nl80211.tlv(A(name), struct.pack('=B', v))


def flag(name):
    return _nl80211.tlv(A(name), b'')


def mac(name, text):
    return _nl80211.tlv(A(name), bytes(int(x, 16) for x in text.split(':')))


def with_extra(raw, extra):
    """A message with attribute bytes EXTRA appended and the header lengths fixed up."""
    body = raw[16:] + extra
    return struct.pack('=IHHII', 16 + len(body), *struct.unpack_from('=HHII', raw, 4)) + body


def msg(cmd_name, attrs=b'', family=FAMILY):
    """One message of the named command with attribute bytes ATTRS, headers built by hand."""
    body = struct.pack('=BBxx', M.value('nl80211_commands', cmd_name), 1) + attrs
    return struct.pack('=IHHII', 16 + len(body), family, 0, 0, 0) + body


def under_test(w=None):
    """The recorded adapter as the brief names it: interface wlan1, ifindex 5. The world's wlan9 (wiphy 1,
    ifindex 9) is the other adapter."""
    w = fake.world() if w is None else w
    i = w['ifaces'].pop('wlan0')
    i['ifindex'] = 5
    w['ifaces']['wlan1'] = i
    return w


def watch(entries, params=None, timeout_ms=30000, w=None, manifest=M, under=True):
    """One call of events.watch over a world whose next subscription answers ENTRIES; checks the result against
    the catalog's EventWatch schema and returns (envelope, transport)."""
    w = under_test(w) if under else w
    fake.with_events(w, entries)
    t = fake.FakeTransport(w)
    p = {'adapter': fake.PHY, 'duration_ms': 10000}
    p.update(params or {})
    env = ops.Caller(manifest, ops.REGISTRY, t).call('events.watch', p, timeout_ms=timeout_ms)
    if env['ok']:
        assert _schema.validate(env['result'], M.schemas['EventWatch'], M.schemas) == []
    return env, t


def disconnect(attrs=None, wiphy=None, ifindex=None):
    a = attrs if attrs is not None else (
        ([] if wiphy is None else [u32('NL80211_ATTR_WIPHY', wiphy)])
        + ([] if ifindex is None else [u32('NL80211_ATTR_IFINDEX', ifindex)])
        + [flag('NL80211_ATTR_DISCONNECTED_BY_AP')])
    return msg('NL80211_CMD_DISCONNECT', b''.join(a))


def test_row1_the_disconnect_dels_with_its_flag_read_and_its_reason_absent():
    env, _ = watch([(0, DW)])
    r = env['result']
    assert env['ok'] and r['ended'] == 'duration' and r['wiphy'] == fake.WIPHY
    assert r['events'] == [{'kind': 'disconnect', 't_ms': 0, 'wiphy': fake.WIPHY, 'ifindex': 5,
                            'ifname': 'wlan1', 'cmd': 'NL80211_CMD_DISCONNECT', 'emitted_by': 'driver',
                            'data': {'reason_code': None, 'by_ap': True}, 'old': None,
                            'absent': ['reason_code']}]


def test_row2_the_connect_delivers_its_status_its_timeout_and_no_ie_it_did_not_carry():
    env, _ = watch([(0, CW)])
    e = env['result']['events'][0]
    assert e['kind'] == 'connect' and e['cmd'] == 'NL80211_CMD_CONNECT' and e['emitted_by'] == 'driver'
    assert e['data'] == {'bssid': '02:00:00:00:00:01', 'status_code': 1, 'timed_out': True, 'timeout_reason': 1,
                         'req_ie': None, 'resp_ie': None}
    assert e['absent'] == ['req_ie', 'resp_ie']


def test_row3_one_datagram_of_two_messages_gives_both_events_in_order():
    env, _ = watch([(0, DW + CW)])
    kinds = [e['kind'] for e in env['result']['events']]
    assert kinds == ['disconnect', 'connect']


def test_row4_a_cut_message_of_a_datagram_is_dropped_after_the_whole_ones():
    env, _ = watch([(0, DW + CW[:-4])])
    assert [e['kind'] for e in env['result']['events']] == ['disconnect']


def test_row5_a_message_of_another_family_is_not_this_adapters():
    other = DW[:4] + struct.pack('=H', 0x10) + DW[6:]
    env, _ = watch([(0, other)])
    assert env['ok'] and env['result']['events'] == []


def test_row6_the_disconnect_of_another_adapter_is_dropped_without_a_trace():
    env, _ = watch([(0, disconnect(wiphy=1, ifindex=9))])
    assert env['ok'] and env['result']['events'] == []


def test_row7_a_station_of_this_adapters_ifindex_arrives_though_the_message_carries_no_wiphy():
    m = msg('NL80211_CMD_NEW_STATION', u32('NL80211_ATTR_IFINDEX', 5)
            + mac('NL80211_ATTR_MAC', '02:00:00:00:00:07'))
    env, _ = watch([(0, m)])
    e = env['result']['events'][0]
    assert e == {'kind': 'station_new', 't_ms': 0, 'wiphy': None, 'ifindex': 5, 'ifname': 'wlan1',
                 'cmd': 'NL80211_CMD_NEW_STATION', 'emitted_by': 'driver',
                 'data': {'mac': '02:00:00:00:00:07'}, 'old': None, 'absent': []}


def test_row8_a_station_of_another_adapters_ifindex_is_dropped():
    m = msg('NL80211_CMD_DEL_STATION', u32('NL80211_ATTR_IFINDEX', 9)
            + mac('NL80211_ATTR_MAC', '02:00:00:00:00:07'))
    env, _ = watch([(0, m)])
    assert env['ok'] and env['result']['events'] == []


def test_row9_a_command_the_vendored_names_do_not_have_is_no_event_and_no_error():
    body = struct.pack('=BBxx', 250, 1) + u32('NL80211_ATTR_WIPHY', fake.WIPHY)
    raw = struct.pack('=IHHII', 16 + len(body), FAMILY, 0, 0, 0) + body
    env, _ = watch([(0, raw)])
    assert env['ok'] and env['result']['events'] == []


def test_row10_an_attribute_the_map_does_not_type_changes_nothing():
    env, _ = watch([(0, with_extra(DW, _nl80211.tlv(300, struct.pack('=I', 7))))])
    e = env['result']['events'][0]
    assert e['kind'] == 'disconnect' and e['data'] == {'reason_code': None, 'by_ap': True}


def test_row11_a_reason_code_arrives_and_a_absent_by_ap_flag_reads_false():
    env, _ = watch([(0, msg('NL80211_CMD_DISCONNECT', u32('NL80211_ATTR_WIPHY', fake.WIPHY)
                            + u32('NL80211_ATTR_IFINDEX', 5) + u16('NL80211_ATTR_REASON_CODE', 3)))])
    e = env['result']['events'][0]
    assert e['data'] == {'reason_code': 3, 'by_ap': False} and e['absent'] == []


def test_row12_a_started_channel_switch_carries_the_chandef_the_count_and_no_block_tx():
    m = msg('NL80211_CMD_CH_SWITCH_STARTED_NOTIFY', u32('NL80211_ATTR_IFINDEX', 5)
            + u32('NL80211_ATTR_WIPHY_FREQ', 5180) + u32('NL80211_ATTR_CHANNEL_WIDTH', 3)
            + u32('NL80211_ATTR_CENTER_FREQ1', 5210) + u32('NL80211_ATTR_CH_SWITCH_COUNT', 10))
    env, _ = watch([(0, m)])
    e = env['result']['events'][0]
    assert e['kind'] == 'ch_switch_started' and e['cmd'] == 'NL80211_CMD_CH_SWITCH_STARTED_NOTIFY'
    assert e['data'] == {'freq': 5180, 'width': 80, 'center_freq1': 5210, 'center_freq2': None,
                         'count': 10, 'block_tx': False}
    assert e['absent'] == ['center_freq2', 'old.center_freq2']


def test_row13_a_mic_failure_names_the_station_and_the_key_type_word_the_kernel_gave():
    m = msg('NL80211_CMD_MICHAEL_MIC_FAILURE', u32('NL80211_ATTR_IFINDEX', 5)
            + mac('NL80211_ATTR_MAC', '02:00:00:00:00:02') + u32('NL80211_ATTR_KEY_TYPE', 0))
    env, _ = watch([(0, m)])
    e = env['result']['events'][0]
    assert e['kind'] == 'mic_failure'
    assert e['data'] == {'ta': '02:00:00:00:00:02', 'key_type': 'group', 'key_idx': None, 'key_seq': None}
    assert e['absent'] == ['key_idx', 'key_seq']


def test_row14_a_key_type_the_vendored_names_do_not_have_reads_unknown_and_warns():
    m = msg('NL80211_CMD_MICHAEL_MIC_FAILURE', u32('NL80211_ATTR_IFINDEX', 5)
            + mac('NL80211_ATTR_MAC', '02:00:00:00:00:02') + u32('NL80211_ATTR_KEY_TYPE', 7))
    env, _ = watch([(0, m)])
    e = env['result']['events'][0]
    assert e['data']['key_type'] == 'unknown:7' and e['absent'] == ['key_idx', 'key_seq']
    assert [w for w in env['warnings'] if 'nl80211_key_type' in w and 'unknown:7' in w]


def test_row15_an_overrun_is_counted_warned_of_and_the_events_after_it_still_arrive():
    env, _ = watch([(0, 'overrun'), (5, DW)])
    r = env['result']
    assert [e['kind'] for e in r['events']] == ['disconnect']
    assert r['overruns'] == 1 and r['lost'] is True and r['ended'] == 'duration'
    lost = [w for w in env['warnings'] if 'overrun' in w and 'lost' in w]
    assert len(lost) == 1


def test_row16_more_events_than_max_events_end_the_watch_at_max_events():
    env, _ = watch([(0, DW * 300)])
    r = env['result']
    assert len(r['events']) == 256 and r['ended'] == 'max_events'


def test_row17_kinds_keeps_only_the_kinds_named():
    env, _ = watch([(0, DW + CW)], params={'kinds': ['connect']})
    assert [e['kind'] for e in env['result']['events']] == ['connect']


def test_row18_a_window_that_heard_nothing_is_a_clean_answer():
    env, _ = watch([])
    r = env['result']
    assert r == {'wiphy': fake.WIPHY, 'events': [], 'ended': 'duration', 'elapsed_ms': 10000,
                 'lost': False, 'overruns': 0, 'groups': ['config', 'mlme', 'regulatory'],
                 'rtnetlink': ['RTMGRP_LINK'], 'channel_polls': 0}
    assert env['warnings'] == []


@pytest.mark.parametrize('params', [{'kinds': []}, {'kinds': ['auth']}, {'kinds': ['connect', 'connect']},
                                    {'max_events': 0}, {'max_events': 4097}, {'duration_ms': 0}])
def test_row19_bad_arguments_are_refused_before_anything_is_sent(params):
    env, t = watch([], params=params)
    assert not env['ok'] and env['error']['code'] == 'invalid_argument'
    assert t.event_subs is None           # nothing was opened


def test_row20_a_duration_past_the_calls_time_left_is_cut_with_a_warning():
    env, _ = watch([], params={'duration_ms': 99999}, timeout_ms=40)
    assert env['ok'] and env['result']['ended'] == 'duration'
    cut = [w for w in env['warnings'] if w.startswith('duration_ms 99999 is cut to')]
    assert len(cut) == 1 and 'timeout_ms' in cut[0]


def test_the_time_is_measured_on_the_subscriptions_clock_from_its_opening():
    env, _ = watch([(37, DW)])
    e = env['result']['events'][0]
    assert e['t_ms'] == 37


def test_an_event_of_this_wiphy_of_an_interface_not_in_the_set_arrives_with_no_name():
    env, _ = watch([(0, disconnect(wiphy=fake.WIPHY, ifindex=99))])
    e = env['result']['events'][0]
    assert e['wiphy'] == fake.WIPHY and e['ifindex'] == 99 and e['ifname'] is None


def test_the_subscription_is_closed_when_the_watch_ends():
    _, t = watch([(0, DW)])
    assert t.event_subs.closed is True


def test_only_the_mlme_group_is_joined_for_its_kinds_and_the_result_says_so():
    env, t = watch([], params={'kinds': ['connect', 'disconnect']})
    assert env['result']['groups'] == ['mlme']
    assert ('nl80211', 'mlme multicast group') in t.calls


def test_emitted_by_is_driver_for_every_kind_the_module_calls_and_kernel_when_it_does_not():
    entries = [(0, DW)]
    env, _ = watch(entries)
    assert env['result']['events'][0]['emitted_by'] == 'driver'

    m = copy.copy(M)
    m.nl80211 = dict(M.nl80211, events=[e for e in M.nl80211['events'] if e['function'] != 'cfg80211_disconnected'])
    env, _ = watch(entries, manifest=m)
    assert env['result']['events'][0]['emitted_by'] == 'kernel'


def test_a_missing_adapter_is_not_found_and_a_foreign_one_is_refused():
    env, _ = watch([], params={'adapter': 'nosuchphy99'})
    assert not env['ok'] and env['error']['code'] == 'not_found'
    env, _ = watch([], params={'adapter': 'wlan9'})
    assert not env['ok'] and env['error']['code'] == 'not_our_driver'


# ---- interface, link and regulatory events: the config and regulatory groups, and rtnetlink's link group ----

# The golden messages of the card (family 0x1c; the hex written by hand). R: REG_CHANGE, initiator 1 (USER), type 0
# (COUNTRY), alpha2 "US", no WIPHY. T: SET_INTERFACE of wiphy 0, ifindex 5, "wlan1", iftype 6 (monitor). U and W:
# RTM_NEWLINK of index 5, flags 0x1003 (up) and 0x1002 (down), change 0x1.
R = bytes.fromhex('2c0000001c000000000000000000000024010000050030000100000005003100000000000700210055530000')
T = bytes.fromhex('380000001c000000000000000000000006010000080001000000000008000300050000000a000400776c616e31'
                  '0000000800050006000000')
U = bytes.fromhex('2000000010000000000000000000000000000100050000000310000001000000')
W = bytes.fromhex('2000000010000000000000000000000000000100050000000210000001000000')
TW = with_wiphy(T, fake.WIPHY)
ALL_GROUPS = ['config', 'mlme', 'regulatory']
# the words of nl80211_reg_initiator and nl80211_reg_type, in uAPI order: the card's USER is 1, COUNTRY 0, WORLD 1
INITIATOR = ['core', 'user', 'driver', 'country_ie']
REG_TYPE = ['country', 'world', 'custom_world', 'intersection']


def newlink(index, up):
    """One RTM_NEWLINK of interface INDEX, as U and W are built."""
    return struct.pack('=IHHII', 32, 16, 0, 0, 0) + struct.pack('=BxHiII', 0, 1, index, 0x1003 if up else 0x1002, 1)


def text(name, value):
    return _nl80211.tlv(A(name), value.encode() + b'\0')


def iface_msg(cmd, wiphy, ifindex, ifname=None, iftype=None):
    return msg(cmd, u32('NL80211_ATTR_WIPHY', wiphy) + u32('NL80211_ATTR_IFINDEX', ifindex)
               + (text('NL80211_ATTR_IFNAME', ifname) if ifname else b'')
               + (u32('NL80211_ATTR_IFTYPE', iftype) if iftype is not None else b''))


def reg_msg(initiator, kind, alpha2=None, wiphy=None, self_managed=False, cmd='NL80211_CMD_REG_CHANGE'):
    return msg(cmd, u8('NL80211_ATTR_REG_INITIATOR', initiator) + u8('NL80211_ATTR_REG_TYPE', kind)
               + (text('NL80211_ATTR_REG_ALPHA2', alpha2) if alpha2 else b'')
               + (u32('NL80211_ATTR_WIPHY', wiphy) if wiphy is not None else b'')
               + (flag('NL80211_ATTR_WIPHY_SELF_MANAGED_REG') if self_managed else b''))


def watch2(nl=(), link=(), params=None, w=None, timeout_ms=30000):
    """watch() over a world whose nl80211 subscription answers NL and whose link subscription answers LINK."""
    return watch(list(nl), params, timeout_ms, fake.with_link_events(under_test(w), list(link)), under=False)


def kinds(env):
    return [e['kind'] for e in env['result']['events']]


def test_the_golden_messages_are_what_the_helpers_build():
    assert U == newlink(5, True) and W == newlink(5, False)
    assert T == iface_msg('NL80211_CMD_SET_INTERFACE', 0, 5, 'wlan1', 6)
    assert R == reg_msg(1, 0, 'US')


def test_an_interface_type_change_is_delivered_with_the_new_type():
    env, _ = watch2([(0, TW)])
    (e,) = env['result']['events']
    assert (e['kind'], e['cmd'], e['emitted_by']) == ('iface_type', 'NL80211_CMD_SET_INTERFACE', 'kernel')
    assert (e['wiphy'], e['ifindex'], e['ifname']) == (fake.WIPHY, 5, 'wlan1')
    assert e['data'] == {'iftype': 'monitor'}


def test_a_global_regulatory_change_is_delivered_with_no_wiphy():
    env, _ = watch2([(0, R)])
    (e,) = env['result']['events']
    assert (e['kind'], e['cmd'], e['emitted_by']) == ('reg_change', 'NL80211_CMD_REG_CHANGE', 'kernel')
    assert (e['wiphy'], e['ifindex'], e['ifname']) == (None, None, None)
    assert e['data'] == {'initiator': INITIATOR[1], 'type': REG_TYPE[0], 'alpha2': 'US', 'self_managed': False}
    assert 'alpha2' not in e['absent']


def test_a_regulatory_change_of_another_wiphy_is_dropped_and_this_wiphys_is_delivered():
    env, _ = watch2([(0, with_extra(R, u32('NL80211_ATTR_WIPHY', 1)))])
    assert env['ok'] and env['result']['events'] == []
    mine = reg_msg(2, 0, 'US', wiphy=fake.WIPHY, self_managed=True, cmd='NL80211_CMD_WIPHY_REG_CHANGE')
    env, _ = watch2([(0, mine)])
    (e,) = env['result']['events']
    assert (e['kind'], e['cmd'], e['wiphy']) == ('reg_change', 'NL80211_CMD_WIPHY_REG_CHANGE', fake.WIPHY)
    assert e['data'] == {'initiator': INITIATOR[2], 'type': REG_TYPE[0], 'alpha2': 'US', 'self_managed': True}


def test_a_world_domain_change_has_no_alpha2_and_says_so():
    env, _ = watch2([(0, reg_msg(1, 1))])
    (e,) = env['result']['events']
    assert e['data']['type'] == REG_TYPE[1] and e['data']['alpha2'] is None and 'alpha2' in e['absent']


def test_the_initiator_and_type_words_are_the_catalogs_for_the_vendored_names():
    # rule C3 holds the catalog's words to the vendored names
    assert M.schemas['RegInitiator']['enum'] == INITIATOR and M.schemas['RegType']['enum'] == REG_TYPE
    assert [M.uapi_word('nl80211_reg_initiator', v) for v in range(4)] == INITIATOR
    assert [M.uapi_word('nl80211_reg_type', v) for v in range(4)] == REG_TYPE


def test_an_initiator_the_vendored_names_do_not_have_reads_unknown_and_warns():
    env, _ = watch2([(0, reg_msg(9, 0, 'US'))])
    assert env['result']['events'][0]['data']['initiator'] == 'unknown:9'
    assert [x for x in env['warnings'] if 'nl80211_reg_initiator' in x and 'unknown:9' in x]


def test_a_link_change_of_the_adapters_interface_is_delivered_and_another_interfaces_dropped():
    env, _ = watch2(link=[(0, newlink(9, False)), (3, W)])
    (e,) = env['result']['events']
    assert (e['kind'], e['cmd'], e['emitted_by'], e['t_ms']) == ('link', 'RTM_NEWLINK', 'kernel', 3)
    assert (e['wiphy'], e['ifindex'], e['ifname']) == (None, 5, 'wlan1')
    assert e['data'] == {'up': False}


def test_a_new_interface_of_the_adapter_joins_the_set_so_its_link_change_arrives():
    new = iface_msg('NL80211_CMD_NEW_INTERFACE', fake.WIPHY, 6, 'mon0', 6)
    env, _ = watch2([(0, new)], [(5, newlink(6, False))])
    first, second = env['result']['events']
    assert (first['kind'], first['cmd'], first['emitted_by']) == ('iface_new', 'NL80211_CMD_NEW_INTERFACE', 'kernel')
    assert (first['ifindex'], first['ifname']) == (6, 'mon0')
    assert first['data'] == {'ifname': 'mon0', 'iftype': 'monitor'}
    assert (second['kind'], second['ifindex'], second['ifname'], second['data']) == ('link', 6, 'mon0', {'up': False})
    # without the new interface's event the same link message is none of this adapter's
    env, _ = watch2(link=[(5, newlink(6, False))])
    assert env['result']['events'] == []


def test_a_new_interface_of_another_wiphy_does_not_join_the_set():
    env, _ = watch2([(0, iface_msg('NL80211_CMD_NEW_INTERFACE', 1, 6, 'mon0', 6))], [(5, newlink(6, False))])
    assert env['ok'] and env['result']['events'] == []


def test_a_new_interface_joins_the_set_also_when_its_kind_is_not_asked_for():
    new = iface_msg('NL80211_CMD_NEW_INTERFACE', fake.WIPHY, 6, 'mon0', 6)
    env, _ = watch2([(0, new)], [(5, newlink(6, False))], params={'kinds': ['link', 'iface_type']})
    assert kinds(env) == ['link'] and env['result']['events'][0]['ifname'] == 'mon0'


def test_a_removed_interface_leaves_the_set_after_its_event():
    gone = iface_msg('NL80211_CMD_DEL_INTERFACE', fake.WIPHY, 5)
    env, _ = watch2([(0, gone)], [(5, W)])
    (e,) = env['result']['events']
    assert (e['kind'], e['cmd'], e['ifindex'], e['ifname']) == ('iface_del', 'NL80211_CMD_DEL_INTERFACE', 5, 'wlan1')
    assert e['data'] == {'ifname': None} and 'ifname' in e['absent']


def test_a_link_only_watch_also_reads_the_config_group_to_learn_interfaces_and_says_so():
    """A link message names no wiphy: only the interface set tells it apart. A link-only watch therefore joins
    the config group for the tracking (it delivers no config kind), so an interface created while the watch runs
    has its link events, and groups reports the joined group honestly."""
    new = iface_msg('NL80211_CMD_NEW_INTERFACE', fake.WIPHY, 6, 'mon0', 6)
    env, t = watch2([(0, new)], [(5, newlink(6, False))], params={'kinds': ['link']})
    r = env['result']
    assert r['groups'] == ['config'] and r['rtnetlink'] == ['RTMGRP_LINK'] and kinds(env) == ['link']
    assert t.event_groups == ['config']
    assert t.event_subs.closed is True and t.link_subs.closed is True


def test_a_channel_switch_only_watch_learns_interfaces_from_the_config_group_it_also_joins():
    """A ch_switch carries no wiphy either: without the interface set learned from the config group the switch
    of an interface created after subscribe is dropped, though its kind was asked for. The iface_new itself is
    still not delivered (not asked)."""
    new = iface_msg('NL80211_CMD_NEW_INTERFACE', fake.WIPHY, 6, 'mon0', 6)
    env, t = watch2([(0, new), (5, ch_switch(2462, ifindex=6))], params={'kinds': ['ch_switch']})
    assert kinds(env) == ['ch_switch']
    assert env['result']['groups'] == ['config', 'mlme']
    assert sorted(t.event_groups) == ['config', 'mlme']


def test_kinds_told_apart_by_wiphy_or_naming_no_interface_join_only_their_own_group():
    """The tracking is joined where the filter needs it: not for wiphy-attributed kinds, not for a regulatory
    change, which names no interface."""
    env, _ = watch2(params={'kinds': ['disconnect', 'connect', 'roam', 'mic_failure']})
    assert env['result']['groups'] == ['mlme']
    env, _ = watch2(params={'kinds': ['reg_change']})
    assert env['result']['groups'] == ['regulatory']
    env, _ = watch2(params={'kinds': ['station_new']})
    assert env['result']['groups'] == ['config', 'mlme']


def test_only_regulatory_events_join_the_regulatory_group_alone():
    env, t = watch2([(0, R)], params={'kinds': ['reg_change']})
    r = env['result']
    assert r['groups'] == ['regulatory'] and r['rtnetlink'] == [] and kinds(env) == ['reg_change']
    assert t.event_groups == ['regulatory'] and t.link_subs is None


def test_the_kinds_of_one_group_join_that_group_alone():
    env, t = watch2(params={'kinds': ['disconnect', 'connect']})
    assert env['result']['groups'] == ['mlme'] and env['result']['rtnetlink'] == []
    env, t = watch2(params={'kinds': ['iface_del']})
    assert env['result']['groups'] == ['config'] and env['result']['rtnetlink'] == []


def test_every_kind_joins_every_group_and_both_subscriptions_are_closed():
    env, t = watch2()
    r = env['result']
    assert r['groups'] == ALL_GROUPS and r['rtnetlink'] == ['RTMGRP_LINK']
    assert sorted(t.event_groups) == ALL_GROUPS
    assert t.event_subs.closed is True and t.link_subs.closed is True


def test_an_overrun_of_the_link_socket_is_counted_with_the_others():
    env, _ = watch2([(0, 'overrun')], [(2, 'overrun'), (5, W)])
    r = env['result']
    assert r['overruns'] == 2 and r['lost'] is True and kinds(env) == ['link']
    assert len([x for x in env['warnings'] if 'overrun' in x and 'lost' in x]) == 1


def test_the_two_subscriptions_are_read_in_the_order_their_messages_arrive():
    env, _ = watch2([(10, TW), (30, DW)], [(5, W), (20, U)])
    assert [(e['kind'], e['t_ms']) for e in env['result']['events']] == [
        ('link', 5), ('iface_type', 10), ('link', 20), ('disconnect', 30)]
    assert env['result']['elapsed_ms'] == 10000


def test_max_events_counts_the_events_of_both_subscriptions():
    env, _ = watch2([(10, TW)], [(5, W), (20, U)], params={'max_events': 2})
    assert kinds(env) == ['link', 'iface_type'] and env['result']['ended'] == 'max_events'


# ---- old values: the snapshot the watch reads after joining its groups ----
# What the fake's world answers for the adapter under test (the snapshot): wlan1 is a monitor interface, up, on
# 2437 MHz, width 20_noht, center 2437, no second center; the kernel's domain is 00, the adapter's own is 99.
SNAP_CHAN = {'freq': 2437, 'width': '20_noht', 'center_freq1': 2437, 'center_freq2': None}
# every kind but the polled channel: the scripted channel-switch messages move the channel the watch remembers,
# while the fake world (what a poll reads) stays where it was
NO_POLL = {'kinds': [k for k in M.schemas['EventKind']['enum'] if k != 'channel']}
TO_STATION = iface_msg('NL80211_CMD_SET_INTERFACE', fake.WIPHY, 5, 'wlan1', 2)


def ch_switch(freq, cmd='NL80211_CMD_CH_SWITCH_NOTIFY', ifindex=5):
    return msg(cmd, u32('NL80211_ATTR_IFINDEX', ifindex) + u32('NL80211_ATTR_WIPHY_FREQ', freq)
               + u32('NL80211_ATTR_CHANNEL_WIDTH', 1) + u32('NL80211_ATTR_CENTER_FREQ1', freq))


def olds(env):
    return [e['old'] for e in env['result']['events']]


def test_the_snapshot_is_what_the_world_answers():
    t = fake.FakeTransport(under_test())
    i = [m['attrs'] for m in t.nl80211('NL80211_CMD_GET_INTERFACE', {}, dump=True)
         if m['attrs']['NL80211_ATTR_IFNAME'] == 'wlan1'][0]
    assert M.uapi_word('nl80211_iftype', i['NL80211_ATTR_IFTYPE']) == 'monitor' and t.link('wlan1')['up'] is True
    assert (i['NL80211_ATTR_WIPHY_FREQ'], i['NL80211_ATTR_CENTER_FREQ1']) == (2437, 2437)
    assert M.uapi_word('nl80211_chan_width', i['NL80211_ATTR_CHANNEL_WIDTH']) == '20_noht'
    assert 'NL80211_ATTR_CENTER_FREQ2' not in i
    reg = [m['attrs'] for m in t.nl80211('NL80211_CMD_GET_REG', {}, dump=True)]
    assert [(a.get('NL80211_ATTR_WIPHY'), a['NL80211_ATTR_REG_ALPHA2']) for a in reg] == [(None, '00'),
                                                                                         (fake.WIPHY, '99')]


def test_a_type_change_carries_the_type_before_it_and_the_next_one_chains():
    env, _ = watch2([(0, TO_STATION), (5, TW)])
    first, second = env['result']['events']
    assert (first['data'], first['old']) == ({'iftype': 'station'}, {'iftype': 'monitor'})
    assert (second['data'], second['old']) == ({'iftype': 'monitor'}, {'iftype': 'station'})
    assert first['absent'] == [] and second['absent'] == []


def test_a_link_message_that_changes_nothing_is_no_event():
    env, _ = watch2(link=[(0, U)])
    assert env['ok'] and env['result']['events'] == []


def test_a_link_going_down_carries_that_it_was_up_and_the_way_back_chains():
    env, _ = watch2(link=[(0, W), (5, W), (9, U)])
    down, up = env['result']['events']
    assert (down['data'], down['old'], down['t_ms']) == ({'up': False}, {'up': True}, 0)
    assert (up['data'], up['old'], up['t_ms']) == ({'up': True}, {'up': False}, 9)


def test_the_first_link_message_of_an_interface_added_since_has_no_old_state_and_says_so():
    new = iface_msg('NL80211_CMD_NEW_INTERFACE', fake.WIPHY, 6, 'mon0', 6)
    env, _ = watch2([(0, new)], [(5, newlink(6, False)), (7, newlink(6, False)), (9, newlink(6, True))])
    assert kinds(env) == ['iface_new', 'link', 'link']
    _, first, second = env['result']['events']
    assert (first['data'], first['old'], first['absent']) == ({'up': False}, {'up': None}, ['old.up'])
    assert (second['data'], second['old'], second['absent']) == ({'up': True}, {'up': False}, [])


def test_an_interface_added_since_is_remembered_with_its_type():
    new = iface_msg('NL80211_CMD_NEW_INTERFACE', fake.WIPHY, 6, 'mon0', 6)
    env, _ = watch2([(0, new), (5, iface_msg('NL80211_CMD_SET_INTERFACE', fake.WIPHY, 6, 'mon0', 2))])
    assert olds(env) == [None, {'iftype': 'monitor'}]


def test_a_type_change_of_an_interface_the_snapshot_does_not_have_has_no_old_type_and_says_so():
    env, _ = watch2([(0, iface_msg('NL80211_CMD_SET_INTERFACE', fake.WIPHY, 77, 'wlan77', 2))])
    (e,) = env['result']['events']
    assert e['old'] == {'iftype': None} and e['absent'] == ['old.iftype']


def test_a_channel_switch_carries_the_channel_before_it_and_the_next_one_chains():
    env, _ = watch2([(0, ch_switch(2462)), (5, ch_switch(5180))], params=NO_POLL)
    first, second = env['result']['events']
    assert first['old'] == SNAP_CHAN
    assert first['data'] == {'freq': 2462, 'width': 20, 'center_freq1': 2462, 'center_freq2': None}
    assert first['absent'] == ['center_freq2', 'old.center_freq2']
    assert second['old'] == {'freq': 2462, 'width': 20, 'center_freq1': 2462, 'center_freq2': None}


def test_an_announced_channel_switch_does_not_move_the_channel_the_next_event_starts_from():
    env, _ = watch2([(0, ch_switch(2462, 'NL80211_CMD_CH_SWITCH_STARTED_NOTIFY')), (5, ch_switch(2462))],
                    params=NO_POLL)
    assert kinds(env) == ['ch_switch_started', 'ch_switch'] and olds(env) == [SNAP_CHAN, SNAP_CHAN]


def test_a_global_regulatory_change_carries_the_kernels_domain_before_it_and_chains():
    env, _ = watch2([(0, R), (5, reg_msg(1, 0, 'DE')), (9, reg_msg(0, 1)), (12, R)])
    assert olds(env) == [{'alpha2': '00'}, {'alpha2': 'US'}, {'alpha2': 'DE'}, {'alpha2': None}]
    assert [e['absent'] for e in env['result']['events']] == [[], [], ['alpha2'], ['old.alpha2']]


def test_a_regulatory_change_of_this_wiphy_carries_the_adapters_own_domain_before_it():
    mine = reg_msg(2, 0, 'US', wiphy=fake.WIPHY, cmd='NL80211_CMD_WIPHY_REG_CHANGE')
    env, _ = watch2([(0, mine), (5, R)])
    assert olds(env) == [{'alpha2': '99'}, {'alpha2': '00'}]     # each scope keeps its own line


def test_an_interface_added_after_the_snapshot_keeps_what_the_snapshot_read():
    """mon0 exists when the snapshot is read (up, on its channel) and its NEW_INTERFACE message is applied after
    it: the message adds the type the watch did not have and keeps the rest, so the queued up-message that
    repeats the already-true state is no event."""
    w = under_test()
    w['ifaces']['mon0'] = dict(w['ifaces']['wlan1'], ifindex=6)
    fake.with_link_events(w, [(5, newlink(6, True))])
    env, _ = watch([(0, iface_msg('NL80211_CMD_NEW_INTERFACE', fake.WIPHY, 6, 'mon0', 6))], w=w, under=False)
    assert env['ok']
    assert kinds(env) == ['iface_new'], env['result']['events'][1:] and env['result']['events'][1]['old']


def test_the_new_interface_message_also_keeps_the_channel_the_snapshot_read():
    """After it, a ch_switch of mon0 carries the channel the snapshot read: the message (no chandef) replaces
    nothing the watch already knew."""
    w = under_test()
    w['ifaces']['mon0'] = dict(w['ifaces']['wlan1'], ifindex=6)
    env, _ = watch([(0, iface_msg('NL80211_CMD_NEW_INTERFACE', fake.WIPHY, 6, 'mon0', 6)),
                    (5, ch_switch(2462, ifindex=6))], NO_POLL, w=w, under=False)
    (e,) = env['result']['events'][-1:]
    assert (e['kind'], e['old']) == ('ch_switch', SNAP_CHAN)


def test_a_new_interface_message_that_carries_a_chandef_moves_the_channel_the_next_event_starts_from():
    """The kernel sends the interface's chandef with it when it has one (nl80211_send_iface): an interface that
    joined after the snapshot is remembered with the channel the message gave."""
    new = msg('NL80211_CMD_NEW_INTERFACE', u32('NL80211_ATTR_WIPHY', fake.WIPHY) + u32('NL80211_ATTR_IFINDEX', 6)
              + text('NL80211_ATTR_IFNAME', 'mon0') + u32('NL80211_ATTR_IFTYPE', 6)
              + u32('NL80211_ATTR_WIPHY_FREQ', 5180) + u32('NL80211_ATTR_CHANNEL_WIDTH', 3)
              + u32('NL80211_ATTR_CENTER_FREQ1', 5210))
    env, _ = watch2([(0, new), (5, ch_switch(2462, ifindex=6))])
    assert kinds(env) == ['iface_new', 'ch_switch']
    assert olds(env)[1] == {'freq': 5180, 'width': 80, 'center_freq1': 5210, 'center_freq2': None}


def test_an_event_of_a_kind_with_no_state_has_no_old():
    env, _ = watch2([(0, DW), (1, iface_msg('NL80211_CMD_NEW_INTERFACE', fake.WIPHY, 6, 'mon0', 6)),
                     (2, iface_msg('NL80211_CMD_DEL_INTERFACE', fake.WIPHY, 6))])
    assert kinds(env) == ['disconnect', 'iface_new', 'iface_del'] and olds(env) == [None, None, None]


def test_the_snapshot_follows_a_change_whose_kind_was_not_asked_for():
    env, _ = watch2([(0, TO_STATION), (5, iface_msg('NL80211_CMD_NEW_INTERFACE', fake.WIPHY, 6, 'mon0', 6)),
                     (9, TW)], params={'kinds': ['iface_new', 'iface_type'], 'max_events': 2})
    assert kinds(env) == ['iface_type', 'iface_new']
    env, _ = watch2([(0, TO_STATION), (9, TW)], params={'kinds': ['iface_new', 'ch_switch']})
    assert env['result']['events'] == []          # the config group is joined, the type changes are not asked for
    env, _ = watch2([(0, ch_switch(2462)), (5, ch_switch(5180, 'NL80211_CMD_CH_SWITCH_STARTED_NOTIFY'))],
                    params={'kinds': ['ch_switch_started']})
    assert olds(env) == [{'freq': 2462, 'width': 20, 'center_freq1': 2462, 'center_freq2': None}]


def test_a_watch_whose_call_has_less_than_a_millisecond_left_waits_no_time(monkeypatch):
    """duration_ms is cut to the true remainder of the call's timeout_ms: a window of nothing answers empty,
    and the watch does not wait a rounded-up millisecond past the deadline the caller gave."""
    import time as _time
    import types
    frozen = _time.monotonic()
    ns = int(frozen * 10 ** 9) + 5   # a value with a fraction of a millisecond, as the real clock always has

    class LateClock(fake.FakeTransport):
        """The subscriptions' clock reads half a millisecond before the (frozen) call's deadline."""

        def nl80211_events(self, groups, clock=None):
            sub = fake.FakeTransport.nl80211_events(self, groups)
            sub.clock = lambda: ns + 30 * 10 ** 9 - 5 * 10 ** 5
            return sub

    monkeypatch.setattr(ops, 'time', types.SimpleNamespace(monotonic=lambda: frozen))
    t = LateClock(fake.with_events(under_test(), []))
    env = ops.Caller(M, ops.REGISTRY, t).call('events.watch', {'adapter': fake.PHY, 'duration_ms': 10000},
                                              timeout_ms=30000)
    assert env['ok'] and env['result']['events'] == [] and env['result']['ended'] == 'duration'
    cut = [x for x in env['warnings'] if x.startswith('duration_ms 10000 is cut to 0 ms')]
    assert len(cut) == 1, env['warnings']
    assert 'timeout_ms' in cut[0]


def calls_of(t):
    return [c for c in t.calls if c[1].endswith('multicast group') or c[1] in (
        'NL80211_CMD_GET_INTERFACE', 'NL80211_CMD_GET_REG', 'RTM_GETLINK')]


def test_the_groups_are_joined_before_the_snapshot_is_read():
    _, t = watch2([(0, TO_STATION)])
    seen = calls_of(t)
    joined = max(k for k, c in enumerate(seen) if c[1].endswith('multicast group'))
    assert ('nl80211', 'NL80211_CMD_GET_INTERFACE') in seen[joined:]
    assert ('nl80211', 'NL80211_CMD_GET_REG') in seen[joined:] and ('nl80211', 'NL80211_CMD_GET_REG') not in seen[:joined]
    assert ('rtnetlink', 'RTM_GETLINK') in seen[joined:] and ('rtnetlink', 'RTM_GETLINK') not in seen[:joined]


def test_a_message_that_arrived_while_the_snapshot_was_read_is_applied_after_it():
    # the fake delivers it at t=0, after the snapshot: its old is the snapshot's value, which here already equals
    # the new one (the change happened before the snapshot read the interface)
    env, _ = watch2([(0, TW)])
    (e,) = env['result']['events']
    assert e['t_ms'] == 0 and e['data'] == {'iftype': 'monitor'} and e['old'] == {'iftype': 'monitor'}


def test_the_snapshot_reads_only_what_the_asked_kinds_need():
    _, t = watch2(params={'kinds': ['disconnect']})
    assert ('nl80211', 'NL80211_CMD_GET_REG') not in t.calls and ('rtnetlink', 'RTM_GETLINK') not in t.calls
    _, t = watch2(params={'kinds': ['link']})
    assert ('nl80211', 'NL80211_CMD_GET_REG') not in t.calls and ('rtnetlink', 'RTM_GETLINK') in t.calls
    _, t = watch2(params={'kinds': ['reg_change']})
    assert ('nl80211', 'NL80211_CMD_GET_REG') in t.calls and ('rtnetlink', 'RTM_GETLINK') not in t.calls


def test_an_interface_that_appeared_between_the_call_and_the_join_is_in_the_set():
    class Late(fake.FakeTransport):
        """The world gains mon0 (ifindex 6) of the adapter when the watch joins its groups."""

        def nl80211_events(self, groups, clock=None):
            self.w['ifaces']['mon0'] = dict(self.w['ifaces']['wlan1'], ifindex=6, up=False)
            return fake.FakeTransport.nl80211_events(self, groups)

    w = fake.with_link_events(fake.with_events(under_test(), []), [(3, newlink(6, True))])
    t = Late(w)
    env = ops.Caller(M, ops.REGISTRY, t).call('events.watch', {'adapter': fake.PHY, 'duration_ms': 100})
    (e,) = env['result']['events']
    assert (e['kind'], e['ifindex'], e['ifname'], e['old']) == ('link', 6, 'mon0', {'up': False})


# roam: the BSS the station was linked to before it, from the snapshot's link (the GET_SCAN entry with a status,
# as station.link reads it) and each connect and disconnect since
BSS_A, BSS_B, BSS_C = '02:00:00:00:0a:01', '02:00:00:00:0b:01', '02:00:00:00:0c:01'
ASSOCIATED = M.value('nl80211_bss_status', 'NL80211_BSS_STATUS_ASSOCIATED')


def linked(bssid=None, iftype='station'):
    """The adapter under test as a station (wlan1, ifindex 5), linked to BSSID when one is given."""
    w = under_test(fake.world(iftype=iftype))
    if bssid is not None:
        fake.with_bsses(w, 'wlan1', [{'NL80211_BSS_BSSID': bssid, 'NL80211_BSS_FREQUENCY': 2437,
                                      'NL80211_BSS_BEACON_INTERVAL': 100, 'NL80211_BSS_STATUS': ASSOCIATED,
                                      'NL80211_BSS_INFORMATION_ELEMENTS': b'\x00\x04test'}])
    return w


def roam(bssid, ifindex=5):
    return msg('NL80211_CMD_ROAM', u32('NL80211_ATTR_WIPHY', fake.WIPHY) + u32('NL80211_ATTR_IFINDEX', ifindex)
               + mac('NL80211_ATTR_MAC', bssid))


def connect(bssid, status=0, timed_out=False):
    return msg('NL80211_CMD_CONNECT', u32('NL80211_ATTR_WIPHY', fake.WIPHY) + u32('NL80211_ATTR_IFINDEX', 5)
               + mac('NL80211_ATTR_MAC', bssid) + u16('NL80211_ATTR_STATUS_CODE', status)
               + (flag('NL80211_ATTR_TIMED_OUT') if timed_out else b''))


def roams(env):
    assert env['ok'] is True, env
    return [(e['data']['bssid'], e['old'], e['absent']) for e in env['result']['events'] if e['kind'] == 'roam']


def test_a_roam_carries_the_bss_the_station_was_linked_to_and_the_next_roam_chains():
    env, _ = watch([(0, roam(BSS_B)), (5, roam(BSS_C))], {'kinds': ['roam']}, w=linked(BSS_A), under=False)
    assert roams(env) == [(BSS_B, {'bssid': BSS_A}, ['req_ie', 'resp_ie']),
                          (BSS_C, {'bssid': BSS_B}, ['req_ie', 'resp_ie'])]


def test_a_connect_moves_the_link_a_roam_reads_also_when_only_roam_is_asked_for():
    env, _ = watch([(0, connect(BSS_A)), (5, roam(BSS_B))], {'kinds': ['roam']}, w=linked(), under=False)
    assert roams(env) == [(BSS_B, {'bssid': BSS_A}, ['req_ie', 'resp_ie'])]


def test_a_failed_or_timed_out_connect_is_no_link_a_roam_comes_from():
    for failed in (connect(BSS_C, status=17), connect(BSS_C, status=1, timed_out=True)):
        env, _ = watch([(0, failed), (5, roam(BSS_B))], {'kinds': ['roam']}, w=linked(BSS_A), under=False)
        assert roams(env) == [(BSS_B, {'bssid': None}, ['old.bssid', 'req_ie', 'resp_ie'])]


def test_a_disconnect_ends_the_link_a_roam_comes_from():
    env, _ = watch([(0, disconnect(wiphy=fake.WIPHY, ifindex=5)), (5, roam(BSS_B))], {'kinds': ['roam']},
                   w=linked(BSS_A), under=False)
    assert roams(env) == [(BSS_B, {'bssid': None}, ['old.bssid', 'req_ie', 'resp_ie'])]


def test_the_link_is_read_at_open_only_for_a_roam_watch_and_only_of_station_interfaces():
    _, t = watch([], {'kinds': ['roam']}, w=linked(BSS_A), under=False)
    assert t.calls.count(('nl80211', 'NL80211_CMD_GET_SCAN')) == 1
    _, t = watch([], {'kinds': ['disconnect', 'connect']}, w=linked(BSS_A), under=False)
    assert ('nl80211', 'NL80211_CMD_GET_SCAN') not in t.calls
    _, t = watch([], {'kinds': ['roam']})   # the monitor interface has no link to read
    assert ('nl80211', 'NL80211_CMD_GET_SCAN') not in t.calls


# channel: a channel set on a monitor interface, or a move by the driver, raises no nl80211 event; the watch polls
# the interfaces' channels (one GET_INTERFACE dump per interval, and one when the window ends) and reports each
# change it observed with the channel before it, marked as the SDK's poll
CH36_80 = {'freq': 5180, 'width': M.value('nl80211_chan_width', 'NL80211_CHAN_WIDTH_80'), 'center_freq1': 5210}
NEW_CHAN = {'freq': 5180, 'width': 80, 'center_freq1': 5210, 'center_freq2': None}
GET_IFACE = ('nl80211', 'NL80211_CMD_GET_INTERFACE')


class Retune(fake.FakeTransport):
    """The fake world, retuned behind the watch's back: each (t_ms, ifname, fields) of CHANGES applies to the world
    once the watch's clock has passed t_ms; nothing is sent to any multicast group."""

    def __init__(self, w, changes):
        fake.FakeTransport.__init__(self, w)
        self.changes = list(changes)

    def nl80211(self, cmd, attrs=None, dump=False):
        box = getattr(self, '_event_box', None)
        while cmd == 'NL80211_CMD_GET_INTERFACE' and box is not None and self.changes and \
                box['now'] >= box['t0'] + self.changes[0][0] * 10 ** 6:
            _, ifname, fields = self.changes.pop(0)
            self.w['ifaces'][ifname].update(fields)
        return fake.FakeTransport.nl80211(self, cmd, attrs, dump)


def polled(changes=(), params=None, nl=(), w=None):
    """One watch of the channel over W (default: the adapter under test) retuned by CHANGES."""
    w = under_test() if w is None else w
    fake.with_events(w, list(nl))
    t = Retune(w, changes)
    p = {'adapter': fake.PHY, 'duration_ms': 5000, 'kinds': ['channel'], 'channel_poll_ms': 1000}
    p.update(params or {})
    env = ops.Caller(M, ops.REGISTRY, t).call('events.watch', p, timeout_ms=30000)
    if env['ok']:
        assert _schema.validate(env['result'], M.schemas['EventWatch'], M.schemas) == []
    return env, t


def test_a_channel_set_behind_the_watch_is_reported_by_the_next_poll_with_the_channel_before_it():
    env, _ = polled([(1500, 'wlan1', CH36_80)])
    assert env['ok'] is True, env
    (e,) = env['result']['events']
    assert (e['kind'], e['t_ms'], e['wiphy'], e['ifindex'], e['ifname']) == ('channel', 2000, fake.WIPHY, 5, 'wlan1')
    assert (e['cmd'], e['emitted_by']) == ('NL80211_CMD_GET_INTERFACE', 'sdk_poll')
    assert (e['data'], e['old']) == (NEW_CHAN, SNAP_CHAN)
    assert e['absent'] == ['center_freq2', 'old.center_freq2']
    assert env['result']['channel_polls'] == 5 and env['result']['groups'] == ['config']


def test_each_poll_is_one_interface_dump_and_an_unchanged_channel_is_no_event():
    _, t0 = polled(params={'kinds': ['iface_type']})
    env, t = polled()
    assert env['result']['events'] == [] and env['result']['channel_polls'] == 5
    assert t.calls.count(GET_IFACE) == t0.calls.count(GET_IFACE) + 5
    _, t0 = polled(params={'kinds': ['iface_type'], 'duration_ms': 4500})
    env, t = polled(params={'duration_ms': 4500})
    assert env['result']['channel_polls'] == 5 and t.calls.count(GET_IFACE) == t0.calls.count(GET_IFACE) + 5


def test_a_change_after_the_last_full_interval_is_read_when_the_window_ends():
    env, _ = polled([(200, 'wlan1', CH36_80)], {'duration_ms': 500})
    (e,) = env['result']['events']
    assert (e['kind'], e['t_ms'], e['data'], e['old']) == ('channel', 500, NEW_CHAN, SNAP_CHAN)
    assert env['result']['channel_polls'] == 1


def test_the_changes_chain_and_a_channel_gone_is_a_change_with_nulls():
    env, _ = polled([(1500, 'wlan1', CH36_80), (2500, 'wlan1', {'freq': None})])
    first, second = env['result']['events']
    assert (first['t_ms'], first['data'], second['t_ms'], second['old']) == (2000, NEW_CHAN, 3000, NEW_CHAN)
    assert second['data'] == {'freq': None, 'width': None, 'center_freq1': None, 'center_freq2': None}
    assert second['absent'] == ['center_freq1', 'center_freq2', 'freq', 'old.center_freq2', 'width']


def test_a_switch_the_kernel_reported_moves_the_snapshot_so_the_poll_does_not_report_it_again():
    env, _ = polled([(100, 'wlan1', {'freq': 5180, 'width': 1, 'center_freq1': 5180})],
                    {'kinds': ['ch_switch', 'channel']}, nl=[(100, ch_switch(5180))])
    assert kinds(env) == ['ch_switch'] and env['result']['channel_polls'] == 5


CH5180 = {'freq': 5180, 'width': 1, 'center_freq1': 5180}


def test_a_poll_that_ran_before_the_switch_message_gives_one_event_with_the_channel_before_the_switch():
    """The switch lands, a poll sees it, then its CH_SWITCH_NOTIFY is read: one change is one event, the kernel's,
    and its old is the channel before the switch, not the one the poll moved the snapshot to."""
    env, _ = polled([(900, 'wlan1', CH5180)], {'kinds': ['ch_switch', 'channel']}, nl=[(1100, ch_switch(5180))])
    assert env['ok'] is True, env
    (e,) = env['result']['events']
    assert (e['kind'], e['t_ms']) == ('ch_switch', 1100) and e['emitted_by'] != 'sdk_poll'
    assert e['old'] == SNAP_CHAN and e['old'] != dict((f, e['data'][f]) for f in CHAN_FIELDS)


def test_a_poll_before_the_switch_message_keeps_its_event_when_the_watch_does_not_deliver_ch_switch():
    """A watch that reads the switch message only to keep its snapshot (channel and connect: the mlme group is
    joined) has the poll's event as the one report of the change."""
    env, _ = polled([(900, 'wlan1', CH5180)], {'kinds': ['connect', 'channel']}, nl=[(1100, ch_switch(5180))])
    (e,) = env['result']['events']
    assert (e['kind'], e['t_ms'], e['old']) == ('channel', 1000, SNAP_CHAN)


def test_a_switch_to_another_channel_than_the_poll_saw_keeps_both_events_and_chains():
    """The poll saw one change, the message reports a further one: two changes, two events, chained."""
    env, _ = polled([(900, 'wlan1', CH36_80), (1100, 'wlan1', dict(CH5180, center_freq2=None))],
                    {'kinds': ['ch_switch', 'channel']}, nl=[(1100, ch_switch(5180))])
    first, second = env['result']['events']
    assert (first['kind'], first['old'], second['kind'], second['old']) == ('channel', SNAP_CHAN, 'ch_switch',
                                                                             NEW_CHAN)


CHAN_FIELDS = ('freq', 'width', 'center_freq1', 'center_freq2')


def test_max_events_holds_when_one_poll_observes_two_changes():
    def two():
        w = under_test()
        w['ifaces']['mon0'] = dict(w['ifaces']['wlan1'], ifindex=6)
        return w
    env, _ = polled([(1500, 'wlan1', CH36_80), (1500, 'mon0', CH36_80)], {'max_events': 1}, w=two())
    assert len(env['result']['events']) == 1 and env['result']['ended'] == 'max_events'
    env, _ = polled([(1500, 'wlan1', CH36_80), (1500, 'mon0', CH36_80)], w=two())
    assert [e['ifname'] for e in env['result']['events']] == ['wlan1', 'mon0']


def test_a_poll_interval_under_the_floor_is_refused_before_anything_is_opened():
    env, t = polled(params={'channel_poll_ms': 99})
    assert env['error']['code'] == 'invalid_argument'
    assert not [c for c in t.calls if 'multicast group' in c[1]]


class RealClock(Retune):
    """The retuned world on a clock that runs as the real one does: a wait wakes a little after the time it was
    given and each interface dump takes time. The call's deadline (ops.time) reads the same clock."""
    DUMP_NS, WAKE_NS = 30 * 10 ** 6, 2 * 10 ** 6

    def nl80211(self, cmd, attrs=None, dump=False):
        out = Retune.nl80211(self, cmd, attrs, dump)
        box = getattr(self, '_event_box', None)
        if box is not None and cmd == 'NL80211_CMD_GET_INTERFACE':
            box['now'] += self.DUMP_NS
        return out

    def nl80211_events(self, groups, clock=None):
        sub = Retune.nl80211_events(self, groups)
        wait = sub.next

        def late(deadline_ns):
            part = wait(deadline_ns)
            if part is None:
                sub.now_ns += self.WAKE_NS
            return part
        sub.next = late
        return sub

    def monotonic(self):
        box = getattr(self, '_event_box', None)
        return box['now'] / 1e9 if box is not None else _real_monotonic()


def _real_monotonic():
    import time as _time
    return _time.monotonic()


def test_a_watch_cut_to_the_calls_time_keeps_time_for_its_last_poll(monkeypatch):
    """A window cut to the call's timeout_ms leaves the last channel poll time to run before the deadline: the cut
    watch answers its events with the cut warning, not timeout."""
    import types
    w = under_test()
    fake.with_events(w, [])
    t = RealClock(w, [(1500, 'wlan1', CH36_80)])
    monkeypatch.setattr(ops, 'time', types.SimpleNamespace(monotonic=t.monotonic))
    env = ops.Caller(M, ops.REGISTRY, t).call(
        'events.watch', {'adapter': fake.PHY, 'duration_ms': 10000, 'kinds': ['channel'], 'channel_poll_ms': 1000},
        timeout_ms=3000)
    assert env['ok'] is True, env.get('error')
    assert [(e['kind'], e['data']) for e in env['result']['events']] == [('channel', NEW_CHAN)]
    assert [x for x in env['warnings'] if x.startswith('duration_ms 10000 is cut to ')], env['warnings']


def test_only_a_watch_that_names_channel_polls_and_the_default_watch_neither_polls_nor_delivers_it():
    """The default watch (kinds null) is the watch of catalog 2.0: no channel poll the caller did not ask for, and
    no event of a kind a 2.0 client does not know."""
    env, _ = polled(params={'kinds': ['iface_type']})
    assert env['result']['channel_polls'] == 0
    _, t0 = polled(params={'kinds': ['iface_type']})
    env, t = polled([(1500, 'wlan1', CH36_80)], params={'kinds': None})
    assert env['ok'] is True, env
    assert env['result']['channel_polls'] == 0 and env['result']['events'] == []
    assert t.calls.count(GET_IFACE) == t0.calls.count(GET_IFACE)
    env, _ = polled([(1500, 'wlan1', CH36_80)])
    assert env['result']['channel_polls'] == 5 and kinds(env) == ['channel']
