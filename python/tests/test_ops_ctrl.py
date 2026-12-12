# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The ops that drive wpa_supplicant and hostapd over their control sockets, over modeled daemons (owed: wpa_ctrl)."""
import fake
import wpamodel
from rtl8814au import _schema, ops
from rtl8814au.manifest import load

M = load()


def run(op, args=None, w=None, **kw):
    w = w if w is not None else fake.world()
    t = fake.FakeTransport(w)
    return ops.Caller(M, ops.REGISTRY, t).call(op, args or {}, **kw), t


def valid(env):
    assert env['ok'] is True, env
    assert _schema.validate(env['result'], M.methods[env['op']]['result']['schema'], M.schemas) == []
    return env['result']


def connected_world(ssid=wpamodel.NETWORK, key_mgmt='WPA-PSK', id_str='rtl8814au'):
    w = fake.world()
    net = {'ssid': ssid, 'key_mgmt': key_mgmt, 'psk': wpamodel.PASSPHRASE}
    if id_str:
        net['id_str'] = id_str
    aps = dict(wpamodel.APS)
    if ssid not in aps:
        aps[ssid] = dict(aps[wpamodel.NETWORK])
    w['daemons'][wpamodel.SUPPLICANT_SOCKET] = wpamodel.Supplicant(aps=aps, connected=net)
    return w


# sta.status

def test_status_of_a_station_that_is_not_connected():
    env, t = run('sta.status', {'ifname': 'wlan0'})
    r = valid(env)
    assert r == {'ifname': 'wlan0', 'wpa_state': 'DISCONNECTED', 'bssid': None, 'ssid': None, 'freq': None,
                 'network_id': None, 'ours': False, 'key_mgmt': None, 'pairwise_cipher': None,
                 'group_cipher': None, 'ip_address': None}
    assert 'changed' not in env and 'previous' not in env
    assert t.ctrl_sent == ['STATUS']
    assert ('wpa_ctrl', wpamodel.SUPPLICANT_SOCKET) in t.calls


def test_status_of_a_connected_station_parses_every_field():
    r = valid(run('sta.status', {'ifname': 'wlan0'}, connected_world())[0])
    assert r == {'ifname': 'wlan0', 'wpa_state': 'COMPLETED', 'bssid': '02:00:00:00:00:a1', 'ssid': wpamodel.NETWORK,
                 'freq': 2437, 'network_id': 0, 'ours': True, 'key_mgmt': 'WPA2-PSK', 'pairwise_cipher': 'CCMP',
                 'group_cipher': 'CCMP', 'ip_address': '192.0.2.10'}


def test_a_network_the_sdk_did_not_add_is_not_ours():
    r = valid(run('sta.status', {'ifname': 'wlan0'}, connected_world(id_str=None))[0])
    assert r['ours'] is False and r['network_id'] == 0


def test_the_ssid_is_decoded_from_the_daemons_escaped_text():
    ssid = 'café "x" \\ y'
    r = valid(run('sta.status', {'ifname': 'wlan0'}, connected_world(ssid=ssid))[0])
    assert r['ssid'] == ssid


def test_no_daemon_is_unavailable_with_a_hint_to_start_it_and_nothing_sent():
    w = fake.world()
    del w['daemons'][wpamodel.SUPPLICANT_SOCKET]
    env, t = run('sta.status', {'ifname': 'wlan0'}, w)
    assert env['ok'] is False and env['error']['code'] == 'unavailable', env
    assert 'wpa_supplicant' in env['error']['hint'] and '-i wlan0' in env['error']['hint']
    assert '/run/wpa_supplicant' in env['error']['hint']
    assert env['error']['transport']['socket'] == wpamodel.SUPPLICANT_SOCKET
    assert t.ctrl_sent == []


def test_ctrl_dir_names_the_daemons_socket_directory():
    w = fake.world()
    w['daemons']['/var/run/wpa/wlan0'] = w['daemons'].pop(wpamodel.SUPPLICANT_SOCKET)
    env, t = run('sta.status', {'ifname': 'wlan0', 'ctrl_dir': '/var/run/wpa'}, w)
    assert env['ok'] is True, env
    assert ('wpa_ctrl', '/var/run/wpa/wlan0') in t.calls


def test_an_interface_of_another_driver_is_refused_before_the_daemon_is_asked():
    env, t = run('sta.status', {'ifname': 'wlan9'})
    assert env['error']['code'] == 'not_our_driver'
    assert not [c for c in t.calls if c[0] == 'wpa_ctrl']
    env, t = run('sta.status', {'ifname': 'nosuch0'})
    assert env['error']['code'] == 'not_found'
    assert not [c for c in t.calls if c[0] == 'wpa_ctrl']


def test_a_daemon_that_does_not_answer_is_a_timeout():
    w = fake.world()
    w['daemons'][wpamodel.SUPPLICANT_SOCKET].silent.add('STATUS')
    env, _ = run('sta.status', {'ifname': 'wlan0'}, w, timeout_ms=50)
    assert env['error']['code'] == 'timeout' and env['error']['retryable'] is True
    assert env['error']['transport']['request'] == 'STATUS'


def test_a_relative_ctrl_dir_is_refused():
    env, t = run('sta.status', {'ifname': 'wlan0', 'ctrl_dir': 'run/wpa'})
    assert env['error']['code'] == 'invalid_argument'
    assert t.ctrl_sent == []


# ap.status

def test_ap_status_names_the_bss_and_every_client_with_its_flags():
    env, t = run('ap.status', {'ifname': 'wlan0'})
    r = valid(env)
    assert r == {'ifname': 'wlan0', 'state': 'ENABLED', 'ssid': 'example-ap', 'bssid': '02:00:00:00:00:01',
                 'freq': 2437, 'channel': 6,
                 'clients': [{'mac': '02:00:00:00:00:10', 'flags': ['AUTH', 'ASSOC', 'AUTHORIZED', 'WMM', 'HT'],
                              'aid': 1, 'signal_dbm': -41, 'inactive_ms': 300, 'connected_s': 42},
                             {'mac': '02:00:00:00:00:11', 'flags': ['AUTH', 'ASSOC'], 'aid': 2, 'signal_dbm': -67,
                              'inactive_ms': 300, 'connected_s': 42}]}
    assert t.ctrl_sent == ['STATUS', 'STA-FIRST', 'STA-NEXT 02:00:00:00:00:10', 'STA-NEXT 02:00:00:00:00:11']
    assert ('wpa_ctrl', wpamodel.HOSTAPD_SOCKET) in t.calls


def test_an_ap_without_clients_lists_none():
    w = fake.world()
    w['daemons'][wpamodel.HOSTAPD_SOCKET] = wpamodel.Hostapd(stations=[])
    r = valid(run('ap.status', {'ifname': 'wlan0'}, w)[0])
    assert r['clients'] == []


def test_no_hostapd_is_unavailable_with_a_hint_to_start_it():
    w = fake.world()
    del w['daemons'][wpamodel.HOSTAPD_SOCKET]
    env, t = run('ap.status', {'ifname': 'wlan0'}, w)
    assert env['error']['code'] == 'unavailable', env
    assert 'hostapd' in env['error']['hint'] and '/run/hostapd' in env['error']['hint']
    assert t.ctrl_sent == []


def test_a_wpa_supplicant_socket_named_as_hostapd_is_a_kernel_error_naming_the_reply():
    w = fake.world()
    w['daemons'][wpamodel.HOSTAPD_SOCKET] = w['daemons'][wpamodel.SUPPLICANT_SOCKET]
    env, _ = run('ap.status', {'ifname': 'wlan0'}, w)
    assert env['error']['code'] == 'kernel'
    assert env['error']['transport']['request'] == 'STATUS'


def test_a_station_list_that_repeats_ends_with_an_error_instead_of_looping():
    w = fake.world()
    h = wpamodel.Hostapd()
    h.stations = [h.stations[0], h.stations[0]]
    w['daemons'][wpamodel.HOSTAPD_SOCKET] = h
    env, _ = run('ap.status', {'ifname': 'wlan0'}, w)
    assert env['error']['code'] == 'kernel', env
    assert 'twice' in env['error']['message']
