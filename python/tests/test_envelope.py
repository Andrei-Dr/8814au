# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Every answer of call() is an Envelope of the catalog: ok or error, nothing else, no key the schema lacks."""
import copy

import fake
from rtl8814au import _schema, ops
from rtl8814au.manifest import load

M = load()
ENV = {'$ref': '#/components/schemas/Envelope'}
# iface.send_frame's frame: opaque filler past its first two octets (a management subtype the modeled wiphy lists)
SEND_FRAME = 'd000' + 'ee' * 30


def envelopes():
    # set_txpower needs a base power (owed: base_tx_power)
    w = fake.world(with_vif=True, base_mbm=fake.MODELED_BASE_MBM)
    t = fake.FakeTransport(w)
    c = ops.Caller(M, ops.REGISTRY, t)
    yield c.call('iface.info', {'ifname': 'wlan0'})
    yield c.call('driver.doctor', {})
    yield c.call('iface.info', {'ifname': 'wlan7'})
    yield c.call('link.set_state', {'ifname': 'wlan0', 'up': False})
    yield c.call('link.set_state', {'ifname': 'wlan0', 'up': False}, allow=['disruptive'])
    yield c.call('iface.set_type', {'ifname': 'wlan0', 'iftype': 'monitor'}, dry_run=True)
    yield c.call('iface.set_channel', {'ifname': 'wlan0', 'freq': 2437})
    yield c.call('no.such_op', {})
    yield ops.Caller(M, ops.REGISTRY, fake.FakeTransport(fake.world(rtw_api=None))).call('params.read', {})


def test_every_answer_is_an_envelope():
    for env in envelopes():
        assert _schema.validate(env, ENV, M.schemas) == [], env


def test_the_envelope_is_closed():
    ok = next(envelopes())
    bad = copy.deepcopy(ok)
    bad['extra'] = 1
    assert _schema.validate(bad, ENV, M.schemas) != []
    bad = copy.deepcopy(ok)
    bad['ok'] = False
    assert _schema.validate(bad, ENV, M.schemas) != []


def test_doctor_is_closed():
    env = next(e for e in envelopes() if e['op'] == 'driver.doctor')
    sch = M.methods['driver.doctor']['result']['schema']
    bad = copy.deepcopy(env['result'])
    bad['capabilities']['CAP_SYS_ADMIN'] = True
    assert _schema.validate(bad, sch, M.schemas) != []
    bad = copy.deepcopy(env['result'])
    bad['ops']['iface.info']['why'] = 'x'
    assert _schema.validate(bad, sch, M.schemas) != []


def test_every_write_op_declares_and_keeps_the_shape_of_previous():
    import fake as F
    writes = [m for m in M.catalog['methods'] if m['x-safety'] != 'read']
    assert writes and all('x-previous' in m for m in writes), [m['name'] for m in writes if 'x-previous' not in m]
    writes = [m for m in writes if m['name'] in ops.REGISTRY.ops]  # an op listed ahead of its code cannot run
    runs = [('link.set_state', {'ifname': 'wlan0', 'up': False}, F.world()),
            ('iface.set_type', {'ifname': 'wlan0', 'iftype': 'monitor'}, F.world(iftype='station')),
            ('iface.set_type', {'ifname': 'wlan0', 'iftype': 'monitor'}, F.world()),
            ('iface.set_monitor_flags', {'ifname': 'wlan0', 'flags': []}, F.world()),
            ('iface.set_monitor_flags', {'ifname': 'wlan0', 'flags': []}, F.with_live_gauges(F.world())),
            ('iface.set_channel', {'ifname': 'wlan0', 'freq': 5180, 'width': 80}, F.world()),
            ('iface.set_channel', {'ifname': 'wlan0', 'freq': 2437}, F.world()),
            ('monitor.inject', {'ifname': 'wlan0', 'frames': ['40003c00ffffffffffff02000000000102000000000100000000']}, F.world()),
            ('monitor.exchange', {'ifname': 'wlan0', 'frames': ['40003c00ffffffffffff02000000000102000000000100000000'],
                                  'window_ms': 10}, F.world()),
            ('iface.add_monitor', {'adapter': 'phy0', 'name': 'mon0'}, F.world()),
            ('iface.del', {'ifname': 'mon0'}, F.world(with_vif=True)),
            ('iface.del', {'ifname': 'mon9'}, F.world()),
            ('iface.set_txpower', {'ifname': 'wlan0', 'mode': 'fixed', 'mbm': 1500},
             F.world(base_mbm=F.MODELED_BASE_MBM)),
            ('iface.set_power_save', {'ifname': 'wlan0', 'enabled': False}, F.world(iftype='station')),
            ('iface.set_bitrates', {'ifname': 'wlan0', 'bands': {'2ghz': {'legacy': [1, 2]}}}, F.world()),
            ('adapter.set_wiphy_params', {'adapter': 'phy0', 'retry_short': 48, 'retry_long': 48}, F.world()),
            ('iface.set_mac', {'ifname': 'wlan0', 'mac': '02:00:00:00:10:01'}, F.with_link_down(F.world(), 'wlan0')),
            ('scan.run', {'ifname': 'wlan0'}, F.world(iftype='station')),
            ('iface.send_frame', {'ifname': 'wlan0', 'frame': SEND_FRAME},
             F.with_frame_types(F.world(iftype='station'))),
            ('reg.set', {'alpha2': 'DE'}, F.world()),
            ('params.set', {'name': 'rtw_inject_hold_us', 'value': 250}, F.world()),
            ('sta.connect', CONNECT, F.world()),
            ('sta.disconnect', {'ifname': 'wlan0'}, F.with_connection(F.world()))]
    seen = set()
    for op, args, w in runs:
        env = ops.Caller(M, ops.REGISTRY, F.FakeTransport(w)).call(
            op, args, allow=['disruptive', 'persistent', 'transmit'])
        assert env['ok'] is True, (op, env)
        errs = _schema.validate(env['previous'], M.methods[op]['x-previous'], M.schemas)
        assert errs == [], (op, env['previous'], errs)
        seen.add(op)
    assert seen == set(m['name'] for m in writes)


def test_what_a_write_op_sends_is_what_its_x_transport_declares(monkeypatch):
    import fake as F
    # a build that reads fcsfail, so set_monitor_flags sends (one reading none answers [] without sending)
    monkeypatch.setattr(M, 'nl80211', dict(M.nl80211, monitor_flags_read=['FCSFAIL']))
    runs = [('link.set_state', {'ifname': 'wlan0', 'up': False}, F.world()),
            ('iface.set_type', {'ifname': 'wlan0', 'iftype': 'monitor'}, F.world(iftype='station')),
            ('iface.set_monitor_flags', {'ifname': 'wlan0', 'flags': []}, F.world()),
            ('iface.set_channel', {'ifname': 'wlan0', 'freq': 5180, 'width': 80}, F.world()),
            ('iface.add_monitor', {'adapter': 'phy0', 'name': 'mon0'}, F.world()),
            ('iface.del', {'ifname': 'mon0'}, F.world(with_vif=True)),
            ('iface.set_txpower', {'ifname': 'wlan0', 'mode': 'fixed', 'mbm': 1500},
             F.world(base_mbm=F.MODELED_BASE_MBM)),
            ('iface.set_power_save', {'ifname': 'wlan0', 'enabled': True}, F.world(iftype='station')),
            ('iface.set_bitrates', {'ifname': 'wlan0', 'bands': {'2ghz': {'legacy': [1, 2]}}}, F.world()),
            ('adapter.set_wiphy_params', {'adapter': 'phy0', 'retry_short': 48, 'retry_long': 48}, F.world()),
            ('iface.set_mac', {'ifname': 'wlan0', 'mac': '02:00:00:00:10:01'}, F.with_link_down(F.world(), 'wlan0')),
            ('scan.run', {'ifname': 'wlan0', 'freqs': [2412]}, F.world(iftype='station')),
            ('iface.send_frame', {'ifname': 'wlan0', 'frame': SEND_FRAME},
             F.with_frame_types(F.world(iftype='station'))),
            ('reg.set', {'alpha2': 'DE'}, F.world()),
            ('params.set', {'name': 'rtw_inject_hold_us', 'value': 250}, F.world()),
            ('sta.connect', CONNECT, F.world()),
            ('sta.disconnect', {'ifname': 'wlan0'}, F.with_connection(F.world()))]
    for op, args, w in runs:
        t = F.FakeTransport(w)
        assert ops.Caller(M, ops.REGISTRY, t).call(op, args,
                                                   allow=['disruptive', 'persistent', 'transmit'])['ok'] is True, op
        decl = M.methods[op]['x-transport']
        assert t.sent, op
        for s in t.sent:
            if 'sysfs' in s:
                assert any(d['kind'] == 'sysfs' for d in decl), (op, s)
                continue
            if 'rtnl' in s:
                assert any(d['kind'] == 'rtnetlink' for d in decl), (op, s)
                continue
            if 'wpa_ctrl' in s:
                d = [x for x in decl if x['kind'] == 'wpa_ctrl']
                assert d and s['wpa_ctrl'].split(' ')[0] in d[0]['requests'], (op, s, decl)
                continue
            d = [x for x in decl if x.get('cmd') == s['cmd']]
            assert d, (op, s['cmd'], decl)
            assert set(s['attrs']) <= set(d[0].get('attrs', [])), (op, set(s['attrs']) - set(d[0].get('attrs', [])))


def test_the_registry_is_the_catalog_minus_what_is_pending():
    import json
    import os
    from rtl8814au import manifest
    with open(os.path.join(manifest.api_dir(), 'pending.json'), encoding='utf-8') as f:
        pending = set(p['requires']['op'] for p in json.load(f)['pending'] if 'op' in p['requires'])
    assert set(ops.REGISTRY.ops) == set(M.methods) - pending


# sta.connect over the modeled wpa_supplicant (owed: wpa_ctrl): its network and passphrase
CONNECT = {'ifname': 'wlan0', 'ssid': 'example-net', 'security': 'wpa2-psk', 'passphrase': 'example passphrase'}
CALL_PATH = (fake.SYS_MODULE + '/version', fake.SYS_MODULE + '/srcversion', fake.SYS_MODULE + '/parameters/rtw_api',
             '/proc/self/status')
READS = [('driver.identity', {}), ('driver.doctor', {}), ('ops.list', {}), ('manifest.get', {}), ('adapter.list', {}),
         ('adapter.capabilities', {'adapter': 'phy0'}), ('iface.list', {}), ('iface.info', {'ifname': 'wlan0'}),
         ('counters.read', {'ifname': 'wlan0'}), ('counters.telemetry', {'ifname': 'wlan0'}),
         ('counters.watch', {'ifname': 'wlan0', 'duration_ms': 10}), ('params.read', {}), ('monitor.profile', {'ifname': 'wlan0'}),
         ('reg.get', {}), ('station.list', {'ifname': 'wlan0'}),
         ('scan.results', {'ifname': 'wlan0'}),
         ('sta.status', {'ifname': 'wlan0'}), ('ap.status', {'ifname': 'wlan0'})]


def test_every_call_an_op_makes_is_one_its_x_transport_declares():
    import fake as F
    import os
    import tempfile
    # monitor.capture writes its file for real (the fake runs the engine over a ring nothing is heard on), so it
    # needs a directory of its own, outside the checkout
    with tempfile.TemporaryDirectory(prefix='rtl8814au-envelope-') as capdir:
        runs = [(op, args, F.world()) for op, args in READS] + [
            ('monitor.sample', {'ifname': 'wlan0', 'wait_ms': 100}, F.world()),
            ('monitor.inject',
             {'ifname': 'wlan0', 'frames': ['40003c00ffffffffffff02000000000102000000000100000000']}, F.world()),
            ('monitor.capture', {'ifname': 'wlan0', 'path': os.path.join(capdir, 'cap.pcapng'),
                                 'duration_ms': 100}, F.world()),
            ('monitor.exchange', {'ifname': 'wlan0', 'frames': ['40003c00ffffffffffff02000000000102000000000100000000'],
                                  'window_ms': 10}, F.world())] + [
            ('link.set_state', {'ifname': 'wlan0', 'up': False}, F.world()),
            ('iface.set_type', {'ifname': 'wlan0', 'iftype': 'monitor'}, F.world(iftype='station')),
            ('iface.set_monitor_flags', {'ifname': 'wlan0', 'flags': []}, F.world()),
            ('iface.set_channel', {'ifname': 'wlan0', 'freq': 5180, 'width': 80}, F.world()),
            ('iface.add_monitor', {'adapter': 'phy0', 'name': 'mon0'}, F.world()),
            # the branch where the vif exists already (its answer reads the gauges over ethtool)
            ('iface.add_monitor', {'adapter': 'phy0', 'name': 'mon0'}, F.world(with_vif=True)),
            ('iface.del', {'ifname': 'mon0'}, F.world(with_vif=True)),
            ('iface.set_txpower', {'ifname': 'wlan0', 'mode': 'fixed', 'mbm': 1500},
             F.world(base_mbm=F.MODELED_BASE_MBM)),
            ('iface.set_power_save', {'ifname': 'wlan0', 'enabled': False}, F.world(iftype='station')),
            ('iface.set_bitrates', {'ifname': 'wlan0', 'bands': {'2ghz': {'legacy': [1, 2]}}}, F.world()),
            ('adapter.set_wiphy_params', {'adapter': 'phy0', 'retry_short': 48, 'retry_long': 48}, F.world()),
            ('adapter.wiphy_params', {'adapter': 'phy0'}, F.world()),
            ('iface.set_mac', {'ifname': 'wlan0', 'mac': '02:00:00:00:10:01'}, F.with_link_down(F.world(), 'wlan0')),
            ('scan.run', {'ifname': 'wlan0'}, F.world(iftype='station')),
            ('iface.send_frame', {'ifname': 'wlan0', 'frame': SEND_FRAME},
             F.with_frame_types(F.world(iftype='station'))),
            ('events.watch', {'adapter': 'wlan0', 'duration_ms': 50}, F.world()),
            ('reg.set', {'alpha2': 'DE'}, F.world()),
            ('params.set', {'name': 'rtw_inject_hold_us', 'value': 250}, F.world()),
            ('sta.connect', CONNECT, F.world()),
            ('sta.disconnect', {'ifname': 'wlan0'}, F.with_connection(F.world())),
            # linked, so the AP's own entry is read too (GET_STATION by the BSSID)
            ('station.link', {'ifname': 'wlan0'}, F.with_stations(F.with_bsses(F.world(iftype='station'), 'wlan0', [
                {'NL80211_BSS_BSSID': '02:00:00:00:02:01', 'NL80211_BSS_FREQUENCY': 5180,
                 'NL80211_BSS_STATUS': M.value('nl80211_bss_status', 'NL80211_BSS_STATUS_ASSOCIATED')}]),
                'wlan0', {'02:00:00:00:02:01': {'NL80211_STA_INFO_SIGNAL': -41}}))]
        assert set(op for op, _, _ in runs) == set(ops.REGISTRY.ops)
        for op, args, w in runs:
            t = F.FakeTransport(w)
            assert ops.Caller(M, ops.REGISTRY, t).call(
                op, args, allow=['disruptive', 'persistent', 'transmit'])['ok'] is True, op
            decl = M.methods[op]['x-transport']
            kinds = set(d['kind'] for d in decl)
            # a multicast subscription is no command: an entry's requests name it
            cmds = set(d['cmd'] for d in decl if d.get('cmd')) | set(
                g for d in decl for r in d.get('requests', [])
                for g in ('scan multicast group', 'mlme multicast group', 'config multicast group',
                          'regulatory multicast group') if g in r)
            for kind, detail in t.calls:
                if detail in CALL_PATH:
                    continue  # read by the call path for every op (x-envelope says so), not by the op
                assert kind in kinds, (op, kind, detail, kinds)
                if kind == 'nl80211':
                    assert detail in cmds, (op, detail, cmds)


def test_every_error_code_the_catalog_names_is_one_an_error_envelope_may_carry():
    enum = set(M.schemas['ErrorEnvelope']['properties']['error']['properties']['code']['enum'])
    named = set(M.catalog['x-error-codes'])
    for m in M.catalog['methods']:
        named |= set(e['message'] for e in m.get('errors', []))
    assert named - enum == set(), sorted(named - enum)
    assert enum - set(M.catalog['x-error-codes']) == set()
