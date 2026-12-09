# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The scrubber the recorder applies at capture: addresses, SSIDs and names never reach a fixture."""
import struct
import unittest

from rtl8814au.conformance.scrub import Scrubber, parse

NAMES = {'enums': {
    'nl80211_attrs': [['NL80211_ATTR_UNSPEC', 0], ['NL80211_ATTR_WIPHY', 1], ['NL80211_ATTR_WIPHY_NAME', 2],
                      ['NL80211_ATTR_IFINDEX', 3], ['NL80211_ATTR_IFNAME', 4], ['NL80211_ATTR_MAC', 6],
                      ['NL80211_ATTR_WIPHY_BANDS', 22], ['NL80211_ATTR_SUPPORTED_IFTYPES', 32],
                      ['NL80211_ATTR_IE', 42], ['NL80211_ATTR_SSID', 52], ['NL80211_ATTR_REG_ALPHA2', 33],
                      ['NL80211_ATTR_EXT_FEATURES', 217], ['NL80211_ATTR_HT_CAPABILITY_MASK', 148],
                      ['NL80211_ATTR_REG_RULES', 34], ['NL80211_ATTR_DFS_REGION', 146]],
    'nl80211_band_attr': [['__NL80211_BAND_ATTR_INVALID', 0], ['NL80211_BAND_ATTR_FREQS', 1],
                          ['NL80211_BAND_ATTR_HT_MCS_SET', 3]],
    'nl80211_frequency_attr': [['__NL80211_FREQUENCY_ATTR_INVALID', 0], ['NL80211_FREQUENCY_ATTR_FREQ', 1],
                               ['NL80211_FREQUENCY_ATTR_DISABLED', 2], ['NL80211_FREQUENCY_ATTR_NO_IR', 3],
                               ['NL80211_FREQUENCY_ATTR_RADAR', 5], ['NL80211_FREQUENCY_ATTR_MAX_TX_POWER', 6],
                               ['NL80211_FREQUENCY_ATTR_DFS_STATE', 7], ['NL80211_FREQUENCY_ATTR_OFFSET', 20]],
    'nl80211_reg_rule_attr': [['__NL80211_REG_RULE_ATTR_INVALID', 0], ['NL80211_ATTR_FREQ_RANGE_START', 2],
                              ['NL80211_ATTR_POWER_RULE_MAX_EIRP', 6]],
    'nl80211_iftype': [['NL80211_IFTYPE_UNSPECIFIED', 0], ['NL80211_IFTYPE_STATION', 2],
                       ['NL80211_IFTYPE_MONITOR', 6]],
}}
MAP = {'sets': {
    'nl80211_attrs': {'NL80211_ATTR_WIPHY': 'u32', 'NL80211_ATTR_WIPHY_NAME': 'string',
                      'NL80211_ATTR_IFINDEX': 'u32', 'NL80211_ATTR_IFNAME': 'string', 'NL80211_ATTR_MAC': 'mac',
                      'NL80211_ATTR_SSID': 'binary', 'NL80211_ATTR_EXT_FEATURES': 'binary',
                      'NL80211_ATTR_REG_ALPHA2': 'string',
                      'NL80211_ATTR_SUPPORTED_IFTYPES': 'flags:nl80211_iftype',
                      'NL80211_ATTR_WIPHY_BANDS': 'indexed:nl80211_band_attr',
                      'NL80211_ATTR_REG_RULES': 'list:nl80211_reg_rule_attr', 'NL80211_ATTR_DFS_REGION': 'u8'},
    'nl80211_band_attr': {'NL80211_BAND_ATTR_FREQS': 'list:nl80211_frequency_attr'},
    'nl80211_frequency_attr': {'NL80211_FREQUENCY_ATTR_FREQ': 'u32', 'NL80211_FREQUENCY_ATTR_DISABLED': 'flag',
                               'NL80211_FREQUENCY_ATTR_NO_IR': 'flag', 'NL80211_FREQUENCY_ATTR_RADAR': 'flag',
                               'NL80211_FREQUENCY_ATTR_MAX_TX_POWER': 'u32', 'NL80211_FREQUENCY_ATTR_DFS_STATE': 'u32',
                               'NL80211_FREQUENCY_ATTR_OFFSET': 'u32'},
    'nl80211_reg_rule_attr': {'NL80211_ATTR_FREQ_RANGE_START': 'u32', 'NL80211_ATTR_POWER_RULE_MAX_EIRP': 'u32'},
}}


def nla(t, payload=b'', nested=False):
    n = 4 + len(payload)
    return struct.pack('=HH', n, t | (0x8000 if nested else 0)) + payload + b'\0' * (-n % 4)


def u32(v):
    return struct.pack('=I', v)


def names_of(data, s):
    return [s.name('nl80211_attrs', t) for t, _ in parse(data)]


class Scrub(unittest.TestCase):
    def setUp(self):
        self.s = Scrubber(NAMES, MAP)

    def test_macs_become_sequential_local_addresses_consistently(self):
        a = nla(6, bytes.fromhex('001122334455'))
        b = nla(6, bytes.fromhex('001122554433'))
        out = self.s.scrub(a) + self.s.scrub(b) + self.s.scrub(a)
        macs = [v for _, v in parse(out)]
        self.assertEqual(macs, [bytes.fromhex('020000000001'), bytes.fromhex('020000000002'),
                                bytes.fromhex('020000000001')])

    def test_ssid_becomes_the_allowlisted_one(self):
        (t, v), = parse(self.s.scrub(nla(52, b'HomeNet')))
        self.assertEqual((t, v), (52, b'rtl8814au-test'))

    def test_interface_and_wiphy_names_are_canonical(self):
        out = self.s.scrub(nla(4, b'wl' b'x001122334455\0') + nla(2, b'phy7\0') + nla(4, b'wlan1\0'))
        self.assertEqual([v for _, v in parse(out)], [b'wlan0\0', b'phy0\0', b'wlan1\0'])
        self.assertEqual([v for _, v in parse(self.s.scrub(nla(4, b'wl' b'x001122334455\0')))], [b'wlan0\0'])

    def test_seeded_interfaces_are_numbered_by_ifindex_not_by_the_order_seen(self):
        """The recorder seeds the scrubber from the interface dump before anything is scrubbed: the adapter's
        interface (the lowest ifindex; a vif is created after it) is wlan0 and 02:00:00:00:00:01 in every fixture of
        a session, whatever order a dump lists them in; a name seen later gets the next label."""
        adapter, vif = ('wl' 'x001122334455\0').encode(), b'mon0\0'
        self.s.seed([(9, vif, bytes.fromhex('021122334455')), (4, adapter, bytes.fromhex('001122334455'))])
        out = self.s.scrub(nla(4, vif) + nla(6, bytes.fromhex('021122334455')) + nla(4, adapter)
                           + nla(6, bytes.fromhex('001122334455')) + nla(4, b'rtwconf1\0'))
        self.assertEqual([v for _, v in parse(out)], [b'wlan1\0', bytes.fromhex('020000000002'), b'wlan0\0',
                                                      bytes.fromhex('020000000001'), b'wlan2\0'])

    def test_a_country_is_kept_only_when_the_recorder_chose_it(self):
        """REG_ALPHA2 is a string: dropped like any other unless the recording kind names the domains it set
        itself; then those (and 00, the world) stay and any other country (the box's own) becomes ZZ."""
        self.assertEqual(parse(self.s.scrub(nla(33, b'DE\0'))), [])
        self.s.alpha2 = frozenset((b'DE', b'00'))
        out = self.s.scrub(nla(33, b'DE\0') + nla(33, b'00\0') + nla(33, b'FR\0'))
        self.assertEqual([v for _, v in parse(out)], [b'DE\0', b'00\0', b'ZZ\0'])

    def test_a_channel_keeps_its_frequency_and_nothing_the_regulatory_domain_decides(self):
        """A channel's flags, its maximum power and its DFS state follow the domain in force, so together they name
        the region the box is in: only the frequency (and its offset) stay, every other attribute is dropped and
        counted, whichever attributes a later kernel adds."""
        ch = (nla(1, u32(5260)) + nla(20, u32(0)) + nla(2) + nla(3) + nla(5) + nla(6, u32(2000)) + nla(7, u32(0))
              + nla(12))
        bands = nla(0, nla(1, nla(1, ch, nested=True), nested=True), nested=True)
        out = self.s.scrub(nla(22, bands, nested=True))
        want = nla(22, nla(0, nla(1, nla(1, nla(1, u32(5260)) + nla(20, u32(0)), nested=True), nested=True),
                              nested=True), nested=True)
        self.assertEqual(out, want)
        self.assertEqual(self.s.dropped, dict(('nl80211_frequency_attr.' + n, 1) for n in (
            'NL80211_FREQUENCY_ATTR_DISABLED', 'NL80211_FREQUENCY_ATTR_NO_IR', 'NL80211_FREQUENCY_ATTR_RADAR',
            'NL80211_FREQUENCY_ATTR_MAX_TX_POWER', 'NL80211_FREQUENCY_ATTR_DFS_STATE', '#12')))

    def test_rules_and_dfs_region_stay_only_with_a_domain_the_recording_set(self):
        """REG_RULES and DFS_REGION describe the domain named by the same message's REG_ALPHA2: they stay only
        when that domain is one the recording set itself (the REG_ALPHA2 rule), wherever the country comes in the
        message; the box's own domain, or a message that names none, loses them."""
        rules = nla(34, nla(1, nla(2, u32(5170000)) + nla(6, u32(2000)), nested=True), nested=True)
        region = nla(146, b'\x02')
        self.assertEqual(parse(self.s.scrub(nla(33, b'DE\0') + rules + region)), [])
        self.s.alpha2 = frozenset((b'DE', b'00'))
        self.assertEqual(self.s.scrub(rules + region + nla(33, b'DE\0')), rules + region + nla(33, b'DE\0'))
        self.assertEqual(self.s.scrub(nla(33, b'FR\0') + rules + region), nla(33, b'ZZ\0'))
        self.assertEqual(self.s.scrub(rules + region), b'')
        self.assertEqual(self.s.dropped['nl80211_attrs.NL80211_ATTR_REG_RULES'], 3)
        self.assertEqual(self.s.dropped['nl80211_attrs.NL80211_ATTR_DFS_REGION'], 3)

    def test_untyped_and_unkept_binary_attributes_are_dropped_and_reported(self):
        data = nla(1, u32(0)) + nla(148, b'\xff' * 8) + nla(42, b'\xdd\x05abcde') + nla(217, b'\x01')
        out = self.s.scrub(data)
        self.assertEqual(names_of(out, self.s), ['NL80211_ATTR_WIPHY', 'NL80211_ATTR_EXT_FEATURES'])
        self.assertEqual(self.s.dropped, {'nl80211_attrs.NL80211_ATTR_HT_CAPABILITY_MASK': 1,
                                          'nl80211_attrs.NL80211_ATTR_IE': 1})

    def test_unknown_numbers_are_dropped(self):
        self.assertEqual(self.s.scrub(nla(999, b'x')), b'')
        self.assertEqual(self.s.dropped, {'nl80211_attrs.#999': 1})

    def test_nested_containers_are_rebuilt_with_their_children_scrubbed(self):
        freqs = nla(1, nla(1, u32(2412)) + nla(9, b'zz'), nested=True)
        bands = nla(0, nla(1, freqs, nested=True) + nla(3, b'\x00' * 16), nested=True)
        out = self.s.scrub(nla(22, bands, nested=True) + nla(32, nla(2) + nla(6), nested=True))
        want = nla(22, nla(0, nla(1, nla(1, nla(1, u32(2412)), nested=True), nested=True), nested=True), nested=True)
        want += nla(32, nla(2) + nla(6), nested=True)
        self.assertEqual(out, want)
        self.assertEqual(self.s.dropped, {'nl80211_band_attr.NL80211_BAND_ATTR_HT_MCS_SET': 1,
                                          'nl80211_frequency_attr.#9': 1})

    def test_untouched_stream_is_byte_identical(self):
        data = nla(1, u32(3)) + nla(3, u32(7)) + nla(32, nla(2), nested=True)
        self.assertEqual(self.s.scrub(data), data)

    def test_malformed_stream_raises(self):
        with self.assertRaises(ValueError):
            self.s.scrub(nla(1, u32(0))[:6])


class RealManifest(unittest.TestCase):
    def test_interface_combinations_survive_scrubbing(self):
        from rtl8814au.manifest import load
        m = load()
        num = dict((n, v) for e in m.enums.values() for n, v in e)
        limit = nla(1, nla(num['NL80211_IFACE_LIMIT_MAX'], u32(1))
                    + nla(num['NL80211_IFACE_LIMIT_TYPES'], nla(num['NL80211_IFTYPE_MONITOR']), nested=True),
                    nested=True)
        comb = nla(1, nla(num['NL80211_IFACE_COMB_LIMITS'], limit, nested=True)
                   + nla(num['NL80211_IFACE_COMB_MAXNUM'], u32(2)), nested=True)
        data = nla(num['NL80211_ATTR_WIPHY'], u32(0)) + nla(num['NL80211_ATTR_INTERFACE_COMBINATIONS'], comb,
                                                            nested=True)
        s = Scrubber(m.names, m.map)
        self.assertEqual(s.scrub(data), data)
        self.assertEqual(s.dropped, {})


if __name__ == '__main__':
    unittest.main()
