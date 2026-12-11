# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The six write ops over the fake kernel: idempotent, `changed` and `previous`, nothing sent when nothing changes."""
import fake
from rtl8814au import _schema, ops
from rtl8814au.manifest import load

M = load()
DIS = ['disruptive']


def caller(w=None):
    t = fake.FakeTransport(w)
    return ops.Caller(M, ops.REGISTRY, t), t


def valid(env):
    assert env['ok'] is True, env
    assert _schema.validate(env['result'], M.methods[env['op']]['result']['schema'], M.schemas) == []
    return env['result']


def monitor_world(**kw):
    w = fake.world(**kw)
    w['ifaces']['wlan0']['iftype'] = 6
    return w


def test_link_set_state_is_idempotent():
    c, t = caller()
    env = c.call('link.set_state', {'ifname': 'wlan0', 'up': False}, allow=DIS)
    assert valid(env) == {'ifname': 'wlan0', 'up': False}
    assert env['changed'] is True and env['previous'] == {'up': True}
    env = c.call('link.set_state', {'ifname': 'wlan0', 'up': False}, allow=DIS)
    assert env['changed'] is False and len(t.sent) == 1


def test_set_type_changes_only_the_type():
    c, t = caller(fake.world(iftype='station'))
    env = c.call('iface.set_type', {'ifname': 'wlan0', 'iftype': 'monitor'}, allow=DIS)
    r = valid(env)
    assert r == {'ifname': 'wlan0', 'ifindex': fake.IFINDEX, 'wiphy': fake.WIPHY, 'iftype': 'monitor',
                 'mac': '02:00:00:00:00:01'}
    assert env['changed'] is True and env['previous'] == {'iftype': 'station'}
    assert t.sent == [{'cmd': 'NL80211_CMD_SET_INTERFACE',
                       'attrs': {'NL80211_ATTR_IFINDEX': fake.IFINDEX, 'NL80211_ATTR_IFTYPE': 6}}]
    env = c.call('iface.set_type', {'ifname': 'wlan0', 'iftype': 'monitor'}, allow=DIS)
    assert env['changed'] is False and len(t.sent) == 1


def test_set_monitor_flags_with_gauges():
    w = monitor_world(fcsfail_gauges=(0, 0))
    w['ethtool']['names'] = []
    w['ethtool']['values'] = []
    w = fake.with_live_gauges(w)
    c, t = caller(w)
    env = c.call('iface.set_monitor_flags', {'ifname': 'wlan0', 'flags': []})
    assert env['changed'] is False and t.sent == []
    assert valid(env) == {'ifname': 'wlan0', 'flags': [], 'active': {'fcsfail_if': False, 'fcsfail_vif': False}}


def test_set_monitor_flags_without_gauges_says_unknown(monkeypatch):
    # a build that reads fcsfail but reports no gauges: the request goes out and its effect cannot be read back
    monkeypatch.setattr(M, 'nl80211', dict(M.nl80211, monitor_flags_read=['FCSFAIL']))
    c, t = caller(monitor_world())
    env = c.call('iface.set_monitor_flags', {'ifname': 'wlan0', 'flags': []})
    r = valid(env)
    assert r['active'] == {'fcsfail_if': 'unknown', 'fcsfail_vif': 'unknown'}
    assert env['changed'] is None and env['previous'] == {'flags': 'unknown'}
    # no IFTYPE: the kernel itself refuses monitor flags on a non-monitor (EINVAL), so no type can change on the side
    assert t.sent[0]['attrs'] == {'NL80211_ATTR_IFINDEX': fake.IFINDEX, 'NL80211_ATTR_MNTR_FLAGS': []}
    assert any('unknown' in x for x in env['warnings'])


def test_clearing_the_flags_of_a_build_that_reads_none_sends_nothing(monkeypatch):
    # a manifest that reads no monitor flag (monitor_flags_read []): none is in force, so [] changes nothing,
    # and sending it would still make the driver re-open the interface (its change_iface runs netdev_open)
    monkeypatch.setattr(M, 'nl80211', dict(M.nl80211, monitor_flags_read=[]))
    c, t = caller(monitor_world())
    env = c.call('iface.set_monitor_flags', {'ifname': 'wlan0', 'flags': []})
    assert valid(env)['flags'] == [] and env['changed'] is False and env['previous'] == {'flags': []}
    assert t.sent == []


def test_set_channel_5ghz_blocks_and_idempotency():
    c, t = caller(monitor_world())
    env = c.call('iface.set_channel', {'ifname': 'wlan0', 'freq': 5180, 'width': 80})
    assert valid(env) == {'ifname': 'wlan0', 'freq': 5180, 'width': 80, 'center_freq1': 5210}
    # the recorded interface is on channel 6 without HT
    assert env['changed'] is True and env['previous'] == {'freq': 2437, 'width': '20_noht', 'center_freq1': 2437}
    a = t.sent[0]['attrs']
    assert (a['NL80211_ATTR_WIPHY_FREQ'], a['NL80211_ATTR_CENTER_FREQ1']) == (5180, 5210)
    assert a['NL80211_ATTR_CHANNEL_WIDTH'] == M.value('nl80211_chan_width', 'NL80211_CHAN_WIDTH_80')
    env = c.call('iface.set_channel', {'ifname': 'wlan0', 'freq': 5180, 'width': 80})
    assert env['changed'] is False and len(t.sent) == 1
    assert valid(c.call('iface.set_channel', {'ifname': 'wlan0', 'freq': 5745, 'width': 40}))['center_freq1'] == 5755


def test_set_channel_offers_no_160():
    # the chip does 20/40/80 (its VHT capability has no 160 MHz support; the kernel refuses 160 with EINVAL)
    c, t = caller(monitor_world())
    env = c.call('iface.set_channel', {'ifname': 'wlan0', 'freq': 5500, 'width': 160})
    assert env['error']['code'] == 'invalid_argument' and t.sent == []


def test_set_channel_reads_the_channel_back():
    w = monitor_world()
    c, t = caller(w)

    class Deaf(fake.FakeTransport):
        def nl80211(self, cmd, attrs=None, dump=False):
            if cmd == 'NL80211_CMD_SET_CHANNEL':
                self.sent.append({'cmd': cmd, 'attrs': attrs})
                return []  # acked, and the driver kept its old channel
            return fake.FakeTransport.nl80211(self, cmd, attrs, dump)

    env = ops.Caller(M, ops.REGISTRY, Deaf(w)).call('iface.set_channel', {'ifname': 'wlan0', 'freq': 5180,
                                                                          'width': 80})
    assert env['ok'] is False and env['error']['code'] == 'kernel'
    assert '2437' in env['error']['message'] and '5180' in env['error']['message']


def test_set_channel_needs_a_center_for_40_on_2ghz_and_a_real_block():
    c, t = caller(monitor_world())
    env = c.call('iface.set_channel', {'ifname': 'wlan0', 'freq': 2437, 'width': 40})
    assert env['error']['code'] == 'invalid_argument' and 'center_freq1' in env['error']['message']
    env = c.call('iface.set_channel', {'ifname': 'wlan0', 'freq': 2437, 'width': 40, 'center_freq1': 2447})
    assert valid(env)['center_freq1'] == 2447
    env = c.call('iface.set_channel', {'ifname': 'wlan0', 'freq': 5700, 'width': 160})
    assert env['error']['code'] == 'invalid_argument'


def test_add_monitor_and_del_are_idempotent():
    c, t = caller()
    env = c.call('iface.add_monitor', {'adapter': 'phy0', 'name': 'mon0'})
    vif = fake.recorded_vif()
    assert valid(env) == {'ifname': 'mon0', 'ifindex': vif['ifindex'], 'wiphy': fake.WIPHY, 'iftype': 'monitor',
                          'mac': vif['mac']}
    assert env['changed'] is True and env['previous'] == {'exists': False}
    env = c.call('iface.add_monitor', {'adapter': 'phy0', 'name': 'mon0'})
    assert env['changed'] is False and len(t.sent) == 1
    env = c.call('iface.add_monitor', {'adapter': 'phy0', 'name': 'mon1'})
    assert env['error']['code'] == 'busy'
    env = c.call('iface.del', {'ifname': 'mon0'}, allow=DIS)
    assert valid(env) == {'ifname': 'mon0', 'deleted': True} and env['changed'] is True
    env = c.call('iface.del', {'ifname': 'mon0'}, allow=DIS)
    assert valid(env) == {'ifname': 'mon0', 'deleted': False} and env['changed'] is False
    assert c.call('iface.del', {'ifname': 'wlan9'}, allow=DIS)['error']['code'] == 'not_our_driver'


def test_add_monitor_name_taken_by_another_type():
    c, t = caller(fake.world(iftype='station'))
    env = c.call('iface.add_monitor', {'adapter': 'phy0', 'name': 'wlan0'})
    assert env['error']['code'] == 'invalid_argument' and t.sent == []


def test_dry_run_of_a_write_sends_nothing():
    c, t = caller(fake.world(iftype='station'))
    env = c.call('iface.set_type', {'ifname': 'wlan0', 'iftype': 'monitor'}, dry_run=True)
    assert env['ok'] is True and env['would_send'][0]['cmd'] == 'NL80211_CMD_SET_INTERFACE' and t.sent == []


def test_set_channel_at_20_on_a_no_ht_channel_sends_nothing():
    # the driver reports a monitor channel as 20 MHz no-HT and programs 20 and 20_noht alike
    c, t = caller(monitor_world())
    env = c.call('iface.set_channel', {'ifname': 'wlan0', 'freq': 2437, 'width': 20})
    assert valid(env) == {'ifname': 'wlan0', 'freq': 2437, 'width': 20, 'center_freq1': 2437}
    assert env['changed'] is False and t.sent == []


def test_del_refuses_the_adapters_own_interface_before_sending():
    # the kernel closes the netdev before the driver refuses (it stays down): never send it
    c, t = caller()
    env = c.call('iface.del', {'ifname': 'wlan0'}, allow=DIS)
    assert env['error']['code'] == 'invalid_argument' and t.sent == []
    assert 'monitor vif' in env['error']['message'] and 'iface.list' in env['error']['hint']


def test_set_type_refuses_the_monitor_vif():
    c, t = caller(fake.world(with_vif=True))
    env = c.call('iface.set_type', {'ifname': 'mon0', 'iftype': 'station'}, allow=DIS)
    assert env['error']['code'] == 'invalid_argument' and t.sent == []
    assert 'iface.del' in env['error']['hint']


def test_set_monitor_flags_on_the_vif_needs_a_module_that_reads_them(monkeypatch):
    # a module that does not read fcsfail has no per-interface monitor state for its vif: the request would
    # retype the adapter's interface (the vif's netdev private data is the adapter's)
    monkeypatch.setattr(M, 'nl80211', dict(M.nl80211, monitor_flags_read=[]))
    c, t = caller(fake.world(with_vif=True))
    env = c.call('iface.set_monitor_flags', {'ifname': 'mon0', 'flags': []})
    assert env['error']['code'] == 'unsupported' and t.sent == []
    # one that reads it keeps the vif's flag apart from the adapter's interface (its fcsfail_vif gauge)
    monkeypatch.setattr(M, 'nl80211', dict(M.nl80211, monitor_flags_read=['FCSFAIL']))
    w = fake.with_live_gauges(fake.world(with_vif=True))
    c, t = caller(w)
    env = c.call('iface.set_monitor_flags', {'ifname': 'mon0', 'flags': ['fcsfail']})
    assert valid(env)['active'] == {'fcsfail_if': False, 'fcsfail_vif': True}
    assert env['changed'] is True and env['previous'] == {'flags': []}
    assert t.sent[0]['attrs'] == {'NL80211_ATTR_IFINDEX': w['ifaces']['mon0']['ifindex'],
                                  'NL80211_ATTR_MNTR_FLAGS': ['NL80211_MNTR_FLAG_FCSFAIL']}


def test_add_monitor_on_an_existing_vif_with_other_flags_is_refused():
    w = fake.with_live_gauges(fake.world(with_vif=True))
    w['ifaces']['mon0']['fcsfail'] = True
    c, t = caller(w)
    env = c.call('iface.add_monitor', {'adapter': 'phy0', 'name': 'mon0'})
    assert env['error']['code'] == 'invalid_argument' and t.sent == []
    assert 'iface.set_monitor_flags' in env['error']['hint']
    w['ifaces']['mon0']['fcsfail'] = False
    env = c.call('iface.add_monitor', {'adapter': 'phy0', 'name': 'mon0'})
    assert env['changed'] is False and t.sent == []


def test_a_second_vif_is_refused_before_sending():
    # the module is the manifest's, whose facts say how many vifs an adapter takes (api/nl80211.json monitor_vif)
    c, t = caller(fake.world(with_vif=True))
    env = c.call('iface.add_monitor', {'adapter': 'phy0', 'name': 'mon1'})
    e = env['error']
    assert e['code'] == 'busy' and e['retryable'] is False and t.sent == []
    assert 'mon0' in e['message'] and 'iface.del' in e['hint']
    assert '1 monitor vif' in e['message']


def test_the_vif_limit_is_the_generated_fact(monkeypatch):
    monkeypatch.setattr(M, 'nl80211', dict(M.nl80211, monitor_vif=dict(M.nl80211['monitor_vif'], max_per_adapter=2)))
    c, t = caller(fake.world(with_vif=True))
    env = c.call('iface.add_monitor', {'adapter': 'phy0', 'name': 'mon1'})
    # the facts allow a second vif, so the request goes out; this fake's driver refuses it as the real one does
    assert [s['cmd'] for s in t.sent] == ['NL80211_CMD_NEW_INTERFACE']
    assert env['error']['code'] == 'busy' and env['error']['errno_name'] == 'EBUSY'


def test_a_module_the_manifest_does_not_describe_meets_the_kernel(monkeypatch):
    # no rtw_api: the manifest's limit is not this module's fact, so the kernel answers (EBUSY, nothing created)
    c, t = caller(fake.world(with_vif=True, rtw_api=None))
    env = c.call('iface.add_monitor', {'adapter': 'phy0', 'name': 'mon1'})
    assert [s['cmd'] for s in t.sent] == ['NL80211_CMD_NEW_INTERFACE']
    e = env['error']
    assert e['code'] == 'busy' and e['retryable'] is False and 'mon1' not in t.w['ifaces']


def test_set_channel_needs_monitors_only_up_on_the_adapter():
    # cfg80211_set_monitor_channel: EBUSY unless at least one interface of the wiphy runs and all that run are
    # monitors; the op checks the same before sending
    w = fake.world(with_vif=True, iftype='station')
    w['ifaces']['mon0']['up'] = True
    c, t = caller(w)
    env = c.call('iface.set_channel', {'ifname': 'mon0', 'freq': 2412})
    e = env['error']
    assert e['code'] == 'wrong_state' and t.sent == [] and e['retryable'] is False
    assert 'wlan0' in e['message'] and 'link.set_state' in e['hint']
    w['ifaces']['wlan0']['up'] = False
    assert valid(c.call('iface.set_channel', {'ifname': 'mon0', 'freq': 2412}))['freq'] == 2412
    w['ifaces']['mon0']['up'] = False
    env = c.call('iface.set_channel', {'ifname': 'mon0', 'freq': 2437})
    assert env['error']['code'] == 'wrong_state' and 'no interface of' in env['error']['message']


def test_set_channel_reads_the_interface_once_before_and_once_after_its_write():
    # the preconditions, the monitors-only check and the op share one GET_INTERFACE of the interface; the write
    # forgets it, so the read-back after the write is a fresh one
    w = fake.world(with_vif=True, iftype='station')
    w['ifaces']['mon0']['up'] = True
    w['ifaces']['wlan0']['up'] = False
    c, t = caller(w)
    assert valid(c.call('iface.set_channel', {'ifname': 'mon0', 'freq': 2412}))['freq'] == 2412
    gets = [x for x in t.calls if x == ('nl80211', 'NL80211_CMD_GET_INTERFACE')]
    assert len(gets) == 3, t.calls      # the dump, the one read before the write, the read-back after it
    t.calls[:] = []
    env = c.call('iface.set_channel', {'ifname': 'mon0', 'freq': 2437}, dry_run=True)
    assert env['ok'] is True and t.sent[-1]['cmd'] == 'NL80211_CMD_SET_CHANNEL'
    gets = [x for x in t.calls if x == ('nl80211', 'NL80211_CMD_GET_INTERFACE')]
    assert len(gets) == 2, t.calls      # a dry run sends nothing, so there is no read-back


def test_the_channels_are_decoded_once_per_wiphy_view():
    # Live.channels decodes the GET_WIPHY dump Live holds for the call; a second ask reuses that decode, and the
    # next call (a new Live) decodes its own dump
    c, t = caller(fake.world(iftype='monitor'))
    ctx = ops.Context(M, t, False, 5000)
    wiphy = ctx.live.iface('wlan0')['wiphy']
    first = ctx.live.channels(wiphy)
    assert first and ctx.live.channels(wiphy) is first
    again = ops.Context(M, t, False, 5000).live.channels(wiphy)
    assert again is not first and again == first


def test_the_monitors_only_hint_names_the_type_fix_the_catalog_gives(monkeypatch):
    # "or make it a monitor with X" comes from the method's own iface_type monitor precondition (fixed_by),
    # with the allow that op needs; a method without one gets no such clause
    w = fake.world(with_vif=True, iftype='station')
    w['ifaces']['mon0']['up'] = True
    c, t = caller(w)
    hint = c.call('iface.set_channel', {'ifname': 'mon0', 'freq': 2412})['error']['hint']
    fix = M.methods[[p for p in M.methods['iface.set_channel']['x-preconditions']
                     if p.get('iface_type') == 'monitor'][0]['fixed_by']]
    assert "make it a monitor with %s {\"ifname\": \"wlan0\", \"iftype\": \"monitor\"}" % fix['name'] in hint
    assert hint.endswith(', which is %s: allow it (CLI --allow %s, Python allow=[\'%s\'], MCP "allow": ["%s"])'
                         % ((fix['x-safety'],) * 4)), hint
    only = dict(M.methods['iface.set_channel'])
    only['x-preconditions'] = [p for p in only['x-preconditions'] if 'up_ifaces' in p]
    monkeypatch.setitem(M.methods, 'iface.set_channel', only)
    hint = c.call('iface.set_channel', {'ifname': 'mon0', 'freq': 2412})['error']['hint']
    assert 'make it a monitor' not in hint and 'link.set_state' in hint and t.sent == []


def test_a_dry_run_result_is_null_and_says_what_would_change(monkeypatch):
    # nothing happened, so there is no result to describe; changed and previous say what the write would do
    c, t = caller()
    env = c.call('iface.add_monitor', {'adapter': 'phy0', 'name': 'mon0'}, dry_run=True)
    assert env['ok'] is True and env['result'] is None and env['changed'] is True and t.sent == []
    assert env['would_send'][0]['cmd'] == 'NL80211_CMD_NEW_INTERFACE' and env['previous'] == {'exists': False}
    # a build that reads fcsfail and reports no gauges: the request would go out, its effect unknown
    monkeypatch.setattr(M, 'nl80211', dict(M.nl80211, monitor_flags_read=['FCSFAIL']))
    env = c.call('iface.set_monitor_flags', {'ifname': 'wlan0', 'flags': []}, dry_run=True)
    assert env['result'] is None and not any('was sent' in x for x in env['warnings']), env['warnings']
    assert any('would be sent' in x for x in env['warnings'])
