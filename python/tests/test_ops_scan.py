# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""scan.results over the fake kernel: the GET_SCAN dump of an interface (cfg80211's cache of the BSSes its wiphy
has seen), each field null unless the kernel put it, the information elements as the bytes came with each
element's declared length beside the bytes actually there, and which entries were seen within max_age_ms."""
import struct

import fake
from rtl8814au import _nl80211, _schema, ops
from rtl8814au.manifest import load

M = load()
BSSID = '02:00:00:00:02:01'
OTHER = '02:00:00:00:02:02'
SSID = b'rtl8814au-test'
# SSID, supported rates (1, 2, 5.5, 11 Mbit/s), DS parameter set (channel 6)
IES = b'\x00' + bytes([len(SSID)]) + SSID + b'\x01\x04\x82\x84\x8b\x96' + b'\x03\x01\x06'
B = 'NL80211_BSS_'

# what cfg80211 puts for an entry the driver informed with a beacon frame (rtw_cfg80211_inform_bss ->
# cfg80211_inform_bss_frame; the wiphy's signal type is mBm): no probe response came, so no PRESP_DATA
SEEN = {
    B + 'BSSID': BSSID, B + 'FREQUENCY': 2437, B + 'TSF': 123456789, B + 'BEACON_INTERVAL': 100,
    B + 'CAPABILITY': 0x0411, B + 'INFORMATION_ELEMENTS': IES, B + 'BEACON_IES': IES,
    B + 'BEACON_TSF': 123456789, B + 'SIGNAL_MBM': -4100, B + 'SEEN_MS_AGO': 800,
    B + 'LAST_SEEN_BOOTTIME': 5000000000,
}


def caller(w):
    t = fake.FakeTransport(w)
    return ops.Caller(M, ops.REGISTRY, t), t


def valid(env):
    assert env['ok'] is True, env
    assert _schema.validate(env['result'], M.methods[env['op']]['result']['schema'], M.schemas) == []
    return env['result']


def results(bsses, params=None, **world):
    c, t = caller(fake.with_bsses(fake.world(iftype='station', **world), 'wlan0', bsses))
    env = c.call('scan.results', dict({'ifname': 'wlan0'}, **(params or {})))
    return env, t


def test_a_beacon_seen_entry_with_every_field_the_kernel_put():
    env, t = results([SEEN])
    r = valid(env)
    assert ('nl80211', 'NL80211_CMD_GET_SCAN') in t.calls and t.sent == []
    assert env['warnings'] == []
    assert r == {'ifname': 'wlan0', 'max_age_ms': 30000, 'bsses': [{
        'bssid': BSSID, 'freq_mhz': 2437, 'signal_mbm': -4100, 'chain_signal_dbm': None,
        'seen_ms_ago': 800, 'last_seen_boottime_ns': 5000000000, 'fresh': True,
        'tsf': 123456789, 'beacon_tsf': 123456789, 'beacon_interval_tu': 100, 'capability': 0x0411,
        'status': None, 'ssid': 'rtl8814au-test', 'probe_response_seen': False,
        'ies': IES.hex(), 'beacon_ies': IES.hex(),
        'elements': [{'id': 0, 'declared_len': 14, 'len': 14, 'hex': SSID.hex()},
                     {'id': 1, 'declared_len': 4, 'len': 4, 'hex': '82848b96'},
                     {'id': 3, 'declared_len': 1, 'len': 1, 'hex': '06'}]}]}


def test_an_attribute_the_kernel_did_not_put_is_null_never_0():
    bss = {B + 'BSSID': BSSID, B + 'FREQUENCY': 5180}
    b, = valid(results([bss])[0])['bsses']
    assert b['freq_mhz'] == 5180
    for k in ('signal_mbm', 'chain_signal_dbm', 'seen_ms_ago', 'last_seen_boottime_ns', 'fresh', 'tsf',
              'beacon_tsf', 'beacon_interval_tu', 'capability', 'status', 'ssid', 'ies', 'beacon_ies', 'elements'):
        assert b[k] is None, k
    assert b['probe_response_seen'] is False


def test_a_probe_response_and_the_association_status():
    bss = dict(SEEN, **{B + 'PRESP_DATA': True, B + 'STATUS': M.value('nl80211_bss_status',
                                                                     'NL80211_BSS_STATUS_ASSOCIATED')})
    b, = valid(results([bss])[0])['bsses']
    assert b['probe_response_seen'] is True and b['status'] == 'associated'


def test_a_status_the_vendored_names_lack_reads_unknown_with_a_warning():
    env, _ = results([dict(SEEN, **{B + 'STATUS': 77})])
    assert valid(env)['bsses'][0]['status'] == 'unknown:77'
    assert any('77' in w and 'nl80211_bss_status' in w for w in env['warnings'])


def test_an_element_cut_short_keeps_its_declared_length_beside_the_bytes_there():
    # a vendor element (221) declaring 9 bytes with 3 left, then nothing: the declared length survives
    ies = IES + b'\xdd\x09\x00\x50\xf2'
    b, = valid(results([dict(SEEN, **{B + 'INFORMATION_ELEMENTS': ies})])[0])['bsses']
    assert b['ies'] == ies.hex()
    assert b['elements'][-1] == {'id': 221, 'declared_len': 9, 'len': 3, 'hex': '0050f2'}


def test_a_stray_last_byte_is_an_element_without_a_length():
    ies = IES + b'\x30'
    b, = valid(results([dict(SEEN, **{B + 'INFORMATION_ELEMENTS': ies})])[0])['bsses']
    assert b['elements'][-1] == {'id': 48, 'declared_len': None, 'len': 0, 'hex': ''}


def test_an_ssid_that_is_not_utf8_is_null_and_kept_in_its_element():
    ies = b'\x00\x02\xff\xfe'
    b, = valid(results([dict(SEEN, **{B + 'INFORMATION_ELEMENTS': ies})])[0])['bsses']
    assert b['ssid'] is None and b['elements'][0]['hex'] == 'fffe'


def test_a_hidden_ssid_is_the_empty_string():
    b, = valid(results([dict(SEEN, **{B + 'INFORMATION_ELEMENTS': b'\x00\x00'})])[0])['bsses']
    assert b['ssid'] == ''


def test_entries_seen_before_max_age_ms_are_not_fresh():
    old = dict(SEEN, **{B + 'BSSID': OTHER, B + 'SEEN_MS_AGO': 45000})
    env, _ = results([SEEN, old], {'max_age_ms': 1000})
    r = valid(env)
    assert r['max_age_ms'] == 1000
    assert [(b['bssid'], b['fresh']) for b in r['bsses']] == [(BSSID, True), (OTHER, False)]
    assert env['warnings'] == []


def test_the_max_age_boundary_counts_the_equal_case():
    # the default window: seen exactly max_age_ms ago is still fresh, one ms older is not
    at = dict(SEEN, **{B + 'SEEN_MS_AGO': 30000})
    over = dict(SEEN, **{B + 'BSSID': OTHER, B + 'SEEN_MS_AGO': 30001})
    env, _ = results([at, over])
    r = valid(env)
    assert r['max_age_ms'] == 30000
    assert [(b['bssid'], b['fresh']) for b in r['bsses']] == [(BSSID, True), (OTHER, False)]
    assert env['warnings'] == []


def test_a_warning_when_no_entry_is_fresh():
    # the driver may decline a scan and complete it later with its cached results (deferred scan done):
    # the list is then the cache of an earlier scan, which a caller must be told
    env, _ = results([dict(SEEN, **{B + 'SEEN_MS_AGO': 45000})])
    assert valid(env)['bsses'][0]['fresh'] is False
    assert len(env['warnings']) == 1 and '30000' in env['warnings'][0]


def test_an_empty_cache_is_an_empty_list_with_a_warning():
    env, _ = results([])
    assert valid(env)['bsses'] == [] and len(env['warnings']) == 1


def test_a_negative_max_age_is_refused():
    env, t = results([SEEN], {'max_age_ms': -1})
    assert env['error']['code'] == 'invalid_argument' and t.sent == []


def test_entries_come_in_the_kernels_order():
    other = dict(SEEN, **{B + 'BSSID': OTHER})
    r = valid(results([other, SEEN])[0])
    assert [b['bssid'] for b in r['bsses']] == [OTHER, BSSID]


def test_unprivileged_reads():
    env, t = results([SEEN], caps=())
    assert [b['bssid'] for b in valid(env)['bsses']] == [BSSID] and t.sent == []


def test_errors():
    c, _ = caller(fake.world(iftype='station'))
    assert c.call('scan.results', {'ifname': 'wlan7'})['error']['code'] == 'not_found'
    assert c.call('scan.results', {'ifname': 'wlan9'})['error']['code'] == 'not_our_driver'


def nla(set_name, name, payload=b'', nested=False):
    """One netlink attribute of SET_NAME, numbered by the vendored names (padded to 4 as the kernel puts it)."""
    n = 4 + len(payload)
    t = M.value(set_name, name) | (0x8000 if nested else 0)
    return struct.pack('=HH', n, t) + payload + b'\0' * (-n % 4)


def test_codec_decodes_a_new_scan_results_message_from_its_bytes():
    # nl80211_send_bss as the kernel sends it: BSS nested, a u64 TSF after its PAD, a negative s32 signal, the
    # PRESP_DATA flag, the IEs as bytes and a gapped CHAIN_SIGNAL; the op reads what the codec makes of these bytes
    bs, top = 'nl80211_bss', 'nl80211_attrs'
    chains = struct.pack('=HHb3x', 5, 0, -40) + struct.pack('=HHb3x', 5, 2, -45)
    bss = (nla(bs, 'NL80211_BSS_BSSID', bytes.fromhex('020000000201'))
           + nla(bs, 'NL80211_BSS_FREQUENCY', struct.pack('=I', 2437))
           + nla(bs, 'NL80211_BSS_PAD')
           + nla(bs, 'NL80211_BSS_TSF', struct.pack('=Q', 1 << 40))
           + nla(bs, 'NL80211_BSS_BEACON_INTERVAL', struct.pack('=H', 100))
           + nla(bs, 'NL80211_BSS_CAPABILITY', struct.pack('=H', 0x0411))
           + nla(bs, 'NL80211_BSS_INFORMATION_ELEMENTS', IES)
           + nla(bs, 'NL80211_BSS_SIGNAL_MBM', struct.pack('=i', -4100))
           + nla(bs, 'NL80211_BSS_STATUS', struct.pack('=I', 1))
           + nla(bs, 'NL80211_BSS_SEEN_MS_AGO', struct.pack('=I', 800))
           + nla(bs, 'NL80211_BSS_PRESP_DATA')
           + nla(bs, 'NL80211_BSS_LAST_SEEN_BOOTTIME', struct.pack('=Q', 5000000000))
           + nla(bs, 'NL80211_BSS_CHAIN_SIGNAL', chains, nested=True))
    attrs = (nla(top, 'NL80211_ATTR_GENERATION', struct.pack('=I', 3))
             + nla(top, 'NL80211_ATTR_IFINDEX', struct.pack('=I', 5))
             + nla(top, 'NL80211_ATTR_BSS', bss, nested=True))
    genl = struct.pack('=BBH', M.value('nl80211_commands', 'NL80211_CMD_NEW_SCAN_RESULTS'), 1, 0) + attrs
    raw = struct.pack('=IHHII', 16 + len(genl), 0x1c, 0x2, 1, 0) + genl
    d = _nl80211.Codec(M).decode(raw)
    assert d['cmd'] == 'NL80211_CMD_NEW_SCAN_RESULTS' and d['attrs']['NL80211_ATTR_IFINDEX'] == 5
    assert d['attrs']['NL80211_ATTR_BSS'] == {
        B + 'BSSID': BSSID, B + 'FREQUENCY': 2437, B + 'TSF': 1 << 40, B + 'BEACON_INTERVAL': 100,
        B + 'CAPABILITY': 0x0411, B + 'INFORMATION_ELEMENTS': IES, B + 'SIGNAL_MBM': -4100, B + 'STATUS': 1,
        B + 'SEEN_MS_AGO': 800, B + 'PRESP_DATA': True, B + 'LAST_SEEN_BOOTTIME': 5000000000,
        B + 'CHAIN_SIGNAL': {0: -40, 2: -45}}
