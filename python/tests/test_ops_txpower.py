# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""iface.set_txpower over the fake kernel: the request as nl80211 carries it, the power in force read back."""
import errno

import fake
from rtl8814au import _schema, ops
from rtl8814au.manifest import load

M = load()
SET = 'NL80211_ATTR_WIPHY_TX_POWER_SETTING'
LEVEL = 'NL80211_ATTR_WIPHY_TX_POWER_LEVEL'


BASE = fake.MODELED_BASE_MBM  # the base power the modeled driver knows (owed: base_tx_power; no recording has one)


def world(**kw):
    """fake.world with a driver that knows a base TX power (these tests need a power in force)."""
    return fake.world(base_mbm=BASE, **kw)


def caller(w=None):
    t = fake.FakeTransport(w if w is not None else world())
    return ops.Caller(M, ops.REGISTRY, t), t


def valid(env):
    assert env['ok'] is True, env
    assert _schema.validate(env['result'], M.methods[env['op']]['result']['schema'], M.schemas) == []
    return env['result']


def test_fixed_sends_the_power_and_reads_back_the_power_in_force():
    c, t = caller(world(with_vif=True))
    env = c.call('iface.set_txpower', {'ifname': 'wlan0', 'mode': 'fixed', 'mbm': 1500})
    r = valid(env)
    assert t.sent == [{'cmd': 'NL80211_CMD_SET_WIPHY',
                       'attrs': {'NL80211_ATTR_IFINDEX': fake.IFINDEX, SET: 2, LEVEL: 1500}}]
    assert r == {'ifname': 'wlan0', 'mode': 'fixed', 'mbm': 1500, 'scope': 'adapter',
                 'interfaces': ['wlan0', 'mon0'], 'tx_power_mbm': 1500}
    assert env['changed'] is True and env['previous'] == {'tx_power_mbm': BASE}
    assert env['warnings'] == []


def test_a_wiphy_with_per_interface_power_names_one_interface():
    w = world(with_vif=True)
    fake.edit_wiphy(w, features=M.value('nl80211_feature_flags', 'NL80211_FEATURE_VIF_TXPOWER'))
    r = valid(caller(w)[0].call('iface.set_txpower', {'ifname': 'wlan0', 'mode': 'fixed', 'mbm': 1500}))
    assert r['scope'] == 'interface' and r['interfaces'] == ['wlan0']


def test_automatic_sends_no_level():
    w = world()
    w['wiphys'][fake.WIPHY]['txpower']['request'] = ('fixed', 1000)
    c, t = caller(w)
    r = valid(c.call('iface.set_txpower', {'ifname': 'wlan0', 'mode': 'automatic'}))
    assert t.sent[0]['attrs'] == {'NL80211_ATTR_IFINDEX': fake.IFINDEX, SET: 0}
    assert r['mbm'] is None and r['tx_power_mbm'] == BASE


def test_a_negative_power():
    c, t = caller()
    r = valid(c.call('iface.set_txpower', {'ifname': 'wlan0', 'mode': 'fixed', 'mbm': -500}))
    # sent as nl80211 carries it, and a power below 0 dBm the driver reports reads back negative (the value is the
    # fake's model, not asserted)
    assert t.sent[0]['attrs'][LEVEL] == -500 and r['tx_power_mbm'] < 0


def test_a_limit_above_the_power_in_force_changes_no_power():
    c, t = caller()
    env = c.call('iface.set_txpower', {'ifname': 'wlan0', 'mode': 'limited', 'mbm': 3000})
    r = valid(env)
    assert r['tx_power_mbm'] == BASE and len(t.sent) == 1
    assert env['changed'] is None and env['previous'] == {'tx_power_mbm': BASE}
    assert any('power in force' in x for x in env['warnings'])


def test_the_power_in_force_below_the_request_is_said():
    w = world()
    w['wiphys'][fake.WIPHY]['txpower']['limit_mbm'] = 1700
    c, t = caller(w)
    env = c.call('iface.set_txpower', {'ifname': 'wlan0', 'mode': 'fixed', 'mbm': 2500})
    assert valid(env)['tx_power_mbm'] == 1700
    assert any('1700' in x and '2500' in x for x in env['warnings'])


def test_a_power_the_driver_reports_whole_db_of():
    c, t = caller()
    env = c.call('iface.set_txpower', {'ifname': 'wlan0', 'mode': 'fixed', 'mbm': 1550})
    assert valid(env)['tx_power_mbm'] == 1500
    assert any('1500' in x and '1550' in x for x in env['warnings'])


def test_a_power_with_automatic_or_none_with_fixed_is_refused():
    c, t = caller()
    env = c.call('iface.set_txpower', {'ifname': 'wlan0', 'mode': 'automatic', 'mbm': 1000})
    assert env['error']['code'] == 'invalid_argument' and t.sent == []
    env = c.call('iface.set_txpower', {'ifname': 'wlan0', 'mode': 'fixed'})
    assert env['error']['code'] == 'invalid_argument' and t.sent == []


def test_a_power_the_driver_cannot_take_is_its_own_refusal():
    # no bound is copied into the catalog: the driver's own check answers (owed: set_wiphy_txpower)
    c, t = caller()
    env = c.call('iface.set_txpower', {'ifname': 'wlan0', 'mode': 'fixed', 'mbm': 10001})
    assert env['error']['code'] == 'invalid_argument' and env['error']['errno'] == errno.EINVAL
    assert [s['cmd'] for s in t.sent] == ['NL80211_CMD_SET_WIPHY']


def test_it_is_reversible_and_needs_no_allow():
    assert M.methods['iface.set_txpower']['x-safety'] == 'reversible'
    c, t = caller()
    assert c.call('iface.set_txpower', {'ifname': 'wlan0', 'mode': 'fixed', 'mbm': 1000})['ok'] is True


def test_dry_run_sends_nothing():
    c, t = caller()
    env = c.call('iface.set_txpower', {'ifname': 'wlan0', 'mode': 'fixed', 'mbm': 1000}, dry_run=True)
    assert env['ok'] is True and env['result'] is None
    assert t.sent == [] and env['dry_run'] is True
    assert env['would_send'] == [{'kind': 'nl80211', 'cmd': 'NL80211_CMD_SET_WIPHY',
                                  'attrs': {'NL80211_ATTR_IFINDEX': fake.IFINDEX, SET: 2, LEVEL: 1000}}]
    assert env['changed'] is None and env['previous'] == {'tx_power_mbm': BASE}


def test_a_module_without_rtw_api_is_refused():
    c, t = caller(world(rtw_api=None))
    env = c.call('iface.set_txpower', {'ifname': 'wlan0', 'mode': 'fixed', 'mbm': 1000})
    assert env['error']['code'] == 'unsupported' and t.sent == []


def test_without_a_base_power_the_driver_refuses():
    w = world()
    w['wiphys'][fake.WIPHY]['txpower']['base_known'] = False
    c, t = caller(w)
    env = c.call('iface.set_txpower', {'ifname': 'wlan0', 'mode': 'fixed', 'mbm': 1000})
    # after sending, the driver's EOPNOTSUPP is kernel with its errno (the module's requirements had checked out);
    # by number: Linux names 95 ENOTSUP (errno.errorcode), macOS names its own value EOPNOTSUPP
    assert env['error']['code'] == 'kernel' and env['error']['errno'] == errno.EOPNOTSUPP


def test_no_power_in_force_is_null_with_a_warning():
    w = world()
    w['wiphys'][fake.WIPHY]['txpower']['chip_up'] = False
    c, t = caller(w)
    env = c.call('iface.set_txpower', {'ifname': 'wlan0', 'mode': 'automatic'})
    assert valid(env)['tx_power_mbm'] is None and env['previous'] == {'tx_power_mbm': None}
    assert env['changed'] is None and any('reports no power' in x for x in env['warnings'])


def test_another_drivers_interface_is_refused():
    c, t = caller()
    env = c.call('iface.set_txpower', {'ifname': 'wlan9', 'mode': 'automatic'})
    assert env['error']['code'] == 'not_our_driver' and t.sent == []


def test_it_needs_cap_net_admin():
    c, t = caller(world(caps=()))
    env = c.call('iface.set_txpower', {'ifname': 'wlan0', 'mode': 'automatic'})
    assert env['error']['code'] == 'permission' and t.sent == []


def synth():
    """world() whose channels carry a maximum power (fake.synthetic_channels: a recording keeps none)."""
    return fake.synthetic_channels(world())


def channel_max(w=None):
    """(freq, max_tx_power_mbm) of wlan0's current channel, as the live adapter reports it."""
    from rtl8814au.discovery import Live
    live = Live(fake.FakeTransport(w or world()), M)
    f = live.iface('wlan0')['attrs']['NL80211_ATTR_WIPHY_FREQ']
    return f, [b['freqs'][f] for b in live.channels(fake.WIPHY).values() if f in b['freqs']][0]['max_tx_power_mbm']


def test_a_power_above_the_channels_maximum_is_sent_with_a_warning_naming_it():
    # the caller may ask for more (the driver bounds it); the warning names what this adapter allows here
    f, top = channel_max(synth())
    c, t = caller(synth())
    env = c.call('iface.set_txpower', {'ifname': 'wlan0', 'mode': 'fixed', 'mbm': top + 100})
    assert env['ok'] is True and [s['cmd'] for s in t.sent] == ['NL80211_CMD_SET_WIPHY']
    w = [x for x in env['warnings'] if 'maximum' in x]
    assert len(w) == 1 and str(top) in w[0] and str(f) in w[0] and 'reg.get' in w[0]


def test_a_power_at_or_below_the_channels_maximum_has_no_such_warning():
    f, top = channel_max(synth())
    env = caller(synth())[0].call('iface.set_txpower', {'ifname': 'wlan0', 'mode': 'limited', 'mbm': top})
    assert not [x for x in env['warnings'] if 'maximum' in x]


def test_a_missing_power_names_this_channels_maximum_not_an_example():
    f, top = channel_max(synth())
    env = caller(synth())[0].call('iface.set_txpower', {'ifname': 'wlan0', 'mode': 'fixed'})
    hint = env['error']['hint']
    assert env['error']['code'] == 'invalid_argument' and str(top) in hint and str(f) in hint and '1500' not in hint


def test_a_read_back_that_fails_after_the_request_keeps_previous(monkeypatch):
    # the power is set: a failing read-back answers a result with previous, never an error that loses it
    import errno as E
    from rtl8814au.transport import TransportError
    c, t = caller()
    real = t.nl80211

    def after_set(cmd, attrs=None, dump=False):
        if cmd == 'NL80211_CMD_GET_INTERFACE' and attrs and any(s['cmd'] == 'NL80211_CMD_SET_WIPHY' for s in t.sent):
            raise TransportError(E.ENODEV, 'No such device')
        return real(cmd, attrs, dump)
    monkeypatch.setattr(t, 'nl80211', after_set)
    env = c.call('iface.set_txpower', {'ifname': 'wlan0', 'mode': 'fixed', 'mbm': 1500})
    r = valid(env)
    assert [s['cmd'] for s in t.sent] == ['NL80211_CMD_SET_WIPHY']
    assert env['previous'] == {'tx_power_mbm': BASE} and env['changed'] is None and r['tx_power_mbm'] is None
    assert any('could not be read back' in x for x in env['warnings'])


def test_a_missing_power_on_a_channel_without_a_reported_maximum_says_so(monkeypatch):
    from rtl8814au.discovery import Live
    f, _ = channel_max()
    bands = {'2ghz': {'freqs': {f: {'disabled': False, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None,
                                    'dfs_cac_ms': None}}, 'widths': [20], 'ht_capa': None, 'vht_capa': None}}
    monkeypatch.setattr(Live, 'channels', lambda self, wiphy: bands)
    hint = caller()[0].call('iface.set_txpower', {'ifname': 'wlan0', 'mode': 'fixed'})['error']['hint']
    assert str(f) in hint and 'does not report' in hint and 'no channel' not in hint


# channel_max_mbm: the cap the request is judged by, in the result and in iface.info

def test_the_result_carries_the_maximum_of_the_channel_the_interface_is_on():
    f, top = channel_max(synth())
    assert top is not None
    for args in ({'mode': 'fixed', 'mbm': top - 300}, {'mode': 'limited', 'mbm': top + 100}, {'mode': 'automatic'}):
        r = valid(caller(synth())[0].call('iface.set_txpower', dict(args, ifname='wlan0')))
        assert r['channel_max_mbm'] == top, args


def test_a_dry_run_carries_the_channels_maximum_too():
    f, top = channel_max(synth())
    env = caller(synth())[0].call('iface.set_txpower', {'ifname': 'wlan0', 'mode': 'fixed', 'mbm': 1500},
                                  dry_run=True)
    assert valid(env)['channel_max_mbm'] == top


def test_a_channel_whose_maximum_the_kernel_does_not_report_is_null():
    # the recorded adapter: its channels carry no maximum power
    assert channel_max()[1] is None
    r = valid(caller()[0].call('iface.set_txpower', {'ifname': 'wlan0', 'mode': 'fixed', 'mbm': 1500}))
    assert 'channel_max_mbm' in r and r['channel_max_mbm'] is None


def test_an_interface_on_no_channel_has_no_channel_maximum():
    w = fake.synthetic_channels(world(iftype='station'))  # a station that is not linked reports no channel
    r = valid(caller(w)[0].call('iface.set_txpower', {'ifname': 'wlan0', 'mode': 'automatic'}))
    assert r['channel_max_mbm'] is None
    assert valid(caller(w)[0].call('iface.info', {'ifname': 'wlan0'}))['channel_max_mbm'] is None


def test_iface_info_carries_the_maximum_of_its_channel():
    f, top = channel_max(synth())
    r = valid(caller(synth())[0].call('iface.info', {'ifname': 'wlan0'}))
    assert r['freq'] == f and r['channel_max_mbm'] == top
    r = valid(caller()[0].call('iface.info', {'ifname': 'wlan0'}))
    assert 'channel_max_mbm' in r and r['channel_max_mbm'] is None


def test_iface_info_of_a_monitor_vif_carries_its_channels_maximum():
    w = fake.synthetic_channels(world(with_vif=True))
    r = valid(caller(w)[0].call('iface.info', {'ifname': 'mon0'}))
    assert r['freq'] is None or r['channel_max_mbm'] == channel_max(synth())[1]
