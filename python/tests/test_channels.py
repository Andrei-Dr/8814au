# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Channels, widths and their flags come from the live wiphy, never from the catalog.

The frequencies and widths below are facts of the RECORDED adapter (tests/fixtures/nl80211/get_wiphy_split.json):
the channels it lists and the widths its HT and VHT capabilities offer. A recording keeps no channel's flags,
maximum power or DFS state (they name the region it was made in, and the scrubber drops them), so the cases that
need them run over fake.synthetic_channels, made-up values that match no real domain. Another adapter or domain
changes these numbers, not the code.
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


def test_one_decoder_reads_channels_and_widths_of_the_recording():
    ch = live().channels(fake.WIPHY)
    two, five = ch['2ghz'], ch['5ghz']
    assert sorted(two['freqs']) == list(range(2412, 2473, 5)) + [2484]
    # the recording keeps no channel state: nothing disabled or flagged, no maximum, no DFS state
    for band in (two, five):
        for f, c in band['freqs'].items():
            assert (c['disabled'], c['flags'], c['max_tx_power_mbm'], c['dfs_state']) == (False, [], None, None), f
    # HT_CAPA 0x1863 has the 40 MHz bit; VHT_CAPA 0x03c051b2 is present (80) with no 160 support
    assert two['widths'] == [20, 40] and five['widths'] == [20, 40, 80]


def test_one_decoder_reads_each_channels_flags_power_and_dfs_state():
    ch = live(fake.synthetic_channels()).channels(fake.WIPHY)
    two, five = ch['2ghz'], ch['5ghz']
    assert two['freqs'][2484]['disabled'] is True and two['freqs'][2412]['disabled'] is False
    assert two['freqs'][2422]['flags'] == ['no_ir'] and two['freqs'][2412]['flags'] == []
    assert five['freqs'][5260]['flags'] == ['no_ir', 'radar'] and five['freqs'][5560]['disabled'] is True
    assert five['freqs'][5260]['dfs_state'] == 'usable' and five['freqs'][5180]['dfs_state'] is None
    assert five['freqs'][5180]['max_tx_power_mbm'] == 1500
    assert five['freqs'][5200]['max_tx_power_mbm'] == fake.SYNTHETIC_MAX_MBM


def test_capabilities_show_widths_and_flags():
    env, _ = call('adapter.capabilities', {'adapter': 'phy0'}, fake.synthetic_channels())
    assert env['ok'] is True, env
    assert _schema.validate(env['result'], M.methods['adapter.capabilities']['result']['schema'], M.schemas) == []
    b = env['result']['bands']
    assert b['5ghz']['widths'] == [20, 40, 80] and b['5ghz']['flags']['5260'] == ['no_ir', 'radar']
    assert b['5ghz']['disabled'] == [5560] and b['2ghz']['disabled'] == [2484]
    env, _ = call('adapter.capabilities', {'adapter': 'phy0'})
    assert env['result']['bands']['5ghz']['flags'] == {} and env['result']['bands']['5ghz']['disabled'] == []


def test_a_frequency_the_adapter_does_not_list_is_refused_before_sending():
    # the kernel's own answer to 2300 MHz is recorded: EINVAL "Channel is disabled" (refuse_set_channel_no_channel)
    env, t = call('iface.set_channel', {'ifname': 'wlan0', 'freq': 2300})
    e = env['error']
    assert e['code'] == 'invalid_argument' and t.sent == []
    assert '2300' in e['message'] and '2412' in e['hint'] and '5180' in e['hint']


def test_a_disabled_channel_is_an_invalid_argument_before_sending():
    # not interface state, and no op fixes it: the argument is not a channel this adapter may use now (the kernel's
    # own answer to such a channel is EINVAL), so the refusal is invalid_argument with the usable channels in the hint
    w = fake.synthetic_channels
    env, t = call('iface.set_channel', {'ifname': 'wlan0', 'freq': 2484}, w())
    assert env['error']['code'] == 'invalid_argument' and t.sent == [] and 'disabled' in env['error']['message']
    # a block one of whose channels is disabled: 5500 at 80 MHz spans 5490..5570, and 5560 is disabled
    env, t = call('iface.set_channel', {'ifname': 'wlan0', 'freq': 5500, 'width': 80}, w())
    assert env['error']['code'] == 'invalid_argument' and '5560' in env['error']['message'] and t.sent == []
    # the same channel in the recording, which keeps no channel state, is tuned
    env, t = call('iface.set_channel', {'ifname': 'wlan0', 'freq': 2484})
    assert env['ok'] is True, env


def test_a_width_the_adapter_does_not_offer_is_refused_before_sending():
    env, t = call('iface.set_channel', {'ifname': 'wlan0', 'freq': 5180, 'width': 160})
    e = env['error']
    assert e['code'] == 'invalid_argument' and t.sent == [] and '20, 40, 80' in e['hint']
    env, t = call('iface.set_channel', {'ifname': 'wlan0', 'freq': 2412, 'width': 80})
    assert env['error']['code'] == 'invalid_argument' and t.sent == []


def test_a_radar_channel_is_tuned_by_a_monitor():
    # a monitor listens; nl80211 refuses only a disabled channel there (cfg80211_chandef_usable)
    env, t = call('iface.set_channel', {'ifname': 'wlan0', 'freq': 5260, 'width': 80}, fake.synthetic_channels())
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


def _with_channels(monkeypatch, bands):
    from rtl8814au.discovery import Live as L
    monkeypatch.setattr(L, 'channels', lambda self, wiphy: bands)


def _band(freqs, widths=(20, 40, 80), flags=None, disabled=(), ht=0x1863, vht=0x03c051b2):
    flags = flags or {}
    return {'freqs': dict((f, {'disabled': f in disabled, 'flags': flags.get(f, []), 'max_tx_power_mbm': 2000})
                          for f in freqs), 'widths': list(widths), 'ht_capa': ht, 'vht_capa': vht}


def test_no_ht40_is_judged_on_the_control_channel_only(monkeypatch):
    # cfg80211_chandef_usable: NO_HT40MINUS/PLUS of the control channel, nothing of the secondary
    _with_channels(monkeypatch, {'5ghz': _band([5180, 5200], flags={5200: ['no_ht40_plus']})})
    env, t = call('iface.set_channel', {'ifname': 'wlan0', 'freq': 5180, 'width': 40})
    assert env['ok'] is True, env
    _with_channels(monkeypatch, {'5ghz': _band([5180, 5200], flags={5180: ['no_ht40_plus']})})
    env, t = call('iface.set_channel', {'ifname': 'wlan0', 'freq': 5180, 'width': 40})
    assert env['error']['code'] == 'invalid_argument' and t.sent == []


def test_a_disabled_channel_a_monitor_may_use_is_tuned(monkeypatch):
    # v6.12: CAN_MONITOR lets a monitor use a disabled channel (_cfg80211_chandef_usable(..., CAN_MONITOR))
    _with_channels(monkeypatch, {'5ghz': _band([5180], disabled=[5180], flags={5180: ['can_monitor']})})
    env, _ = call('iface.set_channel', {'ifname': 'wlan0', 'freq': 5180})
    assert env['ok'] is True, env


def test_20_mhz_without_ht_is_sent_as_no_ht(monkeypatch):
    _with_channels(monkeypatch, {'5ghz': _band([5180], widths=(20,), ht=None, vht=None)})
    env, t = call('iface.set_channel', {'ifname': 'wlan0', 'freq': 5180})
    assert env['ok'] is True and t.sent[0]['attrs']['NL80211_ATTR_CHANNEL_WIDTH'] == \
        M.value('nl80211_chan_width', 'NL80211_CHAN_WIDTH_20_NOHT')


def test_no_40_when_the_adapter_is_40_mhz_intolerant():
    from rtl8814au.discovery import Live as L

    class W(L):
        def wiphys(self):
            return {85: {'NL80211_ATTR_WIPHY_BANDS': {1: {'NL80211_BAND_ATTR_HT_CAPA': 0x1863 | 0x4000,
                                                          'NL80211_BAND_ATTR_FREQS': []}}}}
    assert W(fake.FakeTransport(), M).channels(85)['5ghz']['widths'] == [20]


def test_a_width_iface_info_reports_can_be_written_back():
    # the recorded wlan0 reads 2437 MHz, width "20_noht": that read (or a previous) is a valid request
    env, _ = call('iface.info', {'ifname': 'wlan0'})
    info = env['result']
    assert info['width'] == '20_noht'
    env, t = call('iface.set_channel', {'ifname': 'wlan0', 'freq': info['freq'], 'width': info['width']})
    assert env['ok'] is True and env['changed'] is False and t.sent == []
    env, t = call('iface.set_channel', {'ifname': 'wlan0', 'freq': 2412, 'width': '20_noht'})
    assert env['ok'] is True and t.sent[0]['attrs']['NL80211_ATTR_CHANNEL_WIDTH'] == \
        M.value('nl80211_chan_width', 'NL80211_CHAN_WIDTH_20_NOHT')
    env, t = call('iface.set_channel', {'ifname': 'wlan0', 'freq': 5180, 'width': '80'})
    assert env['ok'] is True and env['result']['width'] == 80


def test_a_width_word_this_op_cannot_set_is_refused_before_sending():
    env, t = call('iface.set_channel', {'ifname': 'wlan0', 'freq': 5180, 'width': '80p80'})
    assert env['error']['code'] == 'invalid_argument' and t.sent == [] and 'center' in env['error']['message']
    env, t = call('iface.set_channel', {'ifname': 'wlan0', 'freq': 5180, 'width': 'wide'})
    assert env['error']['code'] == 'invalid_argument' and t.sent == []


def _widths(band, attrs):
    """The widths channels() offers for one band of a wiphy with ATTRS (nl80211_band_attr names)."""
    from rtl8814au.discovery import Live as L

    class W(L):
        def wiphys(self):
            return {85: {'NL80211_ATTR_WIPHY_BANDS': {M.value('nl80211_band', band): dict(
                attrs, NL80211_BAND_ATTR_FREQS=[])}}}
    key = band[len('NL80211_BAND_'):].lower()
    return W(fake.FakeTransport(), M).channels(85)[key]['widths']


def _mcs_set(tx_highest):
    # IEEE 802.11-2020, the VHT Supported MCS and NSS Set field: Rx MCS map, Rx highest, Tx MCS map, Tx highest (with B13 the ext-NSS bit)
    return bytes(6) + tx_highest.to_bytes(2, 'little')


def test_160_as_cfg80211_chandef_usable_counts_it():
    vht = 'NL80211_BAND_ATTR_VHT_CAPA'
    five = 'NL80211_BAND_5GHZ'
    assert 160 in _widths(five, {vht: 0x1 << 2})                      # Supported Channel Width Set 1: 160
    assert 160 in _widths(five, {vht: 0x2 << 2})                      # 2: 160 and 80+80
    assert 160 not in _widths(five, {vht: 0x3 << 2})                  # 3 is reserved: no 160
    ext = 0x1 << 30                                                   # Extended NSS BW Support, nonzero
    assert 160 not in _widths(five, {vht: ext, 'NL80211_BAND_ATTR_VHT_MCS_SET': _mcs_set(0)})
    assert 160 in _widths(five, {vht: ext, 'NL80211_BAND_ATTR_VHT_MCS_SET': _mcs_set(1 << 13)})


def test_6ghz_widths_need_no_ht_or_vht_capability():
    # cfg80211_chandef_usable checks HT and VHT capabilities on 2.4 and 5 GHz only
    assert _widths('NL80211_BAND_6GHZ', {}) == [20, 40, 80, 160]
