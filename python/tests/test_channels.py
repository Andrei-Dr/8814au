# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Channels, widths and their flags come from the live wiphy, never from the catalog (decision 44).

Every expectation below is a fact of the RECORDED adapter (tests/fixtures/nl80211/get_wiphy_split.json, one
adapter in one regulatory domain): its frequencies, the flags the kernel sent with each, and the widths its HT and
VHT capabilities offer. Another adapter or domain changes these numbers, not the code.
"""
import fake
from rtl8814au import _schema, ops
from rtl8814au.discovery import Live
from rtl8814au.manifest import load

M = load()


def live(w=None):
    return Live(fake.FakeTransport(w), M)


def call(op, args, w=None, **kw):
    t = fake.FakeTransport(w if w is not None else fake.world())
    return ops.Caller(M, ops.REGISTRY, t).call(op, args, **kw), t


def test_one_decoder_reads_channels_flags_and_widths():
    ch = live().channels(fake.WIPHY)
    two, five = ch['2ghz'], ch['5ghz']
    assert sorted(two['freqs']) == list(range(2412, 2473, 5)) + [2484]
    assert two['freqs'][2484]['disabled'] is True and two['freqs'][2412]['disabled'] is False
    assert two['freqs'][2467]['flags'] == ['no_ir']
    assert five['freqs'][5260]['flags'] == ['no_ir', 'radar'] and five['freqs'][5720]['disabled'] is True
    assert five['freqs'][5180]['max_tx_power_mbm'] == 2300
    # HT_CAPA 0x1863 has the 40 MHz bit; VHT_CAPA 0x03c051b2 is present (80) with no 160 support
    assert two['widths'] == [20, 40] and five['widths'] == [20, 40, 80]


def test_capabilities_show_widths_and_flags():
    env, _ = call('adapter.capabilities', {'adapter': 'phy0'})
    assert env['ok'] is True, env
    assert _schema.validate(env['result'], M.methods['adapter.capabilities']['result']['schema'], M.schemas) == []
    b = env['result']['bands']
    assert b['5ghz']['widths'] == [20, 40, 80] and b['5ghz']['flags']['5260'] == ['no_ir', 'radar']


def test_a_frequency_the_adapter_does_not_list_is_refused_before_sending():
    # the kernel's own answer to 2300 MHz is recorded: EINVAL "Channel is disabled" (refuse_set_channel_no_channel)
    env, t = call('iface.set_channel', {'ifname': 'wlan0', 'freq': 2300})
    e = env['error']
    assert e['code'] == 'invalid_argument' and t.sent == []
    assert '2300' in e['message'] and '2412' in e['hint'] and '5180' in e['hint']


def test_a_disabled_channel_is_wrong_state_before_sending():
    env, t = call('iface.set_channel', {'ifname': 'wlan0', 'freq': 2484})
    assert env['error']['code'] == 'wrong_state' and t.sent == [] and 'disabled' in env['error']['message']
    # a block one of whose channels is disabled: 5700 at 80 MHz spans 5680..5740, and 5720 is disabled
    env, t = call('iface.set_channel', {'ifname': 'wlan0', 'freq': 5700, 'width': 80})
    assert env['error']['code'] == 'wrong_state' and '5720' in env['error']['message'] and t.sent == []


def test_a_width_the_adapter_does_not_offer_is_refused_before_sending():
    env, t = call('iface.set_channel', {'ifname': 'wlan0', 'freq': 5180, 'width': 160})
    e = env['error']
    assert e['code'] == 'invalid_argument' and t.sent == [] and '20, 40, 80' in e['hint']
    env, t = call('iface.set_channel', {'ifname': 'wlan0', 'freq': 2412, 'width': 80})
    assert env['error']['code'] == 'invalid_argument' and t.sent == []


def test_a_radar_channel_is_tuned_by_a_monitor():
    # a monitor listens; nl80211 refuses only a disabled channel there (cfg80211_chandef_usable)
    env, t = call('iface.set_channel', {'ifname': 'wlan0', 'freq': 5260, 'width': 80})
    assert env['ok'] is True, env
    assert any('radar' in x for x in env['warnings'])


def test_the_schemas_carry_no_hand_range():
    p = dict((x['name'], x['schema']) for x in M.methods['iface.set_channel']['params'])
    freq = _schema.resolve(p['freq'], M.schemas)
    assert 'minimum' not in freq and 'maximum' not in freq and 'enum' not in p['width']


def test_set_type_takes_any_nl80211_type_and_the_adapter_judges_it():
    p = dict((x['name'], x['schema']) for x in M.methods['iface.set_type']['params'])
    assert p['iftype'] == {'$ref': '#/components/schemas/Iftype'}
    env, t = call('iface.set_type', {'ifname': 'wlan0', 'iftype': 'mesh_point'}, allow=['disruptive'])
    e = env['error']
    assert e['code'] == 'unsupported' and t.sent == []
    assert 'p2p_go' in e['message'] and 'station' in e['message'], e['message']


def test_monitor_flags_are_the_kernels_names_judged_by_what_the_driver_reads():
    flag = _schema.resolve({'$ref': '#/components/schemas/MonitorFlag'}, M.schemas)
    assert flag['enum'] == ['fcsfail', 'plcpfail', 'control', 'other_bss', 'cook_frames', 'active']
    env, t = call('iface.set_monitor_flags', {'ifname': 'wlan0', 'flags': ['plcpfail']})
    e = env['error']
    assert e['code'] == 'unsupported' and t.sent == [] and 'plcpfail' in e['message']
