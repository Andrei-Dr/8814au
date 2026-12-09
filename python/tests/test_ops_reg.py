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
                             'max_ant_gain_mbi': 600, 'max_eirp_mbm': 2000, 'max_psd_dbm_mhz': None, 'cac_ms': 0,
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


def test_a_rule_reports_its_power_spectral_density():
    w = fake.world()
    w['reg']['global']['NL80211_ATTR_REG_RULES'].append(dict(
        fake.reg_rule(5945, 6425, 320, 0, 24, 0x100000), NL80211_ATTR_POWER_RULE_PSD=-1))
    rules = valid(caller(w)[0].call('reg.get'))['global']['rules']
    assert rules[-1]['flags'] == ['psd'] and rules[-1]['max_psd_dbm_mhz'] == -1
    assert rules[0]['max_psd_dbm_mhz'] is None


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


PER = ['persistent']
HINT = [{'cmd': 'NL80211_CMD_REQ_SET_REG', 'attrs': {'NL80211_ATTR_REG_ALPHA2': 'DE'}}]


def fast(monkeypatch, poll=0.0, settle=None):
    from rtl8814au import op_reg
    monkeypatch.setattr(op_reg, 'POLL_S', poll)
    if settle is not None:
        monkeypatch.setattr(op_reg, 'SETTLE_S', settle)


def test_reg_set_waits_for_the_kernel_and_reads_back(monkeypatch):
    fast(monkeypatch)
    c, t = caller()
    before = by_freq(valid(c.call('reg.get'))['adapters'][0])
    env = c.call('reg.set', {'alpha2': 'US'}, allow=PER)
    r = valid(env)
    assert t.sent == [{'cmd': 'NL80211_CMD_REQ_SET_REG', 'attrs': {'NL80211_ATTR_REG_ALPHA2': 'US'}}]
    assert r['requested'] == 'US' and r['in_force'] is True
    assert r['global']['alpha2'] == 'US' and r['global']['dfs_region'] == 'fcc'
    assert env['changed'] is True and env['previous'] == {'alpha2': '00'}
    # the kernel's power limits followed the domain; the driver kept its channel plan's flags, and the result says so
    after = by_freq(r['adapters'][0])
    # each channel inside a rule of the domain read back: min(the driver's custom domain's EIRP, the rule's EIRP)
    def eirp(rules, f):
        return [x for x in rules if x['start_khz'] <= (f - 10) * 1000 and (f + 10) * 1000 <= x['end_khz']][0][
            'max_eirp_mbm']
    for f in (5180, 5700):
        assert after[f]['max_tx_power_mbm'] == min(eirp(r['adapters'][0]['regdomain']['rules'], f),
                                                   eirp(r['global']['rules'], f)), f
    assert any(after[f]['max_tx_power_mbm'] != before[f]['max_tx_power_mbm'] for f in before)
    assert [(f, c['flags']) for f, c in sorted(after.items())] == [(f, c['flags']) for f, c in sorted(before.items())]
    assert any('channel flags of %s did not change' % fake.PHY in x and 'rtw_country_code' in x
               for x in env['warnings'])


def test_reg_set_with_a_driver_that_applies_the_country_to_its_plan(monkeypatch):
    fast(monkeypatch)
    w = fake.world()
    w['reg_flags'] = {'DE': {5180: ['NO_IR']}}
    env = caller(w)[0].call('reg.set', {'alpha2': 'DE'}, allow=PER)
    assert by_freq(valid(env)['adapters'][0])[5180]['flags'] == ['no_ir']
    assert env['warnings'] == []


def test_reg_set_of_the_domain_in_force_still_sends_the_hint(monkeypatch):
    fast(monkeypatch, settle=0.01)
    c, t = caller()
    env = c.call('reg.set', {'alpha2': '00'}, allow=PER)
    r = valid(env)
    assert t.sent == [{'cmd': 'NL80211_CMD_REQ_SET_REG', 'attrs': {'NL80211_ATTR_REG_ALPHA2': '00'}}]
    assert r['in_force'] is True and env['changed'] is None and env['previous'] == {'alpha2': '00'}
    # the kernel drops a hint for the country in force (ALREADY_SET, __reg_process_hint_user): it records nothing
    w, = env['warnings']
    assert 'in force already' in w and 'already set' in w and 'record' not in w


def test_reg_set_that_the_kernel_drops_says_so_with_the_domain_in_force(monkeypatch):
    fast(monkeypatch, poll=0.001)
    w = fake.world()
    w['reg']['ignore'] = True
    c, t = caller(w)
    Clock(monkeypatch, t)
    env = c.call('reg.set', {'alpha2': 'DE'}, allow=PER, timeout_ms=400)
    r = valid(env)
    assert r['in_force'] is False and r['global']['alpha2'] == '00'
    assert env['changed'] is None and env['previous'] == {'alpha2': '00'}
    assert any('still 00' in x and 'DE' in x and 'reg.get' in x for x in env['warnings'])
    assert t.sent == HINT


def test_reg_set_answered_with_another_domain_says_so(monkeypatch):
    fast(monkeypatch)
    w = fake.world()
    w['reg']['domains']['DE'] = dict(w['reg']['domains']['DE'], NL80211_ATTR_REG_ALPHA2='98')
    env = caller(w)[0].call('reg.set', {'alpha2': 'DE'}, allow=PER)
    r = valid(env)
    assert r['in_force'] is False and r['global']['alpha2'] == '98' and env['changed'] is True
    assert any('98' in x and 'DE' in x and 'intersected' in x for x in env['warnings'])


def test_reg_set_sees_a_change_that_keeps_the_alpha2(monkeypatch):
    # an intersection replaced by another one: 98 again, with other rules
    fast(monkeypatch)
    w = fake.world()
    w['reg']['global'] = dict(w['reg']['domains']['DE'], NL80211_ATTR_REG_ALPHA2='98')
    w['reg']['domains']['US'] = dict(w['reg']['domains']['US'], NL80211_ATTR_REG_ALPHA2='98')
    env = caller(w)[0].call('reg.set', {'alpha2': 'US'}, allow=PER)
    r = valid(env)
    assert env['changed'] is True and r['global']['alpha2'] == '98' and r['in_force'] is False
    assert r['global']['dfs_region'] == 'fcc'


def test_reg_set_refuses_what_is_no_country():
    c, t = caller()
    for a2 in ('us', 'USA', '1A', ''):
        env = c.call('reg.set', {'alpha2': a2}, allow=PER)
        assert env['error']['code'] == 'invalid_argument', a2
    assert t.sent == []


def test_reg_set_needs_allow_persistent_and_cap_net_admin():
    c, t = caller()
    env = c.call('reg.set', {'alpha2': 'DE'})
    assert env['error']['code'] == 'invalid_argument' and 'persistent' in env['error']['message'] and t.sent == []
    c, t = caller(fake.world(caps=()))
    env = c.call('reg.set', {'alpha2': 'DE'}, allow=PER)
    assert env['error']['code'] == 'permission' and t.sent == []


def test_reg_set_dry_run_sends_nothing():
    c, t = caller()
    env = c.call('reg.set', {'alpha2': 'DE'}, dry_run=True)
    assert env['ok'] is True and env['result'] is None
    assert t.sent == [] and env['would_send'] == [dict(HINT[0], kind='nl80211')]
    assert env['previous'] == {'alpha2': '00'} and env['changed'] is None


def test_reg_set_whose_time_runs_out_in_the_read_back_keeps_previous(monkeypatch):
    from rtl8814au import op_reg
    from rtl8814au.errors import Rtl8814auError
    fast(monkeypatch)
    calls = []
    real = op_reg.read

    def slow(ctx, wiphys, live=None):
        calls.append(1)
        if len(calls) > 1:
            raise Rtl8814auError('timeout', 'the op ran past its timeout', retryable=True)
        return real(ctx, wiphys, live)

    monkeypatch.setattr(op_reg, 'read', slow)
    c, t = caller()
    env = c.call('reg.set', {'alpha2': 'US'}, allow=PER)
    r = valid(env)
    assert t.sent == [{'cmd': 'NL80211_CMD_REQ_SET_REG', 'attrs': {'NL80211_ATTR_REG_ALPHA2': 'US'}}]
    assert env['previous'] == {'alpha2': '00'} and env['changed'] is True
    assert r['global']['alpha2'] == 'US' and r['in_force'] is True and r['adapters'] == []
    assert any('time ran out' in x and 'reg.get' in x for x in env['warnings'])


class Clock(object):
    """time.monotonic and time.sleep on a clock that only sleeps and the transport's calls advance (READ_S per
    nl80211, ethtool or file call), so a case that ends on the op's wait does not depend on the box's load."""
    READ_S = 0.004

    def __init__(self, monkeypatch, transport):
        import time
        self.now = 1000.0
        monkeypatch.setattr(time, 'monotonic', lambda: self.now)
        monkeypatch.setattr(time, 'sleep', self.sleep)
        for name in ('nl80211', 'ethtool_stats', 'read', 'realpath', 'listdir'):
            monkeypatch.setattr(transport, name, self.timed(getattr(transport, name)))

    def timed(self, real):
        def call(*a, **kw):
            self.now += self.READ_S
            return real(*a, **kw)
        return call

    def sleep(self, s):
        assert s >= 0
        self.now += s


def test_reg_set_with_the_real_poll_and_a_short_timeout_still_reads_the_adapters_back(monkeypatch):
    # the real POLL_S; a hint the kernel drops: the wait ends where the read-back still fits (the poll's sleep never
    # runs past that point), so the result has the adapters read back, previous, and no time-ran-out warning
    for ms in (60, 100, 140, 150, 200, 260):
        w = fake.world()
        w['reg']['ignore'] = True
        c, t = caller(w)
        Clock(monkeypatch, t)
        env = c.call('reg.set', {'alpha2': 'DE'}, allow=PER, timeout_ms=ms)
        r = valid(env)
        assert env['previous'] == {'alpha2': '00'} and env['changed'] is None, (ms, env)
        assert [a['phy'] for a in r['adapters']] == [fake.PHY], (ms, env['warnings'])
        assert not any('time ran out' in x for x in env['warnings']), (ms, env['warnings'])


def test_reg_set_power_on_2ghz_stays_under_the_drivers_custom_domain(monkeypatch):
    # wiphy_apply_custom_regulatory() sets each channel's max_power from the driver's own domain (99) before
    # wiphy_register copies it to orig_mpwr, so a 30 dBm country leaves 2.4 GHz at the custom rule's EIRP
    fast(monkeypatch)
    w = fake.world()
    custom = w['reg']['wiphy'][fake.WIPHY]['NL80211_ATTR_REG_RULES']
    us = w['reg']['domains']['US']['NL80211_ATTR_REG_RULES']
    r = valid(caller(w)[0].call('reg.set', {'alpha2': 'US'}, allow=PER))
    ch = by_freq(r['adapters'][0])
    assert ch[2412]['max_tx_power_mbm'] == min(custom[0]['NL80211_ATTR_POWER_RULE_MAX_EIRP'],
                                               us[0]['NL80211_ATTR_POWER_RULE_MAX_EIRP'])


def test_reg_set_00_brings_back_the_world_domain(monkeypatch):
    fast(monkeypatch)
    w = fake.world()
    c, t = caller(w)
    assert valid(c.call('reg.set', {'alpha2': 'DE'}, allow=PER))['global']['alpha2'] == 'DE'
    env = c.call('reg.set', {'alpha2': '00'}, allow=PER)
    r = valid(env)
    assert r['global']['alpha2'] == '00' and r['in_force'] is True and env['changed'] is True
    assert env['previous'] == {'alpha2': 'DE'}
