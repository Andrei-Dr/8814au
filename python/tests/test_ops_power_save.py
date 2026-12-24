# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""iface.set_power_save and iface.info's power_save over the fake kernel: cfg80211's power save state
(GET_POWER_SAVE) before and after, the monitor vif refused before anything is sent."""
import errno

import fake
from rtl8814au import _schema, ops
from rtl8814au.manifest import load
from rtl8814au.transport import TransportError

M = load()
OP = 'iface.set_power_save'
PS = 'NL80211_ATTR_PS_STATE'


def caller(w=None):
    t = fake.FakeTransport(w if w is not None else fake.world(iftype='station'))
    return ops.Caller(M, ops.REGISTRY, t), t


def valid(env):
    assert env['ok'] is True, env
    assert _schema.validate(env['result'], M.methods[env['op']]['result']['schema'], M.schemas) == []
    return env['result']


def with_ps(w, ifname, on):
    w['ifaces'][ifname]['ps'] = on
    return w


def with_lps(w):
    """A build with power save (CONFIG_POWER_SAVING = y: LPS), which takes "on"; the default build refuses it."""
    w['lps'] = True
    return w


def test_enabling_sends_the_state_and_reads_it_back():
    c, t = caller(with_lps(with_ps(fake.world(iftype='station'), 'wlan0', False)))
    env = c.call(OP, {'ifname': 'wlan0', 'enabled': True})
    assert valid(env) == {'ifname': 'wlan0', 'enabled': True}
    assert t.sent == [{'cmd': 'NL80211_CMD_SET_POWER_SAVE', 'attrs': {'NL80211_ATTR_IFINDEX': fake.IFINDEX, PS: 1}}]
    assert env['changed'] is True and env['previous'] == {'enabled': False}
    assert env['warnings'] == []


def test_disabling_sends_the_disabled_state():
    c, t = caller(with_ps(fake.world(iftype='station'), 'wlan0', True))
    env = c.call(OP, {'ifname': 'wlan0', 'enabled': False})
    assert valid(env) == {'ifname': 'wlan0', 'enabled': False}
    assert t.sent[0]['attrs'][PS] == 0
    assert env['changed'] is True and env['previous'] == {'enabled': True}


def test_a_build_without_power_save_refuses_on_and_the_state_stays_off():
    # cfg80211_rtw_set_power_mgmt: no LPS in the build, so "on" is refused (EOPNOTSUPP) before it is stored
    c, t = caller(with_ps(fake.world(iftype='station'), 'wlan0', False))
    env = c.call(OP, {'ifname': 'wlan0', 'enabled': True})
    assert env['ok'] is False and env['error']['code'] == 'unsupported', env
    assert env['error']['errno'] == errno.EOPNOTSUPP
    assert 'no power save' in env['error']['message'] and 'nothing changed' in env['error']['message']
    assert 'iface.info' in env['error']['hint']
    assert t.sent == [{'cmd': 'NL80211_CMD_SET_POWER_SAVE', 'attrs': {'NL80211_ATTR_IFINDEX': fake.IFINDEX, PS: 1}}]
    assert valid(c.call('iface.info', {'ifname': 'wlan0'}))['power_save'] is False


def test_a_build_without_power_save_takes_off():
    c, t = caller(with_ps(fake.world(iftype='station'), 'wlan0', True))
    env = c.call(OP, {'ifname': 'wlan0', 'enabled': False})
    assert valid(env) == {'ifname': 'wlan0', 'enabled': False}
    assert env['changed'] is True and env['previous'] == {'enabled': True}


def test_a_new_interface_reads_power_save_off():
    # the driver clears WIPHY_FLAG_PS_ON_BY_DEFAULT (rtw_power_mgnt is active by default), and a build without
    # power save refuses "on" at interface up, which cfg80211 takes as off
    c, _ = caller(fake.world(iftype='station'))
    assert valid(c.call('iface.info', {'ifname': 'wlan0'}))['power_save'] is False


def test_the_state_in_force_is_unchanged_and_nothing_is_sent():
    c, t = caller(with_ps(fake.world(iftype='station'), 'wlan0', True))
    env = c.call(OP, {'ifname': 'wlan0', 'enabled': True})
    assert valid(env) == {'ifname': 'wlan0', 'enabled': True}
    assert t.sent == []
    assert env['changed'] is False and env['previous'] == {'enabled': True}


def test_the_monitor_vif_is_refused_before_anything_is_sent():
    c, t = caller(with_ps(fake.world(with_vif=True), 'mon0', False))
    env = c.call(OP, {'ifname': 'mon0', 'enabled': True})
    # no op gives the vif power save: the request does not apply to it (as iface.set_type on the vif)
    assert env['ok'] is False and env['error']['code'] == 'invalid_argument', env
    assert 'nothing was sent' in env['error']['message']
    assert '"ifname": "wlan0"' in env['error']['hint']  # the adapter's own interface, where power save lives
    assert t.sent == []


def test_a_dry_run_names_the_request_and_sends_nothing():
    c, t = caller(with_ps(fake.world(iftype='station'), 'wlan0', False))
    env = c.call(OP, {'ifname': 'wlan0', 'enabled': True}, dry_run=True)
    assert env['ok'] is True and env['dry_run'] is True and env['result'] is None
    assert t.sent == []
    assert env['would_send'] == [{'kind': 'nl80211', 'cmd': 'NL80211_CMD_SET_POWER_SAVE',
                                  'attrs': {'NL80211_ATTR_IFINDEX': fake.IFINDEX, PS: 1}}]
    assert env['previous'] == {'enabled': False}


def test_without_cap_net_admin_nothing_is_sent():
    c, t = caller(fake.world(iftype='station', caps=()))
    env = c.call(OP, {'ifname': 'wlan0', 'enabled': False})
    assert env['ok'] is False and env['error']['code'] == 'permission'
    assert t.sent == []


def test_the_adapters_own_interface_in_monitor_mode_is_refused_before_anything_is_sent():
    # power save is a station's toward its AP (PS_RDY_CHECK, core/rtw_pwrctrl.c, never lets a monitor enter it);
    # iface.set_type makes the interface a station
    c, t = caller(with_ps(fake.world(), 'wlan0', False))
    env = c.call(OP, {'ifname': 'wlan0', 'enabled': True})
    assert env['ok'] is False and env['error']['code'] == 'wrong_state', env
    assert 'nothing was sent' in env['error']['message']
    assert 'iface.set_type {"ifname": "wlan0", "iftype": "station"}' in env['error']['hint']
    assert 'allow' in env['error']['hint']  # iface.set_type is guarded
    assert t.sent == []


class AccessPoint(fake.FakeTransport):
    """wlan0 reported as an AP interface (the fake has no recording of one)."""

    def nl80211(self, cmd, attrs=None, dump=False):
        msgs = fake.FakeTransport.nl80211(self, cmd, attrs, dump)
        if cmd == 'NL80211_CMD_GET_INTERFACE':
            for m in msgs:
                if m['attrs'].get('NL80211_ATTR_IFNAME') == 'wlan0':
                    m['attrs']['NL80211_ATTR_IFTYPE'] = fake.IFTYPE['ap']
        return msgs


def test_on_an_interface_neither_station_nor_monitor_the_state_is_set_with_a_warning():
    # the driver records it (cfg80211_rtw_set_power_mgmt) and enters low power only as a station linked to an AP
    t = AccessPoint(with_lps(with_ps(fake.world(iftype='station'), 'wlan0', False)))
    env = ops.Caller(M, ops.REGISTRY, t).call(OP, {'ifname': 'wlan0', 'enabled': True})
    assert valid(env)['enabled'] is True and env['changed'] is True
    assert t.sent == [{'cmd': 'NL80211_CMD_SET_POWER_SAVE', 'attrs': {'NL80211_ATTR_IFINDEX': fake.IFINDEX, PS: 1}}]
    assert len(env['warnings']) == 1 and 'ap interface' in env['warnings'][0], env['warnings']


def test_iface_info_reports_power_save():
    for on in (True, False):
        c, _ = caller(with_ps(fake.world(iftype='station'), 'wlan0', on))
        assert valid(c.call('iface.info', {'ifname': 'wlan0'}))['power_save'] is on


def test_iface_info_reports_no_power_save_for_the_monitor_vif():
    # the driver gives the vif none (cfg80211_rtw_set_power_mgmt refuses it); cfg80211's flag there means nothing
    c, t = caller(with_ps(fake.world(with_vif=True), 'mon0', True))
    assert valid(c.call('iface.info', {'ifname': 'mon0'}))['power_save'] is None
    assert ('nl80211', 'NL80211_CMD_GET_POWER_SAVE') not in t.calls


class NoPowerMgmt(fake.FakeTransport):
    """A wiphy without set_power_mgmt: nl80211_get_power_save answers EOPNOTSUPP."""

    def nl80211(self, cmd, attrs=None, dump=False):
        if cmd == 'NL80211_CMD_GET_POWER_SAVE':
            raise TransportError(errno.EOPNOTSUPP, 'Operation not supported')
        return fake.FakeTransport.nl80211(self, cmd, attrs, dump)


class GoneAway(fake.FakeTransport):
    def nl80211(self, cmd, attrs=None, dump=False):
        if cmd == 'NL80211_CMD_GET_POWER_SAVE':
            raise TransportError(errno.ENODEV, 'No such device')
        return fake.FakeTransport.nl80211(self, cmd, attrs, dump)


def test_iface_info_power_save_is_null_only_when_the_kernel_has_none():
    c = ops.Caller(M, ops.REGISTRY, NoPowerMgmt(fake.world(iftype='station')))
    assert valid(c.call('iface.info', {'ifname': 'wlan0'}))['power_save'] is None
    env = ops.Caller(M, ops.REGISTRY, GoneAway(fake.world(iftype='station'))).call('iface.info', {'ifname': 'wlan0'})
    assert env['ok'] is False and env['error']['code'] == 'no_device'
