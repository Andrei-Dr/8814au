# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Record the netlink fixtures and the default-build golden from a real adapter, scrubbed at capture.

    python -m rtl8814au.conformance.record --out DIR [--golden FILE] [--ifname IF]
    python -m rtl8814au.conformance.record --out DIR --snapshot NAME --ifname IF
    python -m rtl8814au.conformance.record --out DIR --refusals station|monitor|vif|unprivileged --ifname IF

The first form sends only reads: GET_WIPHY as a split and as a plain dump,
GET_INTERFACE as a dump and for the adapter's interface, GET_PROTOCOL_FEATURES,
and two requests the kernel must refuse with ENODEV (an interface index and a
wiphy index nobody has). The second records the GET_INTERFACE answers as they
are now (the lab puts the interface in a state first). Replies about
wiphys of other drivers are dropped before anything else. Every attribute
stream, request and reply, goes through the scrubber (scrub.py) before it is
written; what the scrubber dropped is printed and kept in the golden.

The golden adds what the module shows outside netlink: the names of its
ethtool statistics and of its parameters (names only, never values), and,
for the record, the srcversion and rtw_api it was taken from. Nothing else
is read: no USB serial, no address, no host name.

The third form records what the kernel answers to write requests it must
refuse (Recorder.refusals): the errors the SDK's fake transport answers with.
It changes no type, channel or interface; it proves that by reading them
before and after, and exits non-zero with nothing written on a difference or
on a request that was not refused.
"""
import argparse
import errno as _errno
import json
import os
import re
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


SECOND_VIF = 'rtwconf1'


def _u32(r, name, v):
    return r._attr(name, struct.pack('=I', v))


def _ix(r, ifindex, wiphy):
    return _u32(r, 'NL80211_ATTR_IFINDEX', ifindex)


def _flags(r):
    return r._attr('NL80211_ATTR_MNTR_FLAGS', nla(r.mntr_fcsfail, b''))


# kind -> [(fixture, command, attributes(recorder, ifindex, wiphy))]
REFUSALS = {
    'station': [
        ('refuse_set_channel_station', 'NL80211_CMD_SET_CHANNEL',
         lambda r, i, w: _ix(r, i, w) + _u32(r, 'NL80211_ATTR_WIPHY_FREQ', 2437)),
        ('refuse_set_interface_flags_station', 'NL80211_CMD_SET_INTERFACE', lambda r, i, w: _ix(r, i, w) + _flags(r)),
    ],
    'monitor': [
        ('refuse_set_channel_no_channel', 'NL80211_CMD_SET_CHANNEL',
         lambda r, i, w: _ix(r, i, w) + _u32(r, 'NL80211_ATTR_WIPHY_FREQ', 2300)),
    ],
    'vif': [
        ('refuse_new_interface_second_vif', 'NL80211_CMD_NEW_INTERFACE',
         lambda r, i, w: _u32(r, 'NL80211_ATTR_WIPHY', w) + r._attr('NL80211_ATTR_IFNAME', SECOND_VIF.encode() + b'\0')
         + _u32(r, 'NL80211_ATTR_IFTYPE', r.iftype['monitor'])),
    ],
    'unprivileged': [
        ('refuse_set_channel_unprivileged', 'NL80211_CMD_SET_CHANNEL',
         lambda r, i, w: _ix(r, i, w) + _u32(r, 'NL80211_ATTR_WIPHY_FREQ', 2437)),
        ('refuse_set_interface_unprivileged', 'NL80211_CMD_SET_INTERFACE', lambda r, i, w: _ix(r, i, w) + _flags(r)),
    ],
}


class Recorder(object):
    def __init__(self, genl, fs, manifest=None, ethtool=None, euid=None):
        m = manifest or load()
        self.euid = os.geteuid() if euid is None else euid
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

    def _ours(self):
        ours = set(i for i in bound_phys(self.ctx).values() if i is not None)
        if not ours:
            raise SystemExit('no wiphy bound to module 8814au')
        return ours

    def _ifindex(self, ifname):
        ifindex = self.ctx.read('sys/class/net/%s/ifindex' % ifname)
        if ifindex is None:
            raise SystemExit('no interface %s' % ifname)
        return int(ifindex)

    def snapshot(self, name, ifname):
        """The GET_INTERFACE dump (this driver's interfaces) and IFNAME's own GET_INTERFACE, in their state now,
        named get_interface_NAME and get_interface_ifindex_NAME. Reads only."""
        if not re.match(r'^[a-z0-9_]{1,32}$', name):
            raise SystemExit('a snapshot name is [a-z0-9_]: %r' % name)
        fixtures = [self.fixture('get_interface_' + name, 'NL80211_CMD_GET_INTERFACE', dump=True, ours=self._ours()),
                    self.fixture('get_interface_ifindex_' + name, 'NL80211_CMD_GET_INTERFACE',
                                 _u32(self, 'NL80211_ATTR_IFINDEX', self._ifindex(ifname)))]
        for fx in fixtures:
            if fx['error'] is not None or not fx['replies']:
                raise SystemExit('%s: no replies (%s)' % (fx['fixture'], fx['error']))
        return fixtures

    def record(self, ifname=None):
        ours = self._ours()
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
        if ifname:
            fx = self.fixture('get_interface_ifindex', 'NL80211_CMD_GET_INTERFACE',
                              _u32(self, 'NL80211_ATTR_IFINDEX', self._ifindex(ifname)))
            if fx['error'] is not None or len(fx['replies']) != 1:
                raise SystemExit('get_interface_ifindex: %s' % (fx['error'] or '%d replies' % len(fx['replies'])))
            fixtures.append(fx)
        return fixtures

    def _names(self, ours):
        """The names of this driver's interfaces now (kept in memory, never written)."""
        replies, error = self.genl.request(self.cmd_num['NL80211_CMD_GET_INTERFACE'], b'', True)
        if error is not None:
            raise SystemExit('GET_INTERFACE dump: %s' % error)
        want = self.attr_num['NL80211_ATTR_IFNAME']
        return sorted(v.rstrip(b'\0').decode('ascii', 'replace') for _, _, a in replies
                      if self._wiphy_of(a) in ours for t, v in attrs_of(a) if t == want)

    def _state(self, ifindex):
        """The watched attributes of one interface, from GET_INTERFACE (kept in memory, never written)."""
        replies, error = self.genl.request(self.cmd_num['NL80211_CMD_GET_INTERFACE'],
                                           self._attr('NL80211_ATTR_IFINDEX', struct.pack('=I', ifindex)))
        if error is not None or len(replies) != 1:
            raise SystemExit('GET_INTERFACE of ifindex %d: %s' % (ifindex, error or '%d replies' % len(replies)))
        want = dict((self.attr_num[n], n) for n in WATCHED)
        return dict((want[t], v) for t, v in attrs_of(replies[0][2]) if t in want)

    def refusals(self, kind, ifname):
        """Requests the kernel must refuse, recorded with its errno and extack. Each is chosen so that it is
        refused before anything is touched (v6.1 net/wireless/nl80211.c, this driver's ioctl_cfg80211.c):
          station       SET_CHANNEL fails nl80211_can_set_dev_channel (EOPNOTSUPP); monitor flags without a
                        type fail nl80211_parse_mon_options (EINVAL)
          monitor       a frequency with no channel fails nl80211_parse_chandef (EINVAL)
          vif           with this driver's monitor vif present, a second NEW_INTERFACE monitor is refused by the
                        driver (one vif per adapter: EBUSY)
          unprivileged  SET_CHANNEL and SET_INTERFACE from a user without CAP_NET_ADMIN (genl's admin check)
        IFNAME's type, channel and address and the names of this driver's interfaces are read before and
        after; any difference, or a request that was not refused, ends the run with nothing written (and a
        second vif that was created anyway is deleted)."""
        ours = self._ours()
        ifindex = self._ifindex(ifname)
        before = self._state(ifindex), self._names(ours)
        have = struct.unpack('=I', before[0].get('NL80211_ATTR_IFTYPE', b'\0\0\0\0'))[0]
        wiphy = struct.unpack('=I', before[0].get('NL80211_ATTR_WIPHY', b'\0\0\0\0'))[0]
        if kind in self.iftype and have != self.iftype[kind]:
            raise SystemExit('%s is not a %s (iftype %d); nothing sent' % (ifname, kind, have))
        if kind == 'vif' and len(before[1]) < 2:
            raise SystemExit('no monitor vif beside %s (interfaces %s); nothing sent' % (ifname, before[1]))
        if kind == 'unprivileged' and self.euid == 0:
            raise SystemExit('the unprivileged refusals run as a user other than root; nothing sent')
        fixtures = [self.fixture(name, cmd, extra(self, ifindex, wiphy)) for name, cmd, extra in REFUSALS[kind]]
        after = self._state(ifindex), self._names(ours)
        problems = ['the kernel did not refuse %s' % fx['fixture'] for fx in fixtures if fx['error'] is None]
        changed = sorted(k for k in set(before[0]) | set(after[0]) if before[0].get(k) != after[0].get(k))
        if changed:
            problems.append('%s CHANGED: %s (put it back by hand)' % (ifname, ', '.join(changed)))
        if after[1] != before[1]:
            problems.append('interfaces CHANGED: %s -> %s' % (before[1], after[1]))
            if kind == 'vif' and SECOND_VIF in after[1] and SECOND_VIF not in before[1]:
                ix2 = self._ifindex(SECOND_VIF)
                _, err = self.genl.request(self.cmd_num['NL80211_CMD_DEL_INTERFACE'],
                                           _u32(self, 'NL80211_ATTR_IFINDEX', ix2))
                problems.append('deleted %s again: %s' % (SECOND_VIF, 'ok' if err is None else err))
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


def main(argv=None, genl=None, fs=None, ethtool=None, stdout=None, euid=None):
    ap = argparse.ArgumentParser(prog='python -m rtl8814au.conformance.record', description=__doc__.split('\n')[0])
    ap.add_argument('--out', required=True, help='directory for the fixtures (created)')
    ap.add_argument('--golden', help='file for the golden (e.g. default-armhf-6.1.json)')
    ap.add_argument('--ifname', help="the adapter's interface for the ethtool names (default: found in sysfs)")
    mode = ap.add_mutually_exclusive_group()
    mode.add_argument('--refusals', choices=sorted(REFUSALS),
                      help='instead of the reads: record the requests the kernel must refuse around IFNAME (station '
                           'and monitor: IFNAME already of that type; vif: its monitor vif present; unprivileged: '
                           'run as a user); changes nothing, or exits non-zero')
    mode.add_argument('--snapshot', metavar='NAME',
                      help='instead of the reads: record the GET_INTERFACE dump and IFNAME\'s own GET_INTERFACE as '
                           'they are now, as get_interface_NAME and get_interface_ifindex_NAME')
    a = ap.parse_args(argv)
    if (a.refusals or a.snapshot) and (not a.ifname or a.golden):
        ap.error('--refusals and --snapshot need --ifname and take no --golden')
    out = stdout or sys.stdout
    if genl is None:
        from .linux import Genl
        genl = Genl()
    if ethtool is None and a.golden:
        from .linux import ethtool_stats as ethtool
    r = Recorder(genl, fs or RealFS('/'), ethtool=ethtool, euid=euid)
    if a.refusals:
        fixtures = r.refusals(a.refusals, a.ifname)
    elif a.snapshot:
        fixtures = r.snapshot(a.snapshot, a.ifname)
    else:
        fixtures = r.record(a.ifname or adapter_ifname(r.ctx))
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
