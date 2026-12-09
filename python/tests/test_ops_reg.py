# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""reg.get and reg.set over the fake kernel: what the kernel has in force, read back, never what was asked.

The adapter's channels are the recorded split wiphy dump; the regulatory domains are modeled (tests/owed.json
get_reg, req_set_reg) until GET_REG is recorded."""
import copy

import fake
from rtl8814au import _schema, ops
from rtl8814au.manifest import load

M = load()

# the plan rows and the user-hint parameter as the driver's facts generator writes them (api/counters.json and
# api/params.json of a tree with the driver's user-hint change); a manifest whose facts lack them reads no plan
PLAN_FACTS = {
    'counters': [{'name': 'reg_chplan', 'guard': [], 'kind': 'gauge', 'scope': 'device', 'unit': 'code',
                  'domain': 'policy', 'doc': "the channel plan in force: Realtek's channel plan ID"},
                 {'name': 'reg_country', 'guard': [], 'kind': 'gauge', 'scope': 'device', 'unit': 'code',
                  'domain': 'policy', 'doc': 'the country whose channel plan is in force: its two letters as one '
                  'number, the first times 256 plus the second; 0 when the plan was chosen by its ID'}],
    'params': [{'name': 'rtw_regd_user_hint', 'type': 'int', 'perm': '0644', 'array': None,
                'file': 'os_dep/linux/os_intfs.c', 'guard': [], 'default': '1', 'build_option': None, 'live': True,
                'read_after_load': True, 'doc': "1 = the system's country (iw reg set, a supplicant's country=) "
                'selects the channel plan, 00 brings back the loaded one; 0 = it does not (see above)'}]}


def manifest(facts=True, regplan=None):
    """M with the plan facts (FACTS True) or without them, and REGPLAN as its catalog's x-regplan when given."""
    m = copy.copy(M)
    m.counters = dict(M.counters, counters=[c for c in M.counters['counters']
                                            if c['name'] not in ('reg_chplan', 'reg_country')]
                      + (PLAN_FACTS['counters'] if facts else []))
    m.params = dict(M.params, params=[p for p in M.params['params'] if p['name'] != 'rtw_regd_user_hint']
                    + (PLAN_FACTS['params'] if facts else []))
    if regplan is not None:
        m.catalog = dict(M.catalog, **{'x-regplan': regplan})
    return m


MP = manifest()


def caller(w=None, m=MP):
    t = fake.FakeTransport(w)
    return ops.Caller(m, ops.REGISTRY, t), t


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
    # the recorded channels carry their frequencies only (a recording keeps no channel state)
    ch = by_freq(a)
    assert ch[5700] == {'freq': 5700, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}
    assert [c['freq'] for c in a['channels']] == sorted(ch)
    assert t.sent == []
    # each channel's flags, maximum and DFS state, over the synthetic channel state
    c, t = caller(fake.synthetic_channels())
    ch = by_freq(valid(c.call('reg.get'))['adapters'][0])
    assert ch[5260] == {'freq': 5260, 'flags': ['no_ir', 'radar'], 'max_tx_power_mbm': fake.SYNTHETIC_MAX_MBM,
                        'dfs_state': 'usable', 'dfs_cac_ms': None}
    assert ch[5560]['flags'] == ['disabled'] and ch[5560]['max_tx_power_mbm'] is None
    assert ch[5180]['max_tx_power_mbm'] == 1500 and t.sent == []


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
    assert others(env) == []  # a module without the plan rows: only the warning that says so
    assert len(plan_null(env)) == 1


def test_reg_set_of_the_domain_in_force_still_sends_the_hint(monkeypatch):
    fast(monkeypatch, settle=0.01)
    c, t = caller()
    env = c.call('reg.set', {'alpha2': '00'}, allow=PER)
    r = valid(env)
    assert t.sent == [{'cmd': 'NL80211_CMD_REQ_SET_REG', 'attrs': {'NL80211_ATTR_REG_ALPHA2': '00'}}]
    assert r['in_force'] is True and env['changed'] is None and env['previous'] == {'alpha2': '00'}
    # the kernel drops a hint for the country in force (ALREADY_SET, __reg_process_hint_user): it records nothing
    w, = others(env)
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

    def __init__(self, monkeypatch, transport, costs=None):
        import time
        self.now = 1000.0
        self.sleeps = []  # the clock at the end of each sleep
        monkeypatch.setattr(time, 'monotonic', lambda: self.now)
        monkeypatch.setattr(time, 'sleep', self.sleep)
        for name in ('nl80211', 'ethtool_stats', 'read', 'realpath', 'listdir'):
            cost = (costs or {}).get(name, self.READ_S)
            monkeypatch.setattr(transport, name, self.timed(getattr(transport, name), cost))

    def timed(self, real, cost):
        def call(*a, **kw):
            self.now += cost
            return real(*a, **kw)
        return call

    def sleep(self, s):
        assert s >= 0
        self.now += s
        self.sleeps.append(self.now)


def test_reg_set_with_the_real_poll_and_a_short_timeout_still_reads_the_adapters_back(monkeypatch):
    # the real POLL_S; a hint the kernel drops: the wait ends where the read-back still fits (the poll's sleep never
    # runs past that point), so a hint that is sent has the adapters read back, previous, and no time-ran-out warning;
    # one too short for that sends nothing
    sent = []
    for ms in (60, 100, 140, 150, 200, 260):
        w = fake.world()
        w['reg']['ignore'] = True
        c, t = caller(w)
        Clock(monkeypatch, t)
        env = c.call('reg.set', {'alpha2': 'DE'}, allow=PER, timeout_ms=ms)
        if not t.sent:
            assert env['error']['code'] == 'timeout', (ms, env)
            continue
        sent.append(ms)
        r = valid(env)
        assert env['previous'] == {'alpha2': '00'} and env['changed'] is None, (ms, env)
        assert [a['phy'] for a in r['adapters']] == [fake.PHY], (ms, env['warnings'])
        assert not any('time ran out' in x for x in env['warnings']), (ms, env['warnings'])
    assert sent and sent == [ms for ms in (60, 100, 140, 150, 200, 260) if ms >= sent[0]]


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


# the channel plan rows of a module whose reg notifier takes a user's country into its plan (owed: reg_plan_rows);
# plan ids here are opaque numbers of the fake's plan table, never asserted as facts of any driver
PLANS = {'US': 0x76, 'DE': 0x5e}
LOAD = 0x7f


def rows(**kw):
    return fake.with_plan_rows(fake.world(), LOAD, PLANS, **kw)


def test_reg_get_reports_the_plan_in_force_from_the_rows():
    r = valid(caller(rows())[0].call('reg.get'))
    assert r['adapters'][0]['plan'] == {'chplan': LOAD, 'country': None}
    r = valid(caller(rows(country='JP'))[0].call('reg.get'))
    assert r['adapters'][0]['plan'] == {'chplan': LOAD, 'country': 'JP'}


def test_a_country_row_that_is_not_two_uppercase_letters_reads_unknown_with_a_warning():
    # the row is a number the driver writes; one no country code spells (past chr()'s range, lowercase, a NUL, one
    # letter) is reported as the raw value, never decoded into a string that looks like a country or an SDK error
    for code in (0x110041, 0x6465, 0x0041, 0x4100, 0x41ff, 0x7fffffff):
        w = rows()
        w['plan']['country'] = code
        env = caller(w)[0].call('reg.get')
        r = valid(env)
        assert r['adapters'][0]['plan'] == {'chplan': LOAD, 'country': 'unknown:%d' % code}, (code, env)
        warned = [x for x in env['warnings'] if 'reg_country' in x]
        assert len(warned) == 1 and 'unknown:%d' % code in warned[0] and fake.PHY in warned[0], (code, env)
    w = rows()
    w['plan']['country'] = 0x5553
    env = caller(w)[0].call('reg.get')
    assert valid(env)['adapters'][0]['plan']['country'] == 'US'
    assert not [x for x in env['warnings'] if 'reg_country' in x]


def test_reg_set_warns_once_for_an_unknown_country_row(monkeypatch):
    # the rows are read before the hint, in the wait and after: the warning names the row once
    fast(monkeypatch)
    w = rows(follow='locked')
    w['plan']['country'] = 0x110041
    w['plan']['load'] = (LOAD, 0x110041)
    env = caller(w)[0].call('reg.set', {'alpha2': 'US'}, allow=PER)
    valid(env)
    assert len([x for x in env['warnings'] if 'reg_country' in x and 'unknown:%d' % 0x110041 in x]) == 1, env


def plan_null(env):
    """The warnings of env that say why a plan is null."""
    return [x for x in env['warnings'] if x.startswith('the plan of ') and ' is not read: ' in x]


def others(env):
    """The warnings of env but those."""
    return [x for x in env['warnings'] if x not in plan_null(env)]


def test_reg_get_without_the_rows_has_no_plan_and_says_why():
    env = caller()[0].call('reg.get')
    assert valid(env)['adapters'][0]['plan'] is None
    why = plan_null(env)
    assert len(why) == 1 and 'reg_chplan' in why[0] and 'reg_country' in why[0] and fake.PHY in why[0], env


def test_without_the_facts_the_plan_is_not_read_and_the_warning_names_them(monkeypatch):
    # this SDK's manifest cannot vouch for the rows' names: no row is read, nothing waits for one, the user-hint
    # parameter is not read, and the warning names each missing fact
    m = manifest(facts=False)
    env = caller(rows(country='JP'), m)[0].call('reg.get')
    assert valid(env)['adapters'][0]['plan'] is None
    why = plan_null(env)
    assert len(why) == 1, env
    for f in ('counter reg_chplan', 'counter reg_country', 'param rtw_regd_user_hint'):
        assert f in why[0], (f, why)
    fast(monkeypatch)
    c, t = caller(rows(follow='locked', user_hint='0'), m)
    reads = []
    read = t.read
    t.read = lambda path: (reads.append(path), read(path))[1]
    env = c.call('reg.set', {'alpha2': 'US'}, allow=PER)
    r = valid(env)
    assert [a['plan'] for a in r['adapters']] == [None]
    assert len(plan_null(env)) == 1 and not [x for x in env['warnings'] if 'rtw_regd_user_hint is 0' in x], env
    assert not [p for p in reads if p.endswith('/parameters/rtw_regd_user_hint')], reads


def test_the_plan_is_read_under_the_names_the_catalog_gives():
    # x-regplan names the rows (rule C3 pins them to the facts): a catalog naming other rows than the module
    # reports reads no plan from the module's rows, and says so
    rp = {'chplan': {'counter': 'reg_chplan2'}, 'country': {'counter': 'reg_country'},
          'user_hint': {'param': 'rtw_regd_user_hint'}}
    m = manifest(regplan=rp)
    m.counters = dict(m.counters, counters=m.counters['counters'] + [dict(PLAN_FACTS['counters'][0],
                                                                          name='reg_chplan2')])
    env = caller(rows(country='JP'), m)[0].call('reg.get')
    assert valid(env)['adapters'][0]['plan'] is None
    assert len(plan_null(env)) == 1 and 'reg_chplan2' in plan_null(env)[0], env


def test_reg_set_waits_for_the_rows_then_reads_the_channels(monkeypatch):
    # the rows change last (after the channels and the power followed), a few reads after the domain moved
    fast(monkeypatch)
    w = rows(lag=4)
    env = caller(w)[0].call('reg.set', {'alpha2': 'US'}, allow=PER)
    r = valid(env)
    assert r['in_force'] is True and env['changed'] is True
    assert r['adapters'][0]['plan'] == {'chplan': PLANS['US'], 'country': 'US'}
    # the driver followed: no warning about the channel flags or the plan
    assert env['warnings'] == []


def test_reg_set_00_takes_the_plan_back_to_the_load_time_one(monkeypatch):
    fast(monkeypatch)
    c, t = caller(rows())
    assert valid(c.call('reg.set', {'alpha2': 'DE'}, allow=PER))['adapters'][0]['plan']['country'] == 'DE'
    env = c.call('reg.set', {'alpha2': '00'}, allow=PER)
    assert valid(env)['adapters'][0]['plan'] == {'chplan': LOAD, 'country': None}
    assert env['warnings'] == []


def plan_warning(env):
    w = [x for x in env['warnings'] if 'channel plan' in x]
    assert len(w) == 1, env['warnings']
    return w[0]


def test_reg_set_an_adapter_that_does_not_follow_names_why(monkeypatch):
    # the wait for the rows is bounded from the moment the domain moved, not by the op's whole timeout
    from rtl8814au import op_reg
    c, t = caller(rows(follow='locked'))
    clock = Clock(monkeypatch, t)
    t0 = clock.now
    env = c.call('reg.set', {'alpha2': 'US'}, allow=PER)
    r = valid(env)
    assert r['in_force'] is True and env['changed'] is True
    assert r['adapters'][0]['plan'] == {'chplan': LOAD, 'country': None}
    assert clock.now - t0 < op_reg.ROWS_WAIT_S + 0.5
    w = plan_warning(env)
    assert fake.PHY in w and 'EEPROM' in w and 'no channel plan for US' in w and 'resume' in w
    assert 'rtw_country_code' not in w  # the load-time warning is for modules without the rows


def test_reg_set_with_rtw_regd_user_hint_0_names_it_and_does_not_wait(monkeypatch):
    # the parameter is read before the hint: at 0 the driver keeps its plan, so there is nothing to wait for
    c, t = caller(rows(user_hint='0'))
    clock = Clock(monkeypatch, t)
    t0 = clock.now
    env = c.call('reg.set', {'alpha2': 'US'}, allow=PER)
    w = plan_warning(env)
    # the manifest has the parameter as live, so params.set sets it; the country must be sent again after another
    # (the kernel drops a hint for the country in force)
    assert 'rtw_regd_user_hint is 0' in w and 'params.set rtw_regd_user_hint 1' in w
    assert 'reg.set 00' in w and 'reg.set US' in w
    assert clock.now - t0 < 0.5
    # a manifest that has it as not live: params.set would refuse it, so the hint says how to set it otherwise
    m = manifest()
    m.params = dict(m.params, params=[dict(p, live=False) if p['name'] == 'rtw_regd_user_hint' else p
                                      for p in m.params['params']])
    c, t = caller(rows(user_hint='0'), m)
    Clock(monkeypatch, t)
    w = plan_warning(c.call('reg.set', {'alpha2': 'US'}, allow=PER))
    assert 'rtw_regd_user_hint is 0' in w and 'params.set' not in w and 'rtw_regd_user_hint=1' in w


def test_reg_set_on_a_suspended_adapter_names_both_causes(monkeypatch):
    # the default build has no USB autosuspend (CONFIG_AUTOSUSPEND), so nothing the SDK reads tells a suspended
    # adapter from one that does not follow: the warning names both
    c, t = caller(rows(follow='suspended'))
    Clock(monkeypatch, t)
    w = plan_warning(c.call('reg.set', {'alpha2': 'US'}, allow=PER))
    assert 'resume' in w and 'EEPROM' in w


def test_reg_set_whose_adapter_goes_away_while_it_waits_keeps_previous(monkeypatch):
    import errno
    from rtl8814au.transport import TransportError
    c, t = caller(rows(lag=50))
    Clock(monkeypatch, t)
    real, n = t.ethtool_stats, []

    def gone(ifname):
        n.append(1)
        if len(n) > 1:
            raise TransportError(errno.ENODEV, 'No such device')
        return real(ifname)
    monkeypatch.setattr(t, 'ethtool_stats', gone)
    env = c.call('reg.set', {'alpha2': 'US'}, allow=PER)
    assert env['ok'] is True, env
    assert env['previous'] == {'alpha2': '00'} and env['result']['global']['alpha2'] == 'US'
    w = plan_warning(env)
    assert 'could not be read back' in w and 'EEPROM' not in w


def test_reg_set_whose_read_back_fails_after_the_hint_keeps_previous(monkeypatch):
    import errno
    from rtl8814au.transport import TransportError
    c, t = caller(rows(lag=50))
    Clock(monkeypatch, t)
    real, n = t.ethtool_stats, []

    def broken(ifname):
        n.append(1)
        if len(n) > 1:
            raise TransportError(errno.EIO, 'Input/output error')
        return real(ifname)
    monkeypatch.setattr(t, 'ethtool_stats', broken)
    env = c.call('reg.set', {'alpha2': 'US'}, allow=PER)
    r = valid(env)
    assert env['previous'] == {'alpha2': '00'} and r['global']['alpha2'] == 'US' and r['adapters'] == []
    assert any('failed' in x and 'reg.get' in x for x in env['warnings'])


def test_reg_set_does_not_wait_for_rows_when_the_domain_is_another(monkeypatch):
    # 98 (an intersection) is no country the driver takes into its plan: no wait for the rows, no plan warning
    fast(monkeypatch)
    w = rows()
    w['reg']['domains']['DE'] = dict(w['reg']['domains']['DE'], NL80211_ATTR_REG_ALPHA2='98')
    env = caller(w)[0].call('reg.set', {'alpha2': 'DE'}, allow=PER)
    assert valid(env)['in_force'] is False
    assert not [x for x in env['warnings'] if 'channel plan' in x]


def test_every_module_parameter_the_reg_ops_name_is_one_the_manifest_has(monkeypatch):
    import re
    known = set(p['name'] for p in MP.params['params'])
    fast(monkeypatch)
    env = caller()[0].call('reg.set', {'alpha2': 'US'}, allow=PER)  # a module without the plan rows
    texts = env['warnings'] + [M.methods[n][k] for n in ('reg.get', 'reg.set') for k in ('summary', 'description')]
    named = set(re.findall(r'\brtw_[a-z0-9_]+', ' '.join(texts)))
    assert named >= {'rtw_country_code', 'rtw_channel_plan'}
    assert named <= known, named - known


def test_reg_set_sends_no_hint_when_its_read_back_cannot_fit(monkeypatch):
    # the read before the hint is timed: when what is left cannot cover the read-back twice over, nothing is sent
    c, t = caller()
    Clock(monkeypatch, t, costs={'nl80211': 0.02})
    env = c.call('reg.set', {'alpha2': 'US'}, allow=PER, timeout_ms=120)
    assert env['ok'] is False and env['error']['code'] == 'timeout' and t.sent == []
    assert 'nothing was sent' in env['error']['message']


def test_reg_set_never_sleeps_past_the_end_of_its_wait_while_it_reads_rows(monkeypatch):
    # slow ethtool reads in the poll: each sleep still ends by the end of the wait, which leaves the read-back room
    from rtl8814au import op_reg
    monkeypatch.setattr(op_reg, 'ROWS_WAIT_S', 60.0)
    for ms in (300, 400, 600):
        c, t = caller(rows(follow='locked'))
        clock = Clock(monkeypatch, t, costs={'ethtool_stats': 0.03})
        start = clock.now
        env = c.call('reg.set', {'alpha2': 'US'}, allow=PER, timeout_ms=ms)
        r = valid(env)
        assert [a['phy'] for a in r['adapters']] == [fake.PHY], (ms, env['warnings'])
        assert not any('time ran out' in x for x in env['warnings']), (ms, env['warnings'])
        assert all(end <= start + ms / 1000.0 for end in clock.sleeps), ms


def test_the_fake_kernel_drops_a_hint_for_the_country_in_force(monkeypatch):
    # __reg_process_hint_user answers ALREADY_SET: no regulatory change, no reg notifier, the plan rows stay
    fast(monkeypatch)
    w = rows(user_hint='0', lag=1)
    c, t = caller(w)
    assert valid(c.call('reg.set', {'alpha2': 'DE'}, allow=PER))['adapters'][0]['plan']['country'] is None
    w['files'][fake.SYS_MODULE + '/parameters/rtw_regd_user_hint'] = '1\n'
    env = c.call('reg.set', {'alpha2': 'DE'}, allow=PER)
    assert valid(env)['adapters'][0]['plan'] == {'chplan': LOAD, 'country': None}
    assert env['changed'] is None


def test_reg_set_00_with_rtw_regd_user_hint_0_says_the_plan_stays(monkeypatch):
    fast(monkeypatch)
    c, t = caller(rows(user_hint='0'))
    valid(c.call('reg.set', {'alpha2': 'DE'}, allow=PER))
    env = c.call('reg.set', {'alpha2': '00'}, allow=PER)
    assert valid(env)['global']['alpha2'] == '00'
    assert 'rtw_regd_user_hint is 0' in plan_warning(env)


def test_reg_set_of_the_country_in_force_says_when_the_plan_is_not_it(monkeypatch):
    # the domain is DE already but the adapter's plan is not (a hint while rtw_regd_user_hint was 0): the kernel
    # drops a repeat, so the warning names the way that works: another country first, then this one
    fast(monkeypatch)
    w = rows(user_hint='0', lag=1)
    c, t = caller(w)
    valid(c.call('reg.set', {'alpha2': 'DE'}, allow=PER))
    w['files'][fake.SYS_MODULE + '/parameters/rtw_regd_user_hint'] = '1\n'
    env = c.call('reg.set', {'alpha2': 'DE'}, allow=PER)
    w = plan_warning(env)
    assert fake.PHY in w and 'reg.set 00' in w and 'reg.set DE' in w
