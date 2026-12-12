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


def watch(entries, params=None, timeout_ms=30000, w=None, manifest=M):
    """One call of events.watch over a world whose next subscription answers ENTRIES; checks the result against
    the catalog's EventWatch schema and returns (envelope, transport)."""
    w = under_test(w)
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
                            'data': {'reason_code': None, 'by_ap': True}, 'absent': ['reason_code']}]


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
                 'data': {'mac': '02:00:00:00:00:07'}, 'absent': []}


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
    assert e['absent'] == ['center_freq2']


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
                 'lost': False, 'overruns': 0, 'groups': ['mlme']}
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


def test_only_the_mlme_group_is_joined_and_the_result_says_so():
    env, t = watch([])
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
