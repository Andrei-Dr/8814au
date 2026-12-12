# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""iface.set_mac over the fake kernel: the address over rtnetlink while the interface is down, read back from
GET_INTERFACE; an up interface and an address the driver refuses are refused before anything is sent."""
import fake
from rtl8814au import _schema, ops
from rtl8814au.manifest import load

M = load()
OP = 'iface.set_mac'
OLD = '02:00:00:00:00:01'  # the recorded interface's address
NEW = '02:00:00:00:10:01'


def caller(w=None):
    t = fake.FakeTransport(w if w is not None else fake.with_link_down(fake.world(), 'wlan0'))
    return ops.Caller(M, ops.REGISTRY, t), t


def valid(env):
    assert env['ok'] is True, env
    assert _schema.validate(env['result'], M.methods[env['op']]['result']['schema'], M.schemas) == []
    return env['result']


def call(c, args, **kw):
    return c.call(OP, args, allow=['disruptive'], **kw)


def test_a_down_interface_takes_the_address_and_reads_it_back():
    c, t = caller()
    env = call(c, {'ifname': 'wlan0', 'mac': NEW})
    assert valid(env) == {'ifname': 'wlan0', 'mac': NEW}
    assert t.sent == [{'rtnl': 'set_address', 'ifindex': fake.IFINDEX, 'address': NEW}]
    assert env['changed'] is True and env['previous'] == {'mac': OLD}
    assert env['warnings'] == []
    assert valid(c.call('iface.info', {'ifname': 'wlan0'}))['mac'] == NEW


def test_the_address_is_sent_in_lowercase():
    c, t = caller()
    valid(call(c, {'ifname': 'wlan0', 'mac': NEW.upper()}))
    assert t.sent[0]['address'] == NEW


def test_the_address_in_force_changes_nothing_even_while_up():
    for w in (fake.world(), fake.with_link_down(fake.world(), 'wlan0')):
        c, t = caller(w)
        env = call(c, {'ifname': 'wlan0', 'mac': OLD.upper()})
        assert valid(env) == {'ifname': 'wlan0', 'mac': OLD}
        assert env['changed'] is False and env['previous'] == {'mac': OLD}
        assert t.sent == []


def test_an_up_interface_is_refused_before_anything_is_sent():
    c, t = caller(fake.world())
    env = call(c, {'ifname': 'wlan0', 'mac': NEW})
    assert env['ok'] is False and env['error']['code'] == 'wrong_state', env
    assert 'nothing was sent' in env['error']['message']
    hint = env['error']['hint']
    assert 'link.set_state' in hint and '"up": false' in hint and 'disruptive' in hint
    assert t.sent == []


def test_an_address_the_driver_refuses_is_refused_before_anything_is_sent():
    # rtw_check_invalid_mac_address (core/rtw_ieee80211.c): all zero, broadcast, the group bit
    for mac in ('00:00:00:00:00:00', 'ff:ff:ff:ff:ff:ff', '01:00:5e:00:00:01', '03:00:00:00:00:01'):
        c, t = caller()
        env = call(c, {'ifname': 'wlan0', 'mac': mac})
        assert env['ok'] is False and env['error']['code'] == 'invalid_argument', (mac, env)
        assert mac in env['error']['message'] and 'nothing was sent' in env['error']['message']
        assert t.sent == []


def test_text_that_is_no_address_is_refused():
    c, t = caller()
    env = call(c, {'ifname': 'wlan0', 'mac': '02:00:00:00:10'})
    assert env['ok'] is False and env['error']['code'] == 'invalid_argument'
    assert 'mac' in env['error']['message'] and 'no op' not in env['error']['message']
    assert t.sent == []


def test_each_interface_is_judged_by_its_own_link():
    # the vif's address is its netdev's (eth_mac_addr): it needs the vif down, not the adapter's interface
    w = fake.world(with_vif=True)
    c, t = caller(w)
    assert valid(call(c, {'ifname': 'mon0', 'mac': NEW}))['mac'] == NEW
    assert t.sent[0]['ifindex'] == w['ifaces']['mon0']['ifindex']
    w = fake.world(with_vif=True)
    w['ifaces']['mon0']['up'] = True
    c, t = caller(fake.with_link_down(w, 'wlan0'))
    assert valid(call(c, {'ifname': 'wlan0', 'mac': NEW}))['mac'] == NEW


def test_a_dry_run_names_the_request_and_sends_nothing():
    c, t = caller()
    env = c.call(OP, {'ifname': 'wlan0', 'mac': NEW}, dry_run=True)
    assert env['ok'] is True and env['dry_run'] is True and env['result'] is None
    assert env['would_send'] == [{'kind': 'rtnetlink', 'msg': 'RTM_NEWLINK', 'ifindex': fake.IFINDEX,
                                  'address': NEW}]
    assert env['previous'] == {'mac': OLD} and t.sent == []


def test_the_op_is_disruptive():
    c, t = caller()
    env = c.call(OP, {'ifname': 'wlan0', 'mac': NEW})
    assert env['ok'] is False and env['error']['code'] == 'invalid_argument' and t.sent == []
    assert 'disruptive' in env['error']['message']


def test_without_cap_net_admin_nothing_is_sent():
    c, t = caller(fake.with_link_down(fake.world(caps=()), 'wlan0'))
    env = call(c, {'ifname': 'wlan0', 'mac': NEW})
    assert env['ok'] is False and env['error']['code'] == 'permission'
    assert t.sent == []


def test_the_driver_refusing_a_down_interface_names_its_reasons():
    # rtw_net_set_mac_address (os_dep/linux/os_intfs.c) answers -1 (EPERM) while linked, linking or scanning
    w = fake.with_link_down(fake.world(), 'wlan0')
    w['ifaces']['wlan0']['busy'] = True
    c, t = caller(w)
    env = call(c, {'ifname': 'wlan0', 'mac': NEW})
    assert env['ok'] is False and env['error']['code'] == 'kernel', env
    assert 'linked' in env['error']['hint'] and 'scan' in env['error']['hint']
    assert len(t.sent) == 1


class Ignored(fake.FakeTransport):
    """A driver that answers 0 and keeps its address (a module whose vif ignores the request does)."""

    def set_address(self, ifindex, mac):
        n, i = self._iface(ifindex)
        kept = i['mac']
        fake.FakeTransport.set_address(self, ifindex, mac)
        i['mac'] = kept


def test_an_address_the_interface_does_not_report_after_the_request_is_a_warning():
    t = Ignored(fake.with_link_down(fake.world(), 'wlan0'))
    env = call(ops.Caller(M, ops.REGISTRY, t), {'ifname': 'wlan0', 'mac': NEW})
    assert valid(env) == {'ifname': 'wlan0', 'mac': OLD}  # what the interface reports, not what was asked
    assert len(t.sent) == 1
    assert env['changed'] is False and env['previous'] == {'mac': OLD}
    assert env['warnings'] == ['the interface reports %s after the request for %s' % (OLD, NEW)]
