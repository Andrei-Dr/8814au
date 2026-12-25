# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""station.list over the fake kernel: the GET_STATION dump of an interface, each field null unless the driver
filled it (never a 0 for a value it did not report)."""
import struct

import fake
from rtl8814au import _nl80211, _schema, ops
from rtl8814au.manifest import load

M = load()
AP = '02:00:00:00:01:01'
CLIENT = '02:00:00:00:01:02'
FLAG = dict((n[len('NL80211_STA_FLAG_'):].lower(), v) for n, v in M.enums['nl80211_sta_flags']
            if not n.startswith('__') and not n.endswith('_MAX'))


def flags(mask, set_):
    """struct nl80211_sta_flag_update as the kernel puts it: mask and set, bits numbered by nl80211_sta_flags."""
    def bits(names):
        return sum(1 << FLAG[n] for n in names)
    return struct.pack('=II', bits(mask), bits(set_))


# what this driver fills (rtw_cfg80211_fill_sta_info): signal, inactive time, connected time, bytes (64-bit, the
# 32-bit form beside while it fits), packets, retries/failed, both rates (the RX one never with the short guard
# interval: the chip's receive status names none), the chains' signal, the flags and, on a station's link, the
# AP's beacon parameters; no average signal
DRIVER_STA = {
    'NL80211_STA_INFO_SIGNAL': -41,
    'NL80211_STA_INFO_INACTIVE_TIME': 120,
    'NL80211_STA_INFO_CONNECTED_TIME': 3600,
    'NL80211_STA_INFO_RX_BYTES': 123456, 'NL80211_STA_INFO_RX_BYTES64': 123456,
    'NL80211_STA_INFO_TX_BYTES': 654321, 'NL80211_STA_INFO_TX_BYTES64': 654321,
    'NL80211_STA_INFO_RX_BITRATE': {'NL80211_RATE_INFO_BITRATE32': 3900, 'NL80211_RATE_INFO_BITRATE': 3900,
                                    'NL80211_RATE_INFO_VHT_MCS': 9, 'NL80211_RATE_INFO_VHT_NSS': 1,
                                    'NL80211_RATE_INFO_80_MHZ_WIDTH': True},
    'NL80211_STA_INFO_BSS_PARAM': {'NL80211_STA_BSS_PARAM_SHORT_SLOT_TIME': True,
                                   'NL80211_STA_BSS_PARAM_DTIM_PERIOD': 3,
                                   'NL80211_STA_BSS_PARAM_BEACON_INTERVAL': 100},
    'NL80211_STA_INFO_RX_PACKETS': 1000,
    'NL80211_STA_INFO_TX_PACKETS': 900,
    'NL80211_STA_INFO_TX_RETRIES': 12,
    'NL80211_STA_INFO_TX_FAILED': 3,
    'NL80211_STA_INFO_TX_BITRATE': {'NL80211_RATE_INFO_BITRATE32': 8667, 'NL80211_RATE_INFO_BITRATE': 8667,
                                    'NL80211_RATE_INFO_VHT_MCS': 9, 'NL80211_RATE_INFO_VHT_NSS': 2,
                                    'NL80211_RATE_INFO_80_MHZ_WIDTH': True, 'NL80211_RATE_INFO_SHORT_GI': True},
    # the codec's shape: {chain index: dBm} (nl80211_put_signal types each chain's attribute by its index)
    'NL80211_STA_INFO_CHAIN_SIGNAL': {0: -40, 1: -43},
    'NL80211_STA_INFO_STA_FLAGS': flags(('authorized', 'authenticated', 'associated', 'wme', 'mfp'),
                                        ('authorized', 'authenticated', 'associated', 'wme')),
}


def caller(w):
    t = fake.FakeTransport(w)
    return ops.Caller(M, ops.REGISTRY, t), t


def valid(env):
    assert env['ok'] is True, env
    assert _schema.validate(env['result'], M.methods[env['op']]['result']['schema'], M.schemas) == []
    return env['result']


def test_a_station_lists_the_ap_it_joined_with_unfilled_fields_null():
    c, t = caller(fake.with_stations(fake.world(iftype='station'), 'wlan0', {AP: DRIVER_STA}))
    env = c.call('station.list', {'ifname': 'wlan0'})
    r = valid(env)
    assert ('nl80211', 'NL80211_CMD_GET_STATION') in t.calls and t.sent == []
    assert r == {'ifname': 'wlan0', 'stations': [{
        'mac': AP, 'signal_dbm': -41, 'signal_avg_dbm': None, 'chain_signal_dbm': [-40, -43],
        'inactive_ms': 120, 'connected_s': 3600,
        'rx_bytes': 123456, 'tx_bytes': 654321, 'rx_packets': 1000, 'tx_packets': 900,
        'tx_retries': 12, 'tx_failed': 3,
        'tx_bitrate': {'kbps': 866700, 'mcs': None, 'vht_mcs': 9, 'vht_nss': 2, 'width_mhz': 80, 'short_gi': True},
        'rx_bitrate': {'kbps': 390000, 'mcs': None, 'vht_mcs': 9, 'vht_nss': 1, 'width_mhz': 80, 'short_gi': False},
        'bss_param': {'dtim_period': 3, 'beacon_interval_tu': 100, 'cts_protection': False,
                      'short_preamble': False, 'short_slot_time': True},
        'flags': {'authorized': True, 'short_preamble': None, 'wme': True, 'mfp': False, 'authenticated': True,
                  'tdls_peer': None, 'associated': True, 'spp_amsdu': None}}]}
    assert env['warnings'] == []


def test_an_ap_client_not_measured_yet_has_a_null_signal_not_a_number():
    # the driver's dump of an AP's client none of whose frames it measured yet: no signal attribute at all
    # (rtw_cfg80211_fill_sta_info), never the -101 dBm its RSSI of -1 read as
    unmeasured = dict((k, v) for k, v in DRIVER_STA.items() if k != 'NL80211_STA_INFO_SIGNAL')
    c, t = caller(fake.with_stations(fake.world(iftype='station'), 'wlan0', {CLIENT: unmeasured}))
    s = valid(c.call('station.list', {'ifname': 'wlan0'}))['stations'][0]
    assert s['mac'] == CLIENT and s['signal_dbm'] is None
    assert s['chain_signal_dbm'] == [-40, -43] and s['inactive_ms'] == 120


def test_every_field_a_kernel_fills_is_decoded():
    full = dict(DRIVER_STA, **{
        'NL80211_STA_INFO_SIGNAL_AVG': -44, 'NL80211_STA_INFO_CONNECTED_TIME': 3600,
        'NL80211_STA_INFO_RX_BYTES': 123456, 'NL80211_STA_INFO_TX_BYTES': 654321,
        # a rate past 6553.5 Mbit/s carries BITRATE32 only; a 16-bit BITRATE alone is the older form
        'NL80211_STA_INFO_RX_BITRATE': {'NL80211_RATE_INFO_BITRATE': 1300, 'NL80211_RATE_INFO_MCS': 7,
                                        'NL80211_RATE_INFO_40_MHZ_WIDTH': True}})
    r = valid(caller(fake.with_stations(fake.world(iftype='station'), 'wlan0', {AP: full}))[0].call('station.list',
                                                                                   {'ifname': 'wlan0'}))
    s, = r['stations']
    assert (s['signal_avg_dbm'], s['connected_s'], s['rx_bytes'], s['tx_bytes']) == (-44, 3600, 123456, 654321)
    assert s['rx_bitrate'] == {'kbps': 130000, 'mcs': 7, 'vht_mcs': None, 'vht_nss': None, 'width_mhz': 40,
                               'short_gi': False}


def test_bss_param_is_null_where_the_driver_left_it_out_and_its_flags_are_false_when_unset():
    # an AP's client, or a station's link before the DTIM period is known: no BSS_PARAM at all
    sta = dict((k, v) for k, v in DRIVER_STA.items() if k != 'NL80211_STA_INFO_BSS_PARAM')
    s, = valid(caller(fake.with_stations(fake.world(iftype='station'), 'wlan0', {AP: sta}))[0].call(
        'station.list', {'ifname': 'wlan0'}))['stations']
    assert s['bss_param'] is None
    # nl80211_send_station puts DTIM period and beacon interval always, each flag only when set
    sta = dict(DRIVER_STA, **{'NL80211_STA_INFO_BSS_PARAM': {
        'NL80211_STA_BSS_PARAM_CTS_PROT': True, 'NL80211_STA_BSS_PARAM_SHORT_PREAMBLE': True,
        'NL80211_STA_BSS_PARAM_DTIM_PERIOD': 1, 'NL80211_STA_BSS_PARAM_BEACON_INTERVAL': 102}})
    s, = valid(caller(fake.with_stations(fake.world(iftype='station'), 'wlan0', {AP: sta}))[0].call(
        'station.list', {'ifname': 'wlan0'}))['stations']
    assert s['bss_param'] == {'dtim_period': 1, 'beacon_interval_tu': 102, 'cts_protection': True,
                              'short_preamble': True, 'short_slot_time': False}


def test_a_rate_without_a_width_flag_is_20_mhz_and_without_a_bitrate_has_null_kbps():
    sta = dict(DRIVER_STA, **{'NL80211_STA_INFO_TX_BITRATE': {'NL80211_RATE_INFO_MCS': 3}})
    s, = valid(caller(fake.with_stations(fake.world(iftype='station'), 'wlan0', {AP: sta}))[0].call(
        'station.list', {'ifname': 'wlan0'}))['stations']
    assert s['tx_bitrate'] == {'kbps': None, 'mcs': 3, 'vht_mcs': None, 'vht_nss': None, 'width_mhz': 20,
                               'short_gi': False}


def test_peers_come_in_the_kernels_order():
    # an AP's clients: the dump is the same command on any interface type (no AP interface reply is recorded, so
    # the interface is the recorded station)
    w = fake.with_stations(fake.world(iftype='station'), 'wlan0', {CLIENT: DRIVER_STA, AP: {}})
    r = valid(caller(w)[0].call('station.list', {'ifname': 'wlan0'}))
    assert [s['mac'] for s in r['stations']] == [CLIENT, AP]
    bare = r['stations'][1]
    assert all(v is None for k, v in bare.items() if k != 'mac')


def test_no_station_is_an_empty_list():
    r = valid(caller(fake.world(iftype='station'))[0].call('station.list', {'ifname': 'wlan0'}))
    assert r == {'ifname': 'wlan0', 'stations': []}


def test_the_monitor_vif_has_no_stations():
    # cfg80211_rtw_dump_station ends the vif's dump at once (-ENOENT), whatever its adapter's interface has
    w = fake.with_stations(fake.world(iftype='station', with_vif=True), 'wlan0', {AP: DRIVER_STA})
    r = valid(caller(w)[0].call('station.list', {'ifname': 'mon0'}))
    assert r == {'ifname': 'mon0', 'stations': []}


def test_unprivileged_reads():
    w = fake.with_stations(fake.world(iftype='station', caps=()), 'wlan0', {AP: DRIVER_STA})
    c, t = caller(w)
    r = valid(c.call('station.list', {'ifname': 'wlan0'}))
    assert [s['mac'] for s in r['stations']] == [AP] and t.sent == []


def test_errors():
    c, _ = caller(fake.world(iftype='station'))
    assert c.call('station.list', {'ifname': 'wlan7'})['error']['code'] == 'not_found'
    assert c.call('station.list', {'ifname': 'wlan9'})['error']['code'] == 'not_our_driver'


def test_a_chain_outside_the_mask_is_null_in_its_place():
    # rtw_cfg80211_fill_chain_signal fills chain i only when mask & BIT(i): a gap keeps the later chains' index
    sta = dict(DRIVER_STA, **{'NL80211_STA_INFO_CHAIN_SIGNAL': {0: -40, 2: -45}})
    s, = valid(caller(fake.with_stations(fake.world(iftype='station'), 'wlan0', {AP: sta}))[0].call(
        'station.list', {'ifname': 'wlan0'}))['stations']
    assert s['chain_signal_dbm'] == [-40, None, -45]


def nla(set_name, name, payload=b'', nested=False):
    """One netlink attribute of SET_NAME, numbered by the vendored names (padded to 4 as the kernel puts it)."""
    n = 4 + len(payload)
    t = M.value(set_name, name) | (0x8000 if nested else 0)
    return struct.pack('=HH', n, t) + payload + b'\0' * (-n % 4)


def test_codec_decodes_a_chain_signal_list_by_index():
    # nl80211_put_signal: one u8 attribute per chain in the mask (its index as the type), each an s8 dBm
    raw = b''.join(struct.pack('=HHb3x', 5, i, v) for i, v in ((0, -40), (2, -45)))
    codec = _nl80211.Codec(M)
    assert codec._value('NL80211_STA_INFO_CHAIN_SIGNAL', 's8-indexed', raw) == {0: -40, 2: -45}


def test_codec_decodes_a_new_station_message_from_its_bytes():
    # nl80211_send_station as the kernel sends it: STA_INFO nested, its TX_BITRATE nested in turn, a gapped
    # CHAIN_SIGNAL and the STA_FLAGS struct; the op reads what the codec makes of these bytes
    si, ri, top = 'nl80211_sta_info', 'nl80211_rate_info', 'nl80211_attrs'
    rate = (nla(ri, 'NL80211_RATE_INFO_BITRATE32', struct.pack('=I', 8667))
            + nla(ri, 'NL80211_RATE_INFO_VHT_MCS', b'\x09') + nla(ri, 'NL80211_RATE_INFO_VHT_NSS', b'\x02')
            + nla(ri, 'NL80211_RATE_INFO_80_MHZ_WIDTH') + nla(ri, 'NL80211_RATE_INFO_SHORT_GI'))
    chains = struct.pack('=HHb3x', 5, 0, -40) + struct.pack('=HHb3x', 5, 2, -45)
    fl = flags(('authorized', 'mfp'), ('authorized',))
    bp = 'nl80211_sta_bss_param'
    bss = (nla(bp, 'NL80211_STA_BSS_PARAM_SHORT_SLOT_TIME')
           + nla(bp, 'NL80211_STA_BSS_PARAM_DTIM_PERIOD', b'\x02')
           + nla(bp, 'NL80211_STA_BSS_PARAM_BEACON_INTERVAL', struct.pack('=H', 100)))
    info = (nla(si, 'NL80211_STA_INFO_INACTIVE_TIME', struct.pack('=I', 120))
            + nla(si, 'NL80211_STA_INFO_BSS_PARAM', bss, nested=True)
            + nla(si, 'NL80211_STA_INFO_SIGNAL', struct.pack('=b', -41))
            + nla(si, 'NL80211_STA_INFO_RX_PACKETS', struct.pack('=I', 1000))
            + nla(si, 'NL80211_STA_INFO_TX_BITRATE', rate, nested=True)
            + nla(si, 'NL80211_STA_INFO_CHAIN_SIGNAL', chains, nested=True)
            + nla(si, 'NL80211_STA_INFO_STA_FLAGS', fl))
    attrs = (nla(top, 'NL80211_ATTR_IFINDEX', struct.pack('=I', 5))
             + nla(top, 'NL80211_ATTR_MAC', bytes.fromhex('020000000101'))
             + nla(top, 'NL80211_ATTR_STA_INFO', info, nested=True))
    genl = struct.pack('=BBH', M.value('nl80211_commands', 'NL80211_CMD_NEW_STATION'), 1, 0) + attrs
    raw = struct.pack('=IHHII', 16 + len(genl), 0x1c, 0x2, 1, 0) + genl
    d = _nl80211.Codec(M).decode(raw)
    assert d['cmd'] == 'NL80211_CMD_NEW_STATION'
    assert d['attrs']['NL80211_ATTR_IFINDEX'] == 5 and d['attrs']['NL80211_ATTR_MAC'] == AP
    assert d['attrs']['NL80211_ATTR_STA_INFO'] == {
        'NL80211_STA_INFO_INACTIVE_TIME': 120, 'NL80211_STA_INFO_SIGNAL': -41, 'NL80211_STA_INFO_RX_PACKETS': 1000,
        'NL80211_STA_INFO_BSS_PARAM': {'NL80211_STA_BSS_PARAM_SHORT_SLOT_TIME': True,
                                       'NL80211_STA_BSS_PARAM_DTIM_PERIOD': 2,
                                       'NL80211_STA_BSS_PARAM_BEACON_INTERVAL': 100},
        'NL80211_STA_INFO_TX_BITRATE': {'NL80211_RATE_INFO_BITRATE32': 8667, 'NL80211_RATE_INFO_VHT_MCS': 9,
                                        'NL80211_RATE_INFO_VHT_NSS': 2, 'NL80211_RATE_INFO_80_MHZ_WIDTH': True,
                                        'NL80211_RATE_INFO_SHORT_GI': True},
        'NL80211_STA_INFO_CHAIN_SIGNAL': {0: -40, 2: -45},
        'NL80211_STA_INFO_STA_FLAGS': fl}
