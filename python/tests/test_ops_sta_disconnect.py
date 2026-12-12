# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""sta.disconnect: wpa_supplicant disconnects, and only the networks sta.connect added are removed."""
import fake
import wpamodel
from rtl8814au import _schema, ops
from rtl8814au.manifest import load

M = load()
OP = 'sta.disconnect'
OURS = {'ssid': wpamodel.NETWORK, 'key_mgmt': 'WPA-PSK', 'psk': wpamodel.PASSPHRASE, 'id_str': 'rtl8814au'}
THEIRS = {'ssid': wpamodel.NETWORK, 'key_mgmt': 'WPA-PSK', 'psk': wpamodel.PASSPHRASE}


def run(d=None, allow=('disruptive',), **kw):
    w = fake.world()
    if d is not None:
        w['daemons'][wpamodel.SUPPLICANT_SOCKET] = d
    t = fake.FakeTransport(w)
    env = ops.Caller(M, ops.REGISTRY, t).call(OP, {'ifname': 'wlan0'}, allow=list(allow), **kw)
    return env, t, w['daemons'].get(wpamodel.SUPPLICANT_SOCKET)


def writes(t):
    return [c for c in t.ctrl_sent if c.split(' ')[0] in wpamodel.WRITES]


def test_a_connection_of_the_sdk_is_disconnected_and_its_network_removed():
    env, t, d = run(wpamodel.Supplicant(connected=OURS))
    assert env['ok'] is True, env
    assert _schema.validate(env['result'], M.methods[OP]['result']['schema'], M.schemas) == []
    assert env['result']['wpa_state'] == 'DISCONNECTED' and env['changed'] is True
    assert env['previous'] == {'wpa_state': 'COMPLETED', 'ssid': wpamodel.NETWORK, 'bssid': '02:00:00:00:00:a1',
                               'network_id': 0, 'ours': True}
    assert writes(t) == ['DISCONNECT', 'REMOVE_NETWORK 0']
    assert d.networks == {}


def test_a_network_the_sdk_did_not_add_is_disconnected_but_kept():
    env, t, d = run(wpamodel.Supplicant(connected=THEIRS))
    assert env['ok'] is True and env['changed'] is True, env
    assert writes(t) == ['DISCONNECT']
    assert list(d.networks) == [0]


def test_a_station_already_disconnected_with_nothing_of_ours_changes_nothing():
    env, t, _ = run()
    assert env['ok'] is True and env['changed'] is False, env
    assert writes(t) == []
    assert env['result']['wpa_state'] == 'DISCONNECTED'


def test_a_leftover_network_of_the_sdk_is_removed_while_disconnected():
    d = wpamodel.Supplicant()
    nid = d._add()
    d.networks[nid].update(OURS)
    env, t, _ = run(d)
    assert env['ok'] is True and env['changed'] is True, env
    assert writes(t) == ['REMOVE_NETWORK %d' % nid]
    assert d.networks == {}


def test_a_dry_run_names_what_it_would_send_and_sends_none():
    env, t, d = run(wpamodel.Supplicant(connected=OURS), allow=(), dry_run=True)
    assert env['ok'] is True and env['dry_run'] is True, env
    assert [x['request'] for x in env['would_send']] == ['DISCONNECT', 'REMOVE_NETWORK 0']
    assert writes(t) == [] and list(d.networks) == [0] and d.state == 'COMPLETED'


def test_it_runs_only_when_disruptive_is_allowed():
    env, t, _ = run(wpamodel.Supplicant(connected=OURS), allow=())
    assert env['error']['code'] == 'invalid_argument' and t.ctrl_sent == []


def test_no_daemon_is_unavailable():
    w = fake.world()
    del w['daemons'][wpamodel.SUPPLICANT_SOCKET]
    t = fake.FakeTransport(w)
    env = ops.Caller(M, ops.REGISTRY, t).call(OP, {'ifname': 'wlan0'}, allow=['disruptive'])
    assert env['error']['code'] == 'unavailable' and t.ctrl_sent == []


def test_a_refused_disconnect_is_a_kernel_error_naming_the_reply():
    d = wpamodel.Supplicant(connected=OURS)
    d.fail.add('DISCONNECT')
    env, _, _ = run(d)
    assert env['error']['code'] == 'kernel', env
    assert env['error']['transport']['request'] == 'DISCONNECT' and env['error']['transport']['reply'] == 'FAIL'
