# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""iface.set_bitrates over the fake kernel: the TX rate mask as nl80211 carries it (bytes and attributes), checked
against the live wiphy's bands, and each refusal typed."""
import errno
import struct

import fake
from rtl8814au import _nl80211, _schema, ops
from rtl8814au.manifest import load

M = load()
RATES = 'NL80211_ATTR_TX_RATES'
LEG, HT, VHT, GI = ('NL80211_TXRATE_LEGACY', 'NL80211_TXRATE_HT', 'NL80211_TXRATE_VHT', 'NL80211_TXRATE_GI')


def world(**kw):
    """fake.world with the bands' rates (owed: band_rates; the recording predates their typing)."""
    return fake.with_band_rates(fake.world(**kw))


def caller(w=None):
    t = fake.FakeTransport(w if w is not None else world())
    return ops.Caller(M, ops.REGISTRY, t), t


def valid(env):
    assert env['ok'] is True, env
    assert _schema.validate(env['result'], M.methods[env['op']]['result']['schema'], M.schemas) == []
    return env['result']


def vht(*per_nss):
    """The 16 bytes of struct nl80211_txrate_vht (__u16 mcs[8], host order) as a list of ints."""
    m = [sum(1 << x for x in mcs) for mcs in per_nss] + [0] * (8 - len(per_nss))
    return list(struct.pack('=8H', *m))


def test_a_mask_goes_out_per_band_in_the_uapis_units():
    c, t = caller()
    env = c.call('iface.set_bitrates', {'ifname': 'wlan0', 'bands': {
        '2ghz': {'legacy': [1, 5.5, 54], 'ht_mcs': [0, 7, 15], 'gi': 'lgi'},
        '5ghz': {'legacy': [6, 24], 'vht_mcs': [[0, 1, 9], [0]]}}})
    r = valid(env)
    assert t.sent == [{'cmd': 'NL80211_CMD_SET_TX_BITRATE_MASK', 'attrs': {
        'NL80211_ATTR_IFINDEX': fake.IFINDEX,
        RATES: {0: {LEG: [2, 11, 108], HT: [0, 7, 15], GI: 2}, 1: {LEG: [12, 48], VHT: vht([0, 1, 9], [0])}}}}]
    assert r['cleared'] is False and r['standing'] == 'requested' and r['scope'] == 'interface'
    assert r['bands']['2ghz'] == {'legacy_mbps': [1, 5.5, 54], 'legacy_raw': [2, 11, 108], 'ht_mcs': [0, 7, 15],
                                  'vht_mcs': None, 'vht_raw': None, 'gi': 'lgi'}
    assert r['bands']['5ghz']['vht_mcs'] == [[0, 1, 9], [0]] and r['bands']['5ghz']['vht_raw'] == vht([0, 1, 9], [0])
    assert env['previous'] == {'bands': None} and env['changed'] is None
    assert any('no read path' in w for w in env['warnings'])


def test_the_mask_encodes_as_nested_bands_of_tx_rate_attributes():
    codec = _nl80211.Codec(M)
    raw = codec.encode('NL80211_CMD_SET_TX_BITRATE_MASK', {'NL80211_ATTR_IFINDEX': 3, RATES: {
        0: {LEG: [2, 4], GI: 2}}})
    leg = struct.pack('=HH', 6, 1) + bytes([2, 4]) + b'\0\0'
    gi = struct.pack('=HH', 5, 4) + bytes([2]) + b'\0\0\0'
    band = struct.pack('=HH', 4 + len(leg) + len(gi), 0) + leg + gi
    top = struct.pack('=HH', 4 + len(band), M.value('nl80211_attrs', RATES)) + band
    assert raw.endswith(top)


def test_no_bands_clears_the_mask_with_no_rates_sent():
    c, t = caller()
    r = valid(c.call('iface.set_bitrates', {'ifname': 'wlan0'}))
    assert t.sent == [{'cmd': 'NL80211_CMD_SET_TX_BITRATE_MASK', 'attrs': {'NL80211_ATTR_IFINDEX': fake.IFINDEX}}]
    assert r['cleared'] is True and r['bands'] == {}


def refused(args, code, w=None):
    c, t = caller(w)
    env = c.call('iface.set_bitrates', dict({'ifname': 'wlan0'}, **args))
    assert env['ok'] is False, env
    assert env['error']['code'] == code, env['error']
    assert code in [e['message'] for e in M.methods['iface.set_bitrates']['errors']], 'the catalog lists no %s' % code
    return env['error'], t


def test_a_rate_the_band_lacks_is_refused_with_the_bands_rates_and_nothing_sent():
    e, t = refused({'bands': {'5ghz': {'legacy': [1]}}}, 'invalid_argument')
    assert t.sent == [] and '6' in e['hint'] and '54' in e['hint']


def test_an_mcs_the_band_lacks_is_refused_and_nothing_sent():
    e, t = refused({'bands': {'2ghz': {'ht_mcs': [31]}}}, 'invalid_argument')
    assert t.sent == [] and 'ht_mcs' in e['message']
    e, t = refused({'bands': {'5ghz': {'vht_mcs': [[0], [0], [0], [0]]}}}, 'invalid_argument')
    assert t.sent == [] and 'vht_mcs' in e['message']


def test_a_band_the_adapter_lacks_is_refused_and_nothing_sent():
    e, t = refused({'bands': {'6ghz': {'legacy': [6]}}}, 'invalid_argument')
    assert t.sent == [] and '2ghz' in e['hint']


def test_an_empty_band_is_the_kernels_invalid_argument():
    e, t = refused({'bands': {'2ghz': {'legacy': [], 'ht_mcs': []}}}, 'invalid_argument')
    assert e['errno'] == errno.EINVAL and len(t.sent) == 1


def test_two_bands_without_legacy_rates_are_refused_since_the_kernel_would_drop_the_second():
    e, t = refused({'bands': {'2ghz': {'legacy': []}, '5ghz': {'legacy': []}}}, 'invalid_argument')
    assert t.sent == []


def test_a_band_without_legacy_rates_goes_out_last():
    c, t = caller()
    valid(c.call('iface.set_bitrates', {'ifname': 'wlan0', 'bands': {'2ghz': {'legacy': []}, '5ghz': {'legacy': [6]}}}))
    assert list(t.sent[0]['attrs'][RATES]) == [1, 0]


def test_forced_short_gi_is_the_drivers_unsupported():
    e, t = refused({'bands': {'5ghz': {'gi': 'sgi'}}}, 'unsupported')
    assert e['errno'] == errno.EOPNOTSUPP and 'gi' in e['message'] and len(t.sent) == 1


def test_a_mask_the_driver_cannot_queue_is_busy():
    w = world()
    w['cmd_queue_refused'] = True  # no command thread, or the device going away (world knob)
    e, t = refused({'bands': {'2ghz': {'legacy': [1, 2]}}}, 'busy', w)
    assert e['errno'] == errno.EBUSY and len(t.sent) == 1


def test_the_monitor_vif_is_refused_with_nothing_sent_and_the_hint_names_the_adapters_interface():
    e, t = refused({'ifname': 'mon0', 'bands': {'2ghz': {'legacy': [1]}}}, 'wrong_state', world(with_vif=True))
    assert t.sent == [] and 'wlan0' in e['hint']


def test_a_wiphy_that_reports_no_rates_is_sent_the_request_and_says_so():
    c, t = caller(fake.world())
    env = c.call('iface.set_bitrates', {'ifname': 'wlan0', 'bands': {'2ghz': {'legacy': [1]}}})
    valid(env)
    assert len(t.sent) == 1 and any('reports no rates' in w for w in env['warnings'])
