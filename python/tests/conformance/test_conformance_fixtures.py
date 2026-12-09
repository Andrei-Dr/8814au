# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Every netlink fixture is already in scrubbed form, and a synthetic one says exactly what it was built from."""
import glob
import json
import os
import struct
import unittest

from rtl8814au.conformance.frames import FrameScrubber
from rtl8814au.conformance.scrub import Scrubber, build
from rtl8814au.manifest import load

HERE = os.path.dirname(os.path.abspath(__file__))
# recursive: per world-state recordings live in fixtures/nl80211/<state>/
FIXTURES = sorted(glob.glob(os.path.join(HERE, '..', 'fixtures', 'nl80211', '**', '*.json'), recursive=True))
RTNL = sorted(glob.glob(os.path.join(HERE, '..', 'fixtures', 'rtnetlink', '**', '*.json'), recursive=True))
FRAMES = sorted(glob.glob(os.path.join(HERE, '..', 'fixtures', 'frames', '**', '*.json'), recursive=True))
FILES = sorted(glob.glob(os.path.join(HERE, '..', 'fixtures', 'files', '**', '*.json'), recursive=True))
ETHTOOL = sorted(glob.glob(os.path.join(HERE, '..', 'fixtures', 'ethtool', '**', '*.json'), recursive=True))
FMT = {'u8': '=B', 'u16': '=H', 'u32': '=I', 'u64': '=Q', 's32': '=i'}
# interface labels a session's fixtures may use: the adapter, its vif, a name refused as a second vif, one spare
SEEDED = 4


def messages(fx):
    yield fx['request']
    for r in fx['replies']:
        yield r


class Fixtures(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        m = load()
        cls.names = {'enums': m.names['enums']}
        cls.map = m.map
        cls.num = dict((n, v) for n, v in cls.names['enums']['nl80211_attrs'])
        cls.typ = cls.map['sets']['nl80211_attrs']

    def test_there_are_fixtures(self):
        self.assertTrue(FIXTURES)

    def test_shape(self):
        for p in FIXTURES:
            with open(p) as f:
                fx = json.load(f)
            self.assertEqual(fx['fixture'], os.path.basename(p)[:-len('.json')], p)
            self.assertIn(fx['source'], ('recorded', 'synthetic'), p)
            self.assertEqual(sorted(fx['request']), ['attrs', 'cmd', 'dump'], p)
            for r in fx['replies']:
                self.assertEqual(sorted(r), ['attrs', 'cmd', 'version'], p)
            self.assertTrue(fx['error'] is None or sorted(fx['error']) == ['errno', 'errno_name', 'extack'], p)

    def test_rtnetlink_shape(self):
        """An rtnetlink fixture (fixtures/rtnetlink/) is one request of an ifinfomsg and no attributes, as the
        recorder writes it: what it carries is the request's own numbers, nothing of the machine."""
        for p in RTNL:
            with open(p) as f:
                fx = json.load(f)
            self.assertEqual(fx['fixture'], os.path.basename(p)[:-len('.json')], p)
            self.assertEqual(sorted(fx), ['error', 'fixture', 'kernel', 'replies', 'request', 'source'], p)
            self.assertEqual(sorted(fx['request']), ['attrs', 'flags', 'ifinfomsg', 'type'], p)
            self.assertEqual(sorted(fx['request']['ifinfomsg']), ['change', 'family', 'flags', 'index', 'type'], p)
            self.assertEqual((fx['request']['attrs'], fx['replies']), ('', []), p)
            self.assertTrue(fx['error'] is None or sorted(fx['error']) == ['errno', 'errno_name', 'extack'], p)

    def test_frames_shape_and_scrubbed_form(self):
        """A frames fixture (fixtures/frames/) is what fakekernel.deliver() takes, one frame per entry, and every
        frame is a fixed point of the frame scrubber: cut to its headers, its addresses already pseudonyms."""
        self.assertTrue(FRAMES)
        for p in FRAMES:
            with open(p) as f:
                fx = json.load(f)
            self.assertEqual(fx['fixture'], os.path.basename(p)[:-len('.json')], p)
            self.assertEqual(sorted(fx), ['fixture', 'frames', 'kernel', 'linktype', 'source'], p)
            self.assertIn(fx['source'], ('recorded', 'synthetic'), p)
            s = FrameScrubber()
            for fr in fx['frames']:
                self.assertEqual(sorted(fr), ['data', 'nsec', 'sec', 'wire'], p)
                data = bytes.fromhex(fr['data'])
                self.assertEqual(s.scrub(data), data, p)
                self.assertGreaterEqual(fr['wire'], len(data), p)
            self.assertEqual(s.dropped, {}, p)

    def test_files_and_ethtool_shapes(self):
        """A module snapshot (fixtures/files/) has the keys the recorder writes and USB ids only; an ethtool
        fixture (fixtures/ethtool/) pairs each name with its value."""
        self.assertTrue(FILES)
        for p in FILES:
            with open(p) as f:
                fx = json.load(f)
            self.assertEqual(fx['fixture'], os.path.basename(p)[:-len('.json')], p)
            self.assertEqual(sorted(fx), ['fixture', 'kernel', 'module', 'osrelease', 'parameters', 'source', 'usb'],
                             p)
            self.assertEqual(sorted(fx['module']), ['name', 'srcversion', 'version'], p)
            self.assertEqual(sorted(fx['usb']), ['bcdDevice', 'idProduct', 'idVendor', 'speed'], p)
        for p in ETHTOOL:
            with open(p) as f:
                fx = json.load(f)
            self.assertEqual(sorted(fx), ['fixture', 'kernel', 'names', 'source', 'values'], p)
            self.assertEqual(len(fx['names']), len(fx['values']), p)
            self.assertTrue(all(isinstance(v, int) for v in fx['values']), p)

    def test_every_fixture_is_a_fixed_point_of_the_scrubber(self):
        """The recorder seeds its scrubber with a session's interfaces by ifindex (Scrubber.seed), so a fixture may
        name wlan1 before wlan0 (a dump that lists the vif first); a scrubber seeded with the labels themselves, in
        order, must leave it unchanged. A name or address that was never scrubbed gets a new label and fails."""
        for p in FIXTURES:
            with open(p) as f:
                fx = json.load(f)
            s = Scrubber(self.names, self.map)
            s.seed([(k, b'wlan%d\0' % k, bytes.fromhex('0200000000%02x' % (k + 1))) for k in range(SEEDED)])
            for msg in messages(fx):
                raw = bytes.fromhex(msg['attrs'])
                self.assertEqual(s.scrub(raw).hex(), msg['attrs'], '%s %s' % (p, msg['cmd']))
            self.assertEqual(s.dropped, {}, p)

    def test_synthetic_fixtures_encode_their_values(self):
        for p in FIXTURES:
            with open(p) as f:
                fx = json.load(f)
            if fx['source'] != 'synthetic':
                self.assertNotIn('values', fx, p)
                continue
            want = [fx['values']['request']] + fx['values']['replies']
            for msg, values in zip(messages(fx), want):
                self.assertEqual(self.encode(values).hex(), msg['attrs'], '%s %s' % (p, msg['cmd']))

    def encode(self, values):
        out = b''
        for name, v in values:
            t = self.typ[name]
            if t in FMT:
                payload = struct.pack(FMT[t], v)
            elif t == 'string':
                payload = v.encode() + b'\0'
            elif t == 'mac':
                payload = bytes(int(x, 16) for x in v.split(':'))
            else:
                self.fail('no encoder for %s in a synthetic fixture' % t)
            out += build(self.num[name], payload)
        return out


if __name__ == '__main__':
    unittest.main()
