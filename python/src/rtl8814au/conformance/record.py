# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Record the netlink fixtures and the default-build golden from a real adapter, scrubbed at capture.

    python -m rtl8814au.conformance.record --out DIR [--golden FILE] [--ifname IF]

Sends only reads: GET_WIPHY as a split and as a plain dump, GET_INTERFACE as
a dump, GET_PROTOCOL_FEATURES, and two requests the kernel must refuse with
ENODEV (an interface index and a wiphy index nobody has). Replies about
wiphys of other drivers are dropped before anything else. Every attribute
stream, request and reply, goes through the scrubber (scrub.py) before it is
written; what the scrubber dropped is printed and kept in the golden.

The golden adds what the module shows outside netlink: the names of its
ethtool statistics and of its parameters (names only, never values), and,
for the record, the srcversion and rtw_api it was taken from. Nothing else
is read: no USB serial, no address, no host name.
"""
import argparse
import errno as _errno
import json
import os
import struct
import sys

from ..manifest import load
from .check import Ctx, RealFS
from .kernel import adapter_ifname, bound_phys
from .scrub import Scrubber

NOBODY = 0x7ffffff0


class Recorder(object):
    def __init__(self, genl, fs, manifest=None, ethtool=None):
        m = manifest or load()
        self.genl = genl
        self.ctx = Ctx(None, fs, argparse.Namespace(ifname=None))
        self.names = m.names
        self.cmd_num = dict((n, v) for n, v in m.enums['nl80211_commands'])
        self.cmd_name = dict((v, m.name('nl80211_commands', v)) for _, v in m.enums['nl80211_commands'])
        self.attr_num = dict((n, v) for n, v in m.enums['nl80211_attrs'])
        self.scrubber = Scrubber(m.names, m.map)
        self.ethtool = ethtool
        self.kernel = '.'.join((self.ctx.read('proc/sys/kernel/osrelease') or '').split('.')[:2]) or None

    def _attr(self, name, payload):
        n = 4 + len(payload)
        return struct.pack('=HH', n, self.attr_num[name]) + payload + b'\0' * (-n % 4)

    def _wiphy_of(self, attrs):
        off, want = 0, self.attr_num['NL80211_ATTR_WIPHY']
        while off + 4 <= len(attrs):
            n, t = struct.unpack_from('=HH', attrs, off)
            if (t & 0x3fff) == want and n == 8:
                return struct.unpack_from('=I', attrs, off + 4)[0]
            off += (max(n, 4) + 3) & ~3
        return None

    def fixture(self, name, cmd, attrs=b'', dump=False, ours=None):
        replies, error = self.genl.request(self.cmd_num[cmd], attrs, dump)
        if ours is not None:
            replies = [r for r in replies if self._wiphy_of(r[2]) in ours]
        fx = {
            'fixture': name, 'source': 'recorded', 'kernel': self.kernel,
            'request': {'cmd': cmd, 'dump': dump, 'attrs': self.scrubber.scrub(attrs).hex()},
            'replies': [{'cmd': self.cmd_name.get(c, '#%d' % c), 'version': v, 'attrs': self.scrubber.scrub(a).hex()}
                        for c, v, a in replies],
            'error': None if error is None else {
                'errno': error.errno, 'errno_name': _errno.errorcode.get(error.errno),
                'extack': {'msg': error.extack_msg, 'offset': error.extack_offset}},
        }
        return fx

    def record(self):
        ours = set(i for i in bound_phys(self.ctx).values() if i is not None)
        if not ours:
            raise SystemExit('no wiphy bound to module 8814au')
        split = self._attr('NL80211_ATTR_SPLIT_WIPHY_DUMP', b'')
        fixtures = [
            self.fixture('get_wiphy_split', 'NL80211_CMD_GET_WIPHY', split, dump=True, ours=ours),
            self.fixture('get_wiphy', 'NL80211_CMD_GET_WIPHY', dump=True, ours=ours),
            self.fixture('get_interface', 'NL80211_CMD_GET_INTERFACE', dump=True, ours=ours),
            self.fixture('get_protocol_features', 'NL80211_CMD_GET_PROTOCOL_FEATURES'),
            self.fixture('error_get_interface_enodev', 'NL80211_CMD_GET_INTERFACE',
                         self._attr('NL80211_ATTR_IFINDEX', struct.pack('=I', NOBODY))),
            self.fixture('error_get_wiphy_enodev', 'NL80211_CMD_GET_WIPHY',
                         self._attr('NL80211_ATTR_WIPHY', struct.pack('=I', NOBODY))),
        ]
        for fx in fixtures[:4]:
            if fx['error'] is not None or not fx['replies']:
                raise SystemExit('%s: no replies (%s)' % (fx['fixture'], fx['error']))
        for fx in fixtures[4:]:
            if fx['error'] is None:
                raise SystemExit('%s: the kernel did not refuse the request' % fx['fixture'])
        return fixtures

    def golden(self, fixtures, ifname):
        by = dict((fx['fixture'], fx) for fx in fixtures)
        params = self.ctx.listdir('sys/module/8814au/parameters')
        names, _ = self.ethtool(ifname)
        return {
            'golden': 'default build surface', 'source': 'recorded', 'kernel': self.kernel,
            'recorded_from': {'srcversion': self.ctx.read('sys/module/8814au/srcversion'),
                              'rtw_api': self.ctx.read('sys/module/8814au/parameters/rtw_api')},
            'nl80211': {'get_wiphy_split': by['get_wiphy_split']['replies'],
                        'get_protocol_features': by['get_protocol_features']['replies']},
            'ethtool_stats': names,
            'params': params,
            'dropped': dict(sorted(self.scrubber.dropped.items())),
        }


def write_json(path, obj):
    tmp = path + '.tmp'
    with open(tmp, 'w', encoding='utf-8') as f:
        f.write(json.dumps(obj, indent=1, sort_keys=True) + '\n')
    os.replace(tmp, path)


def main(argv=None, genl=None, fs=None, ethtool=None, stdout=None):
    ap = argparse.ArgumentParser(prog='python -m rtl8814au.conformance.record', description=__doc__.split('\n')[0])
    ap.add_argument('--out', required=True, help='directory for the fixtures (created)')
    ap.add_argument('--golden', help='file for the golden (e.g. default-armhf-6.1.json)')
    ap.add_argument('--ifname', help="the adapter's interface for the ethtool names (default: found in sysfs)")
    a = ap.parse_args(argv)
    out = stdout or sys.stdout
    if genl is None:
        from .linux import Genl
        genl = Genl()
    if ethtool is None:
        from .linux import ethtool_stats as ethtool
    r = Recorder(genl, fs or RealFS('/'), ethtool=ethtool)
    fixtures = r.record()
    os.makedirs(a.out, exist_ok=True)
    for fx in fixtures:
        write_json(os.path.join(a.out, fx['fixture'] + '.json'), fx)
    if a.golden:
        ifname = a.ifname or adapter_ifname(r.ctx)
        if not ifname:
            raise SystemExit('no interface of an 8814au adapter for the ethtool names (--ifname)')
        write_json(a.golden, r.golden(fixtures, ifname))
    out.write('recorded %d fixtures%s; dropped at capture: %s\n' % (
        len(fixtures), ' and the golden' if a.golden else '',
        ', '.join('%s x%d' % kv for kv in sorted(r.scrubber.dropped.items())) or 'nothing'))
    return 0


if __name__ == '__main__':
    sys.exit(main())
