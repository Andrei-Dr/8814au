# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Two adapters of this driver: listing, the adapter an op acts on, and x-requires judged per adapter. The second
adapter is derived from the recorded one (fake.with_second_adapter; owed: second_adapter)."""
import fake
from rtl8814au import _schema, ops
from rtl8814au.manifest import load

M = load()
NEEDS_SET_CHANNEL = [m['name'] for m in M.catalog['methods']
                     if {'cmd': 'NL80211_CMD_SET_CHANNEL'} in m.get('x-requires', [])]


def caller(w):
    t = fake.FakeTransport(w)
    return ops.Caller(M, ops.REGISTRY, t), t


def ok(env):
    assert env['ok'] is True, env
    return env['result']


def test_the_derived_adapter_is_distinct_and_marked_owed():
    w, phy, ifname = fake.with_second_adapter(fake.world())
    a, b = w['ifaces']['wlan0'], w['ifaces'][ifname]
    assert (b['wiphy'], b['ifindex'], ifname, b['mac']) != (a['wiphy'], a['ifindex'], 'wlan0', a['mac'])
    assert phy not in (fake.PHY, 'phy1') and b['wiphy'] not in (fake.WIPHY, 1)
    assert int(b['mac'].split(':')[0], 16) & 0x03 == 0x02          # locally administered unicast
    c, t = caller(w)
    ok(c.call('adapter.list', {}))
    assert 'second_adapter' in t.modeled


def test_listing_shows_both_adapters_and_each_ones_interfaces():
    w, phy, ifname = fake.with_second_adapter(fake.world())
    c, _ = caller(w)
    got = ok(c.call('adapter.list', {}))
    assert sorted(x['phy'] for x in got['adapters']) == sorted([fake.PHY, phy]) and got['other_drivers'] == 1
    assert [i['ifname'] for i in ok(c.call('iface.list', {'adapter': phy}))['interfaces']] == [ifname]
    assert [i['ifname'] for i in ok(c.call('iface.list', {'adapter': fake.PHY}))['interfaces']] == ['wlan0']
    assert ok(c.call('iface.info', {'ifname': ifname}))['wiphy'] == w['ifaces'][ifname]['wiphy']


def test_an_op_judges_x_requires_on_the_adapter_it_acts_on():
    assert 'iface.set_channel' in NEEDS_SET_CHANNEL
    w, phy, ifname = fake.with_second_adapter(fake.world(), drop_commands=['NL80211_CMD_SET_CHANNEL'])
    c, t = caller(w)
    env = c.call('iface.set_channel', {'ifname': ifname, 'freq': 2412})
    assert env['error']['code'] == 'unsupported' and t.sent == []
    assert ok(c.call('iface.set_channel', {'ifname': 'wlan0', 'freq': 2412}))['freq'] == 2412


def listing(w):
    c, _ = caller(w)
    env = c.call('ops.list', {})
    assert env['ok'] is True, env
    assert _schema.validate(env['result'], M.methods['ops.list']['result']['schema'], M.schemas) == []
    return dict((o['name'], o) for o in env['result']['ops']), env['warnings']


def test_ops_list_judges_x_requires_on_every_adapter():
    # available when the op holds on any adapter of the driver; a warning names each adapter it does not hold on
    w, phy, _ = fake.with_second_adapter(fake.edit_wiphy(fake.world(), drop_commands=['NL80211_CMD_SET_CHANNEL']))
    by, warnings = listing(w)
    for name in NEEDS_SET_CHANNEL:
        assert by[name]['available'] is True and by[name]['reason'] is None, by[name]
        assert any(name in x and fake.PHY in x and 'NL80211_CMD_SET_CHANNEL' in x for x in warnings), warnings
        assert not any(name in x and phy in x for x in warnings), warnings


def test_ops_list_names_every_adapter_when_none_holds():
    w, phy, _ = fake.with_second_adapter(fake.edit_wiphy(fake.world(), drop_commands=['NL80211_CMD_SET_CHANNEL']),
                                         drop_commands=['NL80211_CMD_SET_CHANNEL'])
    by, _ = listing(w)
    for name in NEEDS_SET_CHANNEL:
        o = by[name]
        assert o['available'] is False and fake.PHY in o['reason'] and phy in o['reason'], o
