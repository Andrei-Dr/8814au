# SPDX-License-Identifier: GPL-2.0
"""leakscan.py (rule C7): fixtures and goldens are decoded, attribute by attribute, before anything is believed."""
import os
import struct
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'api-manifest'))
import leakscan  # noqa: E402

NAMES = {'enums': {
    'nl80211_attrs': [['NL80211_ATTR_UNSPEC', 0], ['NL80211_ATTR_WIPHY', 1], ['NL80211_ATTR_IFNAME', 4],
                      ['NL80211_ATTR_MAC', 6], ['NL80211_ATTR_SSID', 52], ['NL80211_ATTR_IE', 42],
                      ['NL80211_ATTR_EXT_FEATURES', 217], ['NL80211_ATTR_SUPPORTED_IFTYPES', 32],
                      ['NL80211_ATTR_WIPHY_BANDS', 22], ['NL80211_ATTR_CIPHER_SUITES', 57],
                      ['NL80211_ATTR_SUPPORTED_COMMANDS', 50], ['NL80211_ATTR_FEATURE_FLAGS', 143],
                      ['NL80211_ATTR_MAX_SCAN_IE_LEN', 56], ['NL80211_ATTR_ROAM_SUPPORT', 83],
                      ['NL80211_ATTR_WDEV', 153], ['NL80211_ATTR_HT_CAPABILITY_MASK', 148],
                      ['NL80211_ATTR_STA_INFO', 21], ['NL80211_ATTR_SCAN_SSIDS', 45]],
    'nl80211_sta_info': [['__NL80211_STA_INFO_INVALID', 0], ['NL80211_STA_INFO_CHAIN_SIGNAL', 25]],
    'nl80211_band_attr': [['__NL80211_BAND_ATTR_INVALID', 0], ['NL80211_BAND_ATTR_FREQS', 1],
                          ['NL80211_BAND_ATTR_HT_CAPA', 4]],
    'nl80211_frequency_attr': [['__NL80211_FREQUENCY_ATTR_INVALID', 0], ['NL80211_FREQUENCY_ATTR_FREQ', 1],
                               ['NL80211_FREQUENCY_ATTR_DISABLED', 2]],
    'nl80211_iftype': [['NL80211_IFTYPE_UNSPECIFIED', 0], ['NL80211_IFTYPE_STATION', 2],
                       ['NL80211_IFTYPE_MONITOR', 6]],
    'nl80211_feature_flags': [['NL80211_FEATURE_SK_TX_STATUS', 1]],
}}
MAP = {'sets': {
    'nl80211_attrs': {'NL80211_ATTR_WIPHY': 'u32', 'NL80211_ATTR_IFNAME': 'string', 'NL80211_ATTR_MAC': 'mac',
                      'NL80211_ATTR_SSID': 'binary', 'NL80211_ATTR_EXT_FEATURES': 'binary',
                      'NL80211_ATTR_SUPPORTED_IFTYPES': 'flags:nl80211_iftype',
                      'NL80211_ATTR_WIPHY_BANDS': 'indexed:nl80211_band_attr',
                      'NL80211_ATTR_CIPHER_SUITES': 'u32-list', 'NL80211_ATTR_SUPPORTED_COMMANDS': 'u32-items',
                      'NL80211_ATTR_FEATURE_FLAGS': 'bitmask:nl80211_feature_flags',
                      'NL80211_ATTR_MAX_SCAN_IE_LEN': 'u16', 'NL80211_ATTR_ROAM_SUPPORT': 'flag',
                      'NL80211_ATTR_WDEV': 'u64', 'NL80211_ATTR_STA_INFO': 'nested:nl80211_sta_info',
                      'NL80211_ATTR_SCAN_SSIDS': 'binary-items'},
    'nl80211_sta_info': {'NL80211_STA_INFO_CHAIN_SIGNAL': 's8-indexed'},
    'nl80211_band_attr': {'NL80211_BAND_ATTR_FREQS': 'list:nl80211_frequency_attr', 'NL80211_BAND_ATTR_HT_CAPA': 'u16'},
    'nl80211_frequency_attr': {'NL80211_FREQUENCY_ATTR_FREQ': 'u32', 'NL80211_FREQUENCY_ATTR_DISABLED': 'flag'},
}}
POLICY = {
    'scan': ['python/tests/fixtures', 'python/tests/golden'],
    'ssid_attrs': ['NL80211_ATTR_SSID', 'NL80211_ATTR_SCAN_SSIDS'],
    'ssids': ['rtl8814au-test'],
    'opaque': {'nl80211_attrs': {'NL80211_ATTR_EXT_FEATURES': 'a bitmap of capability bits'}},
    'never_opaque': '(_IE|_IES|FRAME|BEACON|PROBE_RESP|KEY|PMK|SAE)',
    'hex_keys': ['srcversion', 'rtw_api', 'module_sha'],
}


def nla(t, payload=b'', nested=False):
    n = 4 + len(payload)
    return struct.pack('=HH', n, t | (0x8000 if nested else 0)) + payload + b'\0' * (-n % 4)


def u32(v):
    return struct.pack('=I', v)


def msg(attrs):
    return {'cmd': 'NL80211_CMD_NEW_WIPHY', 'version': 1, 'attrs': attrs.hex()}


class Walk(unittest.TestCase):
    def setUp(self):
        self.s = leakscan.Scanner(NAMES, MAP, POLICY)

    def problems(self, obj):
        return self.s.scan_json(obj, 'f.json')

    def test_clean_message_with_every_container_kind(self):
        freqs = nla(1, nla(1, u32(2412)) + nla(2), nested=True)
        bands = nla(0, nla(1, freqs, nested=True) + nla(4, struct.pack('=H', 0x1ff)), nested=True)
        a = (nla(1, u32(0)) + nla(4, b'wlan0\0') + nla(6, bytes.fromhex('020000a1b2c3'))
             + nla(52, b'rtl8814au-test') + nla(217, b'\x01\x02') + nla(32, nla(2) + nla(6), nested=True)
             + nla(22, bands, nested=True) + nla(57, u32(0x000fac04) + u32(0x000fac02))
             + nla(50, nla(1, u32(5)) + nla(2, u32(6)), nested=True) + nla(143, u32(1))
             + nla(56, struct.pack('=H', 2048)) + nla(83) + nla(153, struct.pack('=Q', 1)))
        self.assertEqual(self.problems({'replies': [msg(a)]}), [])
        self.assertGreater(self.s.attrs, 15)

    def test_globally_administered_mac_fails(self):
        p = self.problems({'replies': [msg(nla(6, bytes.fromhex('001122334455')))]})
        self.assertEqual(len(p), 1)
        self.assertIn('NL80211_ATTR_MAC', p[0])
        self.assertIn('02:00:00', p[0])

    def test_mac_of_wrong_length_fails(self):
        self.assertTrue(self.problems({'replies': [msg(nla(6, b'\x02\x00\x00\x01'))]}))

    def test_ssid_off_the_allowlist_fails(self):
        p = self.problems({'replies': [msg(nla(52, b'HomeNet'))]})
        self.assertTrue(p and 'SSID' in p[0] and 'allowlist' in p[0], p)

    def test_unlisted_binary_attribute_fails(self):
        s = leakscan.Scanner(NAMES, MAP, dict(POLICY, opaque={}))
        p = s.scan_json({'replies': [msg(nla(217, b'\x01'))]}, 'f.json')
        self.assertTrue(p and 'NL80211_ATTR_EXT_FEATURES' in p[0] and 'opaque' in p[0], p)

    def test_untyped_attribute_fails_and_listed_one_passes(self):
        a = nla(148, b'\xff' * 8)
        self.assertTrue(self.problems({'replies': [msg(a)]}))
        pol = dict(POLICY, opaque={'nl80211_attrs': {'NL80211_ATTR_HT_CAPABILITY_MASK': 'mask bits'}})
        self.assertEqual(leakscan.Scanner(NAMES, MAP, pol).scan_json({'replies': [msg(a)]}, 'f.json'), [])

    def test_unknown_attribute_number_fails(self):
        self.assertTrue(self.problems({'replies': [msg(nla(999, b''))]}))

    def test_information_elements_may_never_be_opaque_listed(self):
        pol = dict(POLICY, opaque={'nl80211_attrs': {'NL80211_ATTR_IE': 'looks harmless'}})
        with self.assertRaises(leakscan.PolicyError):
            leakscan.Scanner(NAMES, MAP, pol)

    def test_opaque_entry_without_a_reason_is_a_policy_error(self):
        pol = dict(POLICY, opaque={'nl80211_attrs': {'NL80211_ATTR_HT_CAPABILITY_MASK': ''}})
        with self.assertRaises(leakscan.PolicyError):
            leakscan.Scanner(NAMES, MAP, pol)

    def test_truncated_tlv_fails(self):
        raw = nla(1, u32(0))[:6]
        self.assertTrue(self.problems({'replies': [{'cmd': 'NL80211_CMD_NEW_WIPHY', 'attrs': raw.hex()}]}))

    def test_wrong_scalar_size_and_flag_with_payload_fail(self):
        self.assertTrue(self.problems({'replies': [msg(nla(1, b'\x01\x02'))]}))
        self.assertTrue(self.problems({'replies': [msg(nla(83, b'\x01'))]}))

    def test_s8_indexed_items_are_one_byte_each_under_any_index(self):
        # CHAIN_SIGNAL: one s8 per chain in the mask, typed by the chain index (gaps allowed)
        chains = nla(0, b'\xd8') + nla(2, b'\xd3')
        self.assertEqual(self.problems({'replies': [msg(nla(21, nla(25, chains, nested=True), nested=True))]}), [])
        wide = nla(0, b'\xd8\xff')
        p = self.problems({'replies': [msg(nla(21, nla(25, wide, nested=True), nested=True))]})
        self.assertTrue(p and 's8 item of 2 bytes' in p[0], p)

    def test_u16_items_indexed_are_two_bytes_each_under_any_index(self):
        # TX_FRAME_TYPES: per interface type (the child's type), a run of u16 frame types, empty for a type that
        # sends none
        s = leakscan.Scanner(NAMES, {'sets': dict(MAP['sets'], nl80211_attrs=dict(
            MAP['sets']['nl80211_attrs'], NL80211_ATTR_TX_FRAME_TYPES='u16-items-indexed'))}, POLICY)
        s.enums['nl80211_attrs'][99] = 'NL80211_ATTR_TX_FRAME_TYPES'
        types = nla(0) + nla(2, nla(101, struct.pack('=H', 0xd0)) + nla(101, struct.pack('=H', 0x40)), nested=True)
        self.assertEqual(s.scan_json({'replies': [msg(nla(99, types, nested=True))]}, 'f.json'), [])
        wide = nla(2, nla(101, u32(0xd0)), nested=True)
        p = s.scan_json({'replies': [msg(nla(99, wide, nested=True))]}, 'f.json')
        self.assertTrue(p and 'u16 item of 4 bytes' in p[0], p)

    def test_binary_items_of_an_ssid_attribute_are_each_an_allowlisted_ssid(self):
        # SCAN_SSIDS: one SSID per child (an empty one is the wildcard of an active scan)
        ok = nla(1, b'') + nla(2, b'rtl8814au-test')
        self.assertEqual(self.problems({'replies': [msg(nla(45, ok, nested=True))]}), [])
        p = self.problems({'replies': [msg(nla(45, nla(1, b'HomeNet'), nested=True))]})
        self.assertTrue(p and 'NL80211_ATTR_SCAN_SSIDS' in p[0] and 'allowlist' in p[0], p)

    def test_flag_set_member_outside_its_enum_fails(self):
        self.assertTrue(self.problems({'replies': [msg(nla(32, nla(9), nested=True))]}))

    def test_string_attribute_goes_through_the_text_scan(self):
        p = self.problems({'replies': [msg(nla(4, b'wl' b'x001122334455\0'))]})
        self.assertTrue(p and 'IFNAME' in p[0], p)


RTAP = struct.pack('<BBHI', 0, 0, 12, 0x6) + b'\x10\x02\x00\x00'  # version 0, 12 bytes, flags + rate
BEACON = struct.pack('<H', 0x0080) + b'\0\0' + b'\xff' * 6 + bytes.fromhex('020000000001') * 2 + b'\x10\x00'


def frames(*data):
    return {'fixture': 'monitor_sample', 'linktype': 803,
            'frames': [{'data': d.hex(), 'wire': 99, 'sec': 0, 'nsec': i} for i, d in enumerate(data)]}


class Frames(unittest.TestCase):
    """A frames fixture: radiotap and the 802.11 MAC header only, every address a scrubber address."""

    def setUp(self):
        self.s = leakscan.Scanner(NAMES, MAP, POLICY)

    def problems(self, obj):
        return self.s.scan_json(obj, 'f.json')

    def test_header_only_frames_with_scrubber_addresses_pass(self):
        qos4 = struct.pack('<H', 0x0388) + b'\0\0' + bytes.fromhex('020000000001') + bytes.fromhex('030000000001') \
            + bytes.fromhex('020000000002') + b'\0\0' + bytes.fromhex('020000000003') + b'\0\0'
        ack = struct.pack('<H', 0x00d4) + b'\0\0' + bytes.fromhex('020000000002')
        self.assertEqual(self.problems(frames(RTAP + BEACON, RTAP + qos4, RTAP + ack)), [])
        self.assertEqual(self.s.frames, 3)

    def test_a_kept_body_or_fcs_fails(self):
        out = self.problems(frames(RTAP + BEACON + b'\x00\x07HomeNet'))
        self.assertTrue(out and 'a body or FCS was kept' in out[0], out)

    def test_a_real_address_fails(self):
        bad = BEACON[:10] + bytes.fromhex('001122334455') + BEACON[16:]
        out = self.problems(frames(RTAP + bad))
        self.assertTrue(out and 'not a scrubber address' in out[0], out)

    def test_vendor_namespace_extension_frames_and_odd_keys_fail(self):
        vendor = struct.pack('<BBHI', 0, 0, 8, 1 << 30)
        self.assertIn('vendor namespace', self.problems(frames(vendor + BEACON))[0])
        self.assertIn('no frame a fixture keeps', self.problems(frames(RTAP + struct.pack('<H', 0x000c) + b'\0' * 8))[0])
        odd = frames(RTAP + BEACON)
        odd['frames'][0]['extra'] = 1
        self.assertIn('a frame is {data, wire, sec, nsec}', self.problems(odd)[0])
        self.assertIn('not a hex string', self.problems({'frames': [{'data': 'zz', 'wire': 1, 'sec': 0, 'nsec': 0}]})[0])


def files(**over):
    fx = {'fixture': 'sysfs_files', 'source': 'recorded', 'kernel': '6.1',
          'module': {'name': '8814au', 'version': 'v5.8.5.1', 'srcversion': '0123456789ABCDEF01234567'},
          'parameters': {'rtw_country_code': 'ZZ', 'rtw_initmac': '02:00:00:00:00:01', 'rtw_led_ctrl': '1'},
          'usb': {'idVendor': '0bda', 'idProduct': '8813', 'bcdDevice': '0000', 'speed': '5000'},
          'osrelease': '6.1.21+'}
    for k, v in over.items():
        fx[k] = dict(fx[k], **v)
    return fx


class Files(unittest.TestCase):
    """A snapshot of the module's files: USB ids and speed only, no country, no address of the rig."""

    def setUp(self):
        self.s = leakscan.Scanner(NAMES, MAP, POLICY)

    def problems(self, obj):
        return self.s.scan_json(obj, 'f.json')

    def test_a_scrubbed_snapshot_passes(self):
        self.assertEqual(self.problems(files()), [])

    def test_a_country_code_fails(self):
        out = self.problems(files(parameters={'rtw_country_code': 'DE'}))
        self.assertTrue(out and 'a country code' in out[0], out)

    def test_a_usb_serial_or_bus_path_fails(self):
        for extra in ({'serial': 'X1'}, {'devpath': '1.2'}):
            out = self.problems(files(usb=extra))
            self.assertTrue(out and 'only bcdDevice, idProduct, idVendor, speed are kept' in out[0], out)

    def test_a_real_address_in_a_parameter_fails(self):
        out = self.problems(files(parameters={'rtw_initmac': ':'.join(['00', '11', '22', '33', '44', '55'])}))
        self.assertTrue(out and 'a MAC address' in out[0], out)


class RealManifest(unittest.TestCase):
    """Over the real names and map: enum aliases placed after their canonical name never win."""

    def test_interface_combinations_with_limit_types(self):
        root = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..')
        names = leakscan.load(os.path.join(root, 'api/vendor/nl80211.names.json'))
        nlmap = leakscan.load(os.path.join(root, 'api/nl80211.map.json'))
        num = dict((n, v) for e in names['enums'].values() for n, v in e)
        limit = nla(1, nla(num['NL80211_IFACE_LIMIT_MAX'], u32(1))
                    + nla(num['NL80211_IFACE_LIMIT_TYPES'], nla(num['NL80211_IFTYPE_MONITOR']), nested=True),
                    nested=True)
        comb = nla(1, nla(num['NL80211_IFACE_COMB_LIMITS'], limit, nested=True)
                   + nla(num['NL80211_IFACE_COMB_MAXNUM'], u32(2)), nested=True)
        a = nla(num['NL80211_ATTR_WIPHY'], u32(0)) + nla(num['NL80211_ATTR_INTERFACE_COMBINATIONS'], comb, nested=True)
        s = leakscan.Scanner(names, nlmap, leakscan.load(os.path.join(root, 'tools/api-manifest/leakscan.json')))
        self.assertEqual(s.scan_json({'replies': [msg(a)]}, 'f.json'), [])
        self.assertEqual(leakscan.by_value([['A', 1], ['MAX_A', 1], ['NUM_A', 2], ['__A', 0]]), {1: 'A'})


class ShippedPolicy(unittest.TestCase):
    def test_leakscan_json_is_a_valid_policy(self):
        p = leakscan.load(os.path.join(os.path.dirname(os.path.abspath(leakscan.__file__)), 'leakscan.json'))
        leakscan.Scanner(NAMES, MAP, p)
        self.assertEqual(p['scan'], ['python/tests/fixtures', 'python/tests/golden'])


class Text(unittest.TestCase):
    def setUp(self):
        self.s = leakscan.Scanner(NAMES, MAP, POLICY)

    def test_text_patterns(self):
        octets = ['00', '11', '22', '33', '44', '55']
        for bad in (':'.join(octets), '-'.join(octets).upper(), '.'.join(['192', '168', '1', '20']),
                    'wl' 'x001122334455', '/' 'home/someone/x', '/' 'Users/someone/x', '/' 'root/x.ko',
                    'host' '.local'):
            self.assertTrue(self.s.scan_json({'note': bad}, 'f.json'), bad)
        for good in ('02:00:00:00:00:01', 'ff:ff:ff:ff:ff:ff', '6.1', 'rx_drop_runt', 'v5.8.5.1_35583.20191029'):
            self.assertEqual(self.s.scan_json({'note': good}, 'f.json'), [], good)

    def test_bare_hex_outside_a_message_fails_except_under_hex_keys(self):
        self.assertTrue(self.s.scan_json({'blob': '001122334455'}, 'f.json'))
        self.assertTrue(self.s.scan_json({'blob': 'deadbeef' * 4}, 'f.json'))
        self.assertEqual(self.s.scan_json({'rtw_api': '1.0+0123456789ab',
                                           'srcversion': '0123456789ABCDEF01234567'}, 'f.json'), [])

    def test_message_attrs_that_are_not_hex_fail(self):
        self.assertTrue(self.s.scan_json({'replies': [{'cmd': 'NL80211_CMD_NEW_WIPHY', 'attrs': 'zz'}]}, 'f.json'))


class Docs(unittest.TestCase):
    """The hand-written docs (the trees and files named by "docs" in leakscan.json) get the text scan line by
    line: no address, host or home path from the machine a doc was written on. A doc quotes hashes and element
    hex on purpose, so the bare hex rule of the fixtures does not apply to them."""
    REPO = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..')

    def tree(self, files):
        import shutil
        import tempfile
        root = tempfile.mkdtemp(prefix='leakscan-docs-')
        self.addCleanup(shutil.rmtree, root)
        for rel in ('api/vendor/nl80211.names.json', 'api/nl80211.map.json'):
            os.makedirs(os.path.dirname(os.path.join(root, rel)), exist_ok=True)
            shutil.copy(os.path.join(self.REPO, rel), os.path.join(root, rel))
        for rel, text in files.items():
            os.makedirs(os.path.dirname(os.path.join(root, rel)) or root, exist_ok=True)
            with open(os.path.join(root, rel), 'w', encoding='utf-8') as f:
                f.write(text)
        return root

    def test_the_shipped_policy_names_the_doc_trees(self):
        p = leakscan.load(os.path.join(os.path.dirname(os.path.abspath(leakscan.__file__)), 'leakscan.json'))
        self.assertEqual(p['docs'], ['docs', 'skills', 'README.md', 'python/README.md'])

    def test_a_planted_address_in_a_doc_is_caught(self):
        octets = ['00', '11', '22', '33', '44', '55']
        root = self.tree({
            'docs/sdk/howto.md': 'join the AP at %s\n' % ':'.join(octets),
            'docs/examples/kismet/source.py': 'HOST = "%s"\n' % '.'.join(['192', '168', '1', '20']),
            'skills/rtl8814au/SKILL.md': 'copy it from /' 'home/someone/x\n',
            'README.md': 'ssh into the box' '.local\n'})
        out, _ = leakscan.scan_tree(root)
        for where in ('docs/sdk/howto.md:1: a MAC address', 'docs/examples/kismet/source.py:1: an IPv4 address',
                      'skills/rtl8814au/SKILL.md:1: a home or root path', 'README.md:1: a .local host name'):
            self.assertTrue(any(o.startswith(where) for o in out), (where, out))

    def test_hashes_and_element_hex_in_a_doc_pass_and_absent_trees_are_skipped(self):
        # the IPv4 blocks RFC 5737 reserves for documentation are no machine's address
        root = self.tree({'docs/API.md': 'rtw_api 1.3+fad1a26c800b, ies 000e72746c383831346175, ip_address '
                                         '192.0.2.10 198.51.100.7 203.0.113.255\n'})
        out, summary = leakscan.scan_tree(root)
        self.assertEqual(out, [])
        self.assertIn('1 doc file', summary)

    def test_a_binary_file_in_a_doc_tree_is_named(self):
        root = self.tree({})
        os.makedirs(os.path.join(root, 'docs'))
        with open(os.path.join(root, 'docs', 'shot.png'), 'wb') as f:
            f.write(b'\x89PNG\r\n\x1a\n\xff\xfe')
        out, _ = leakscan.scan_tree(root)
        self.assertTrue(any(o.startswith('docs/shot.png: a binary file') for o in out), out)

    def test_loopback_passes_and_python_bytecode_is_not_a_doc(self):
        # an example talks to a local service at the loopback address; running it leaves __pycache__ behind
        root = self.tree({'docs/examples/kismet/rest.py': 'URL = "http://127.0.0.1:2501"\n'})
        os.makedirs(os.path.join(root, 'docs/examples/kismet/__pycache__'))
        with open(os.path.join(root, 'docs/examples/kismet/__pycache__/rest.cpython-312.pyc'), 'wb') as f:
            f.write(b'\xcb\r\r\n\xff\xfe')
        out, summary = leakscan.scan_tree(root)
        self.assertEqual(out, [])
        self.assertIn('1 doc file', summary)


if __name__ == '__main__':
    unittest.main()
