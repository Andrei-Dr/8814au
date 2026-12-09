# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Record the netlink fixtures and the default-build golden from a real adapter, scrubbed at capture.

    python -m rtl8814au.conformance.record --out DIR [--golden FILE] [--ifname IF]
    python -m rtl8814au.conformance.record --out DIR --refusals station|monitor --ifname IF

The first form sends only reads: GET_WIPHY as a split and as a plain dump, GET_INTERFACE as
a dump, GET_PROTOCOL_FEATURES, and two requests the kernel must refuse with
ENODEV (an interface index and a wiphy index nobody has). Replies about
wiphys of other drivers are dropped before anything else. Every attribute
stream, request and reply, goes through the scrubber (scrub.py) before it is
written; what the scrubber dropped is printed and kept in the golden.

The golden adds what the module shows outside netlink: the names of its
ethtool statistics and of its parameters (names only, never values), and,
for the record, the srcversion and rtw_api it was taken from. Nothing else
is read: no USB serial, no address, no host name.

The second form records what the kernel answers to write requests it must
refuse on an interface already of that type (Recorder.refusals): the errors
the SDK's fake transport answers with. It changes no type and no channel; it
proves that by reading the interface before and after, and exits non-zero
with nothing written on a difference or on a request that was not refused.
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
from .linux import attrs_of, nla
from .scrub import Scrubber

NOBODY = 0x7ffffff0
# what must read the same before and after the refusal recordings
WATCHED = ('NL80211_ATTR_IFTYPE', 'NL80211_ATTR_IFNAME', 'NL80211_ATTR_MAC', 'NL80211_ATTR_WIPHY',
           'NL80211_ATTR_WIPHY_FREQ', 'NL80211_ATTR_CHANNEL_WIDTH', 'NL80211_ATTR_CENTER_FREQ1',
           'NL80211_ATTR_CENTER_FREQ2', 'NL80211_ATTR_4ADDR')


def _u32(r, name, v):
    return r._attr(name, struct.pack('=I', v))


# kind -> [(fixture, command, the attributes after IFINDEX)]
REFUSALS = {
    'station': [
        ('refuse_set_channel_station', 'NL80211_CMD_SET_CHANNEL', lambda r: _u32(r, 'NL80211_ATTR_WIPHY_FREQ', 2437)),
        ('refuse_set_interface_flags_station', 'NL80211_CMD_SET_INTERFACE',
         lambda r: r._attr('NL80211_ATTR_MNTR_FLAGS', nla(r.mntr_fcsfail, b''))),
    ],
    'monitor': [
        ('refuse_set_channel_no_channel', 'NL80211_CMD_SET_CHANNEL', lambda r: _u32(r, 'NL80211_ATTR_WIPHY_FREQ', 2300)),
    ],
}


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
        self.iftype = {'station': m.value('nl80211_iftype', 'NL80211_IFTYPE_STATION'),
                       'monitor': m.value('nl80211_iftype', 'NL80211_IFTYPE_MONITOR')}
        self.mntr_fcsfail = m.value('nl80211_mntr_flags', 'NL80211_MNTR_FLAG_FCSFAIL')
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

    def _state(self, ifindex):
        """The watched attributes of one interface, from GET_INTERFACE (kept in memory, never written)."""
        replies, error = self.genl.request(self.cmd_num['NL80211_CMD_GET_INTERFACE'],
                                           self._attr('NL80211_ATTR_IFINDEX', struct.pack('=I', ifindex)))
        if error is not None or len(replies) != 1:
            raise SystemExit('GET_INTERFACE of ifindex %d: %s' % (ifindex, error or '%d replies' % len(replies)))
        want = dict((self.attr_num[n], n) for n in WATCHED)
        return dict((want[t], v) for t, v in attrs_of(replies[0][2]) if t in want)

    def refusals(self, kind, ifname):
        """Requests the kernel must refuse on an interface of type KIND, recorded with its errno and extack. Each
        is chosen so that the kernel refuses it before it touches anything (v6.1 net/wireless/nl80211.c):
        SET_CHANNEL on a station fails nl80211_can_set_dev_channel (EOPNOTSUPP); monitor flags without a type
        on a station fail nl80211_parse_mon_options (EINVAL); a frequency with no channel fails
        nl80211_parse_chandef (EINVAL). The interface's state is read before and after; any difference, or a
        request that was not refused, ends the run with nothing written."""
        ifindex = self.ctx.read('sys/class/net/%s/ifindex' % ifname)
        if ifindex is None:
            raise SystemExit('no interface %s' % ifname)
        ifindex = int(ifindex)
        before = self._state(ifindex)
        have = struct.unpack('=I', before.get('NL80211_ATTR_IFTYPE', b'\0\0\0\0'))[0]
        if have != self.iftype[kind]:
            raise SystemExit('%s is not a %s (iftype %d); nothing sent' % (ifname, kind, have))
        ix = self._attr('NL80211_ATTR_IFINDEX', struct.pack('=I', ifindex))
        fixtures = [self.fixture(name, cmd, ix + extra(self)) for name, cmd, extra in REFUSALS[kind]]
        after = self._state(ifindex)
        changed = sorted(k for k in set(before) | set(after) if before.get(k) != after.get(k))
        problems = ['the kernel did not refuse %s' % fx['fixture'] for fx in fixtures if fx['error'] is None]
        if changed:
            problems.append('%s CHANGED: %s (put it back by hand)' % (ifname, ', '.join(changed)))
        if problems:
            raise SystemExit('; '.join(problems))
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
    ap.add_argument('--refusals', choices=sorted(REFUSALS),
                    help='instead of the reads: record the requests the kernel must refuse on IFNAME, which must '
                         'already be of this type (needs --ifname and root; changes nothing, or exits non-zero)')
    a = ap.parse_args(argv)
    if a.refusals and (not a.ifname or a.golden):
        ap.error('--refusals needs --ifname and takes no --golden')
    out = stdout or sys.stdout
    if genl is None:
        from .linux import Genl
        genl = Genl()
    if ethtool is None and not a.refusals:
        from .linux import ethtool_stats as ethtool
    r = Recorder(genl, fs or RealFS('/'), ethtool=ethtool)
    fixtures = r.refusals(a.refusals, a.ifname) if a.refusals else r.record()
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
