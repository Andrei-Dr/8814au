# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""driver.doctor, adapter.list, iface.list, iface.info over the fake kernel."""
import fake
from rtl8814au import _schema, ops
from rtl8814au.manifest import load

M = load()


def call(op, args=None, w=None, **kw):
    t = fake.FakeTransport(w)
    return ops.Caller(M, ops.REGISTRY, t).call(op, args or {}, **kw)


def valid(env):
    assert env['ok'] is True, env
    assert _schema.validate(env['result'], M.methods[env['op']]['result']['schema'], M.schemas) == []
    return env['result']


def test_doctor_with_privileges():
    r = valid(call('driver.doctor'))
    assert r['capabilities'] == {'CAP_NET_ADMIN': True, 'CAP_NET_RAW': True}
    assert r['module'] == {'loaded': True, 'rtw_api': M.rtw_api, 'match': 'exact'}
    assert set(r['ops']) == set(M.methods)
    assert all(v == {'may_run': True, 'reason': None} for n, v in r['ops'].items() if n in ops.REGISTRY.ops)
    assert all(v['may_run'] is False for n, v in r['ops'].items() if n not in ops.REGISTRY.ops)
    assert r['problems'] == []


def test_doctor_names_what_is_wrong():
    w = fake.world(caps=(), rtw_api=None)
    r = valid(call('driver.doctor', w=w))
    assert r['capabilities'] == {'CAP_NET_ADMIN': False, 'CAP_NET_RAW': False}
    assert r['ops']['iface.del'] == {'may_run': False, 'reason': 'this process lacks CAP_NET_ADMIN'}
    assert r['ops']['iface.list']['may_run'] is True
    assert any('rtw_api' in p for p in r['problems'])
    assert any('CAP_NET_ADMIN' in p for p in r['problems'])


def test_doctor_without_the_module():
    w = fake.world()
    w['files'] = {k: v for k, v in w['files'].items() if not k.startswith(fake.SYS_MODULE)}
    del w['wiphys'][fake.WIPHY]
    w['ifaces'] = {k: v for k, v in w['ifaces'].items() if v['wiphy'] != fake.WIPHY}
    r = valid(call('driver.doctor', w=w))
    assert r['module'] == {'loaded': False, 'rtw_api': None, 'match': 'not_loaded'}
    assert any('not loaded' in p for p in r['problems'])


def test_adapter_list_counts_other_drivers():
    r = valid(call('adapter.list', w=fake.world(with_vif=True)))
    assert r == {'adapters': [{'wiphy': fake.WIPHY, 'phy': fake.PHY, 'interfaces': ['wlan0', 'mon0']}],
                 'other_drivers': 1}


def test_iface_list_only_this_drivers():
    r = valid(call('iface.list', w=fake.world(with_vif=True)))
    assert [i['ifname'] for i in r['interfaces']] == ['wlan0', 'mon0']
    assert r['interfaces'][0] == {'ifname': 'wlan0', 'ifindex': fake.IFINDEX, 'wiphy': fake.WIPHY, 'iftype': 'monitor',
                                  'mac': '02:00:00:00:00:01'}
    assert valid(call('iface.list', w=fake.world(iftype='station')))['interfaces'][0]['iftype'] == 'station'
    assert valid(call('iface.list', {'adapter': 'wlan0'}))['interfaces'][0]['ifname'] == 'wlan0'
    env = call('iface.list', {'adapter': 'wlan9'})
    assert env['ok'] is False and env['error']['code'] == 'not_our_driver'
    assert call('iface.list', {'adapter': 'phy7'})['error']['code'] == 'not_found'


def test_iface_info():
    # the recorded interface: a monitor set to channel 6 without HT (as `iw set channel 6` does); the driver
    # reported no power level when it was recorded; the power save request as cfg80211 gives a new interface (owed:
    # power_save) and no state: the modeled module has no power_save row
    r = valid(call('iface.info', {'ifname': 'wlan0'}))
    assert r == {'ifname': 'wlan0', 'ifindex': fake.IFINDEX, 'wiphy': fake.WIPHY, 'iftype': 'monitor',
                 'mac': '02:00:00:00:00:01',
                 'freq': 2437, 'width': '20_noht', 'center_freq1': 2437, 'tx_power_mbm': None, 'channel_max_mbm': None,
                 'power_save': None, 'power_save_requested': fake.DEFAULT_PS, 'up': True}


def test_iface_info_without_a_channel_says_null():
    # recorded: a station reports no channel
    r = valid(call('iface.info', {'ifname': 'wlan0'}, w=fake.world(iftype='station')))
    assert (r['iftype'], r['freq'], r['width'], r['center_freq1']) == ('station', None, None, None)


def test_iface_info_of_the_vif_down_reports_its_adapters_channel():
    # recorded: the monitor vif, down, reports the channel its adapter's interface is on
    r = valid(call('iface.info', {'ifname': 'mon0'}, w=fake.world(with_vif=True)))
    assert (r['freq'], r['width'], r['center_freq1'], r['up']) == (2437, '20_noht', 2437, False)


def test_iface_info_errors():
    assert call('iface.info', {'ifname': 'wlan7'})['error']['code'] == 'not_found'
    assert call('iface.info', {'ifname': 'wlan9'})['error']['code'] == 'not_our_driver'


def test_adapter_capabilities():
    w = fake.edit_wiphy(fake.world(),
                        ciphers=[0x000fac01, 0x000fac05, 0x000fac02, 0x000fac04, 0x000fac06, 0x00147201, 0x000fac09],
                        features=0x1 | 0x4, bands={0: [2412, 2437, (2484, 'disabled')], 1: [5180, 5220]})
    r = valid(call('adapter.capabilities', {'adapter': 'phy0'}, w=w))
    assert (r['wiphy'], r['phy']) == (fake.WIPHY, fake.PHY)
    assert r['iftypes'] == ['adhoc', 'station', 'ap', 'monitor', 'p2p_client', 'p2p_go']
    assert r['software_iftypes'] == ['monitor']
    assert 'NL80211_CMD_SET_CHANNEL' in r['commands']
    assert r['ciphers'] == ['WEP40', 'WEP104', 'TKIP', 'CCMP', 'AES_CMAC', 'SMS4', '00-0f-ac:9']
    assert r['features'] == ['SK_TX_STATUS', 'INACTIVITY_TIMER']
    assert r['ext_features'] == []
    # an edited wiphy without HT/VHT capabilities offers 20 MHz only
    assert r['bands'] == {'2ghz': {'freqs': [2412, 2437], 'disabled': [2484], 'widths': [20], 'flags': {}},
                          '5ghz': {'freqs': [5180, 5220], 'disabled': [], 'widths': [20], 'flags': {}}}
    assert valid(call('adapter.capabilities', {'adapter': 'wlan0'}, w=w))['phy'] == 'phy0'
    assert call('adapter.capabilities', {'adapter': 'phy1'})['error']['code'] == 'not_our_driver'


def test_adapter_capabilities_names_the_extended_features_in_index_order():
    # NL80211_ATTR_EXT_FEATURES: bit N of the byte array (byte N / 8, bit N % 8) is nl80211_ext_feature_index N;
    # a bit the vendored names lack reads unknown:<N>, with a warning
    w = fake.edit_wiphy(fake.world(), ext_features=['SET_SCAN_DWELL', 'VHT_IBSS', 250])
    env = call('adapter.capabilities', {'adapter': 'phy0'}, w=w)
    assert valid(env)['ext_features'] == ['VHT_IBSS', 'SET_SCAN_DWELL', 'unknown:250']
    assert any('nl80211_ext_feature_index value 250' in x for x in env['warnings']), env['warnings']


def test_adapter_capabilities_as_recorded():
    """A golden of ONE recording (tests/fixtures/nl80211/get_wiphy_split.json: one adapter), not the driver's truth:
    a re-recording on another adapter changes these values, not the code. The recording keeps each channel's
    frequency only (no flags, so nothing disabled); the disabled lists are read over fake.synthetic_channels."""
    r = valid(call('adapter.capabilities', {'adapter': 'phy0'}))
    assert r['ciphers'] == ['WEP40', 'WEP104', 'TKIP', 'CCMP', 'AES_CMAC']
    assert r['features'] == ['SAE', 'SCAN_FLUSH', 'ADVERTISE_CHAN_LIMITS']
    assert r['ext_features'] == []  # the recording's NL80211_ATTR_EXT_FEATURES (an older module) has no bit set
    assert {'NL80211_CMD_NEW_INTERFACE', 'NL80211_CMD_SET_INTERFACE', 'NL80211_CMD_SET_CHANNEL'} <= set(r['commands'])
    two, five = r['bands']['2ghz'], r['bands']['5ghz']
    assert two['freqs'] == list(range(2412, 2473, 5)) + [2484] and two['disabled'] == []
    assert len(five['freqs']) == 28 and five['freqs'][0] == 5180 and five['freqs'][-1] == 5885
    assert five['disabled'] == [] and five['flags'] == {}
    r = valid(call('adapter.capabilities', {'adapter': 'phy0'}, fake.synthetic_channels()))
    assert r['bands']['2ghz']['disabled'] == [2484] and r['bands']['5ghz']['disabled'] == [5560]
    assert 5560 not in r['bands']['5ghz']['freqs'] and len(r['bands']['5ghz']['freqs']) == 27
