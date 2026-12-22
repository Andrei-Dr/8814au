# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""station.link over the fake kernel: what `iw dev IF link` prints, from nl80211 alone: the BSS cfg80211 marks as
the interface's (the GET_SCAN entry with a status), then the AP's own station entry (GET_STATION of that BSSID).
Not linked is a normal answer, never an error."""
import errno

import fake
from rtl8814au import _schema, ops
from rtl8814au.manifest import load
from rtl8814au.transport import TransportError

M = load()
OP = 'station.link'
AP = '02:00:00:00:02:01'
OTHER = '02:00:00:00:02:02'
SSID = b'rtl8814au-test'
IES = b'\x00' + bytes([len(SSID)]) + SSID + b'\x01\x04\x82\x84\x8b\x96' + b'\x03\x01\x06'
STATUS = dict((n[len('NL80211_BSS_STATUS_'):].lower(), v) for n, v in M.enums['nl80211_bss_status'])
# what this driver fills for its AP (rtw_cfg80211_fill_sta_info), as tests/test_ops_station.py has it
AP_STA = {'NL80211_STA_INFO_SIGNAL': -41, 'NL80211_STA_INFO_INACTIVE_TIME': 120,
          'NL80211_STA_INFO_RX_PACKETS': 1000, 'NL80211_STA_INFO_TX_PACKETS': 900,
          'NL80211_STA_INFO_TX_BITRATE': {'NL80211_RATE_INFO_BITRATE32': 8667, 'NL80211_RATE_INFO_VHT_MCS': 9,
                                          'NL80211_RATE_INFO_VHT_NSS': 2, 'NL80211_RATE_INFO_80_MHZ_WIDTH': True}}


def entry(bssid, status=None, freq=5180):
    b = {'NL80211_BSS_BSSID': bssid, 'NL80211_BSS_FREQUENCY': freq, 'NL80211_BSS_BEACON_INTERVAL': 100,
         'NL80211_BSS_INFORMATION_ELEMENTS': IES, 'NL80211_BSS_SIGNAL_MBM': -4100, 'NL80211_BSS_SEEN_MS_AGO': 800}
    if status is not None:
        b['NL80211_BSS_STATUS'] = STATUS[status]
    return b


def station(bsses, stations=None):
    w = fake.world(iftype='station')
    fake.with_bsses(w, 'wlan0', bsses)
    if stations is not None:
        fake.with_stations(w, 'wlan0', stations)
    return w


def call(w, ifname='wlan0', transport=None):
    return ops.Caller(M, ops.REGISTRY, transport or fake.FakeTransport(w)).call(OP, {'ifname': ifname})


def valid(env):
    assert env['ok'] is True, env
    assert _schema.validate(env['result'], M.methods[OP]['result']['schema'], M.schemas) == []
    return env['result']


NOT_LINKED = {'connected': False, 'status': None, 'bssid': None, 'ssid': None, 'freq_mhz': None,
              'beacon_interval_tu': None, 'station': None}


def test_a_linked_station_answers_what_iw_link_prints():
    class Seen(fake.FakeTransport):
        def nl80211(self, cmd, attrs=None, dump=False):
            if cmd == 'NL80211_CMD_GET_STATION':
                gets.append((dict(attrs), dump))
            return super(Seen, self).nl80211(cmd, attrs, dump)
    gets = []
    w = station([entry(OTHER), entry(AP, 'associated')], {AP: AP_STA})
    env = call(w, transport=Seen(w))
    r = valid(env)
    assert dict((k, r[k]) for k in ('ifname', 'connected', 'status', 'bssid', 'ssid', 'freq_mhz',
                                    'beacon_interval_tu')) == {
        'ifname': 'wlan0', 'connected': True, 'status': 'associated', 'bssid': AP, 'ssid': 'rtl8814au-test',
        'freq_mhz': 5180, 'beacon_interval_tu': 100}
    s = r['station']
    assert s['mac'] == AP and s['signal_dbm'] == -41 and s['rx_packets'] == 1000 and s['tx_packets'] == 900
    assert s['tx_bitrate']['kbps'] == 866700 and s['rx_bitrate'] is None and s['rx_bytes'] is None
    assert env['warnings'] == []
    # the AP's entry is asked for by its BSSID (a doit, as iw does), not found in a dump
    assert gets == [({'NL80211_ATTR_IFINDEX': w['ifaces']['wlan0']['ifindex'], 'NL80211_ATTR_MAC': AP}, False)], gets


def test_a_station_with_no_linked_bss_is_not_connected_and_no_error():
    r = valid(call(station([entry(AP), entry(OTHER)])))
    assert dict((k, r[k]) for k in NOT_LINKED) == NOT_LINKED


def test_a_monitor_interface_is_not_connected():
    r = valid(call(fake.world()))
    assert r['connected'] is False and r['station'] is None


def test_the_monitor_vif_is_not_connected():
    r = valid(call(fake.world(with_vif=True), ifname='mon0'))
    assert r['connected'] is False and r['station'] is None


def test_a_link_gone_between_the_reads_keeps_the_bss_and_says_the_station_entry_is_gone():
    env = call(station([entry(AP, 'associated')], {}))
    r = valid(env)
    assert r['connected'] is True and r['bssid'] == AP and r['station'] is None
    assert any(AP in x and 'no station entry' in x for x in env['warnings']), env['warnings']


def test_authenticated_and_ibss_joined_are_linked_states_as_iw_reports_them():
    for status in ('authenticated', 'ibss_joined'):
        r = valid(call(station([entry(AP, status)], {AP: AP_STA})))
        assert r['connected'] is True and r['status'] == status and r['station']['mac'] == AP


def test_an_entry_of_another_interface_is_not_this_ones_link():
    class Foreign(fake.FakeTransport):
        def nl80211(self, cmd, attrs=None, dump=False):
            out = super(Foreign, self).nl80211(cmd, attrs, dump)
            if cmd == 'NL80211_CMD_GET_SCAN':
                out = [{'cmd': 'NL80211_CMD_NEW_SCAN_RESULTS',
                        'attrs': {'NL80211_ATTR_IFINDEX': 9999, 'NL80211_ATTR_BSS': entry(OTHER, 'associated')}}] + out
            return out
    w = station([entry(AP)])
    r = valid(call(w, transport=Foreign(w)))
    assert r['connected'] is False


def test_a_kernel_error_of_the_station_read_other_than_enoent_is_not_hidden():
    class Broken(fake.FakeTransport):
        def nl80211(self, cmd, attrs=None, dump=False):
            if cmd == 'NL80211_CMD_GET_STATION':
                raise TransportError(errno.EIO, 'Input/output error')
            return super(Broken, self).nl80211(cmd, attrs, dump)
    w = station([entry(AP, 'associated')], {AP: AP_STA})
    env = call(w, transport=Broken(w))
    assert env['ok'] is False and env['error']['code'] == 'kernel', env


def test_errors():
    assert call(fake.world(), ifname='nosuchif99')['error']['code'] == 'not_found'
