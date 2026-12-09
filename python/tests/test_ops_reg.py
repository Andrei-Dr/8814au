# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""reg.get and reg.set over the fake kernel: what the kernel has in force, read back, never what was asked.

The adapter's channels are the recorded split wiphy dump; the regulatory domains are modeled (tests/owed.json
get_reg, req_set_reg) until GET_REG is recorded."""
import fake
from rtl8814au import _schema, ops
from rtl8814au.manifest import load

M = load()


def caller(w=None):
    t = fake.FakeTransport(w)
    return ops.Caller(M, ops.REGISTRY, t), t


def valid(env):
    assert env['ok'] is True, env
    assert _schema.validate(env['result'], M.methods[env['op']]['result']['schema'], M.schemas) == []
    return env['result']


def by_freq(adapter):
    return dict((c['freq'], c) for c in adapter['channels'])


def test_reg_get_reads_the_global_domain_and_each_adapter():
    c, t = caller()
    r = valid(c.call('reg.get'))
    g = r['global']
    assert g['alpha2'] == '00' and g['dfs_region'] == 'unset' and len(g['rules']) == 8
    assert g['rules'][4] == {'start_khz': 5250000, 'end_khz': 5330000, 'max_bw_khz': 80000,
                             'max_ant_gain_mbi': 600, 'max_eirp_mbm': 2000, 'cac_ms': 0,
                             'flags': ['dfs', 'no_ir', 'auto_bw']}
    assert [(a['phy'], a['wiphy']) for a in r['adapters']] == [(fake.PHY, fake.WIPHY)]
    a = r['adapters'][0]
    assert a['self_managed'] is False
    assert a['regdomain']['alpha2'] == '99' and a['regdomain']['rules'][2]['flags'] == ['no_ir']
    # the recorded channels, as the kernel had them on the recorded adapter
    ch = by_freq(a)
    assert ch[5700] == {'freq': 5700, 'flags': ['no_ir', 'radar'], 'max_tx_power_mbm': 2600, 'dfs_state': 'usable',
                        'dfs_cac_ms': None}
    assert ch[5885]['flags'] == ['disabled'] and ch[5885]['max_tx_power_mbm'] == 3000
    assert [c['freq'] for c in a['channels']] == sorted(ch)
    assert t.sent == []


def test_reg_get_channels_come_from_the_one_channel_decoder(monkeypatch):
    # every flag attribute the map types reaches the result (no hand list of flags), disabled first
    from rtl8814au.discovery import Live
    bands = {'5ghz': {'freqs': {5180: {'disabled': True, 'flags': ['no_ir', 'can_monitor'], 'max_tx_power_mbm': 2300,
                                       'dfs_state': None, 'dfs_cac_ms': None}},
                      'widths': [20], 'ht_capa': None, 'vht_capa': None}}
    monkeypatch.setattr(Live, 'channels', lambda self, wiphy: bands)
    c, _ = caller()
    ch, = valid(c.call('reg.get'))['adapters'][0]['channels']
    assert ch == {'freq': 5180, 'flags': ['disabled', 'no_ir', 'can_monitor'], 'max_tx_power_mbm': 2300,
                  'dfs_state': None, 'dfs_cac_ms': None}


def test_reg_get_names_the_dfs_region():
    w = fake.world()
    w['reg']['global'] = w['reg']['domains']['DE']
    r = valid(caller(w)[0].call('reg.get'))
    assert r['global']['alpha2'] == 'DE' and r['global']['dfs_region'] == 'etsi'


def test_a_rule_flag_no_name_covers_is_reported_not_dropped():
    w = fake.world()
    w['reg']['global']['NL80211_ATTR_REG_RULES'][0]['NL80211_ATTR_REG_RULE_FLAGS'] = 0x100 | (1 << 30)
    r = valid(caller(w)[0].call('reg.get'))
    assert r['global']['rules'][0]['flags'] == ['bit8', 'bit30']


def test_reg_get_for_one_adapter():
    r = valid(caller()[0].call('reg.get', {'adapter': 'wlan0'}))
    assert [a['phy'] for a in r['adapters']] == [fake.PHY]


def test_reg_get_of_another_drivers_adapter_is_refused():
    env = caller()[0].call('reg.get', {'adapter': 'phy1'})
    assert env['ok'] is False and env['error']['code'] == 'not_our_driver'


def test_reg_get_of_a_wiphy_with_no_domain_of_its_own():
    w = fake.world()
    del w['reg']['wiphy'][fake.WIPHY]
    r = valid(caller(w)[0].call('reg.get'))
    assert r['adapters'][0]['regdomain'] is None


def test_reg_get_needs_no_privilege():
    r = valid(caller(fake.world(caps=()))[0].call('reg.get'))
    assert r['global']['alpha2'] == '00'
