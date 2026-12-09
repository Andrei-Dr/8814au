# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""A fake transport: the op tests' kernel, answering nl80211 from recordings: recorded, never invented.

World: this driver's wiphy as recorded on a real adapter (phy0, wiphy 85) with its interface wlan0 (ifindex
152), optionally its monitor vif, and another driver's wiphy (phy1, wlan9). An nl80211 call a recording covers
answers with the recorded replies, decoded by the SDK's codec (tests/recorded.py): the split wiphy dump, the
interface dump while wlan0 is in its recorded state (a monitor on 2437 MHz), the protocol features. Whatever no
recording covers is modeled, and every modeled answer names its entry in tests/owed.json, which says what to
record; an answer that is neither recorded nor listed there fails the test. Writes change the world, so
idempotency and `previous` can be tested; every write is recorded in `sent`. The packet socket (monitor.sample)
is the real capture engine over the engine tests' kernel ring, on which nothing is heard (packet_ring).
"""
import copy
import errno
import json
import os
import sys
import tempfile

import recorded
from rtl8814au._capture import backend as _backend
from rtl8814au._capture import session as _session
from rtl8814au.manifest import load
from rtl8814au.transport import Transport, TransportError

# the kernel's half of a TPACKET_V3 ring, as the capture engine's own tests play it (tests/capture/fakekernel.py)
sys.path.append(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'capture'))
from fakekernel import FakeKernel  # noqa: E402

WIPHY, PHY, IFINDEX = 85, 'phy0', 152  # the recorded adapter
_M = load()
# nl80211's interface types by name, from the vendored uAPI names (no number typed by hand)
IFTYPE = dict((n[len('NL80211_IFTYPE_'):].lower(), v) for n, v in _M.enums['nl80211_iftype']
              if n.startswith('NL80211_IFTYPE_'))
REC = recorded.Recordings(_M)
ARPHRD_ETHER = 1  # include/uapi/linux/if_arp.h: the link type of a station's netdev
# the module's sysfs directory, under the name its build gives it (api/params.json module)
SYS_MODULE = '/sys/module/' + _M.params['module']['name']
with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'owed.json'), encoding='utf-8') as _f:
    OWED = frozenset(x['id'] for x in json.load(_f)['owed'])

SPLIT = ('NL80211_CMD_GET_WIPHY', {'NL80211_ATTR_SPLIT_WIPHY_DUMP': True}, True)
IFACE_DUMP = ('NL80211_CMD_GET_INTERFACE', {}, True)
# the channel attributes of an interface message (nl80211_send_chandef plus the frequency offset)
CHANNEL_ATTRS = ('NL80211_ATTR_WIPHY_FREQ', 'NL80211_ATTR_WIPHY_FREQ_OFFSET', 'NL80211_ATTR_WIPHY_CHANNEL_TYPE',
                 'NL80211_ATTR_CHANNEL_WIDTH', 'NL80211_ATTR_CENTER_FREQ1', 'NL80211_ATTR_CENTER_FREQ2')


def _recorded(call):
    return REC.replay(REC.find(*call))


def _recorded_iface():
    """The state of the recorded interface, in the world's terms."""
    a, = [m['attrs'] for m in _recorded(IFACE_DUMP)]
    return {'ifindex': a['NL80211_ATTR_IFINDEX'], 'wiphy': a['NL80211_ATTR_WIPHY'], 'iftype': a['NL80211_ATTR_IFTYPE'],
            'mac': a['NL80211_ATTR_MAC'], 'up': True, 'freq': a['NL80211_ATTR_WIPHY_FREQ'],
            'width': a['NL80211_ATTR_CHANNEL_WIDTH'], 'center_freq1': a['NL80211_ATTR_CENTER_FREQ1'],
            'fcsfail': False}


def world(rtw_api=_M.rtw_api, with_vif=False, caps=('CAP_NET_ADMIN', 'CAP_NET_RAW'), fcsfail_gauges=None,
          iftype='monitor'):
    """The recorded adapter; iftype='station' makes wlan0 a station (modeled: get_interface_station)."""
    w = {
        'caps': set(caps),
        'files': {
            SYS_MODULE + '/version': 'v5.8.5.1_35583.20191029\n',
            SYS_MODULE + '/srcversion': '0123456789ABCDEF0123456\n',
            '/proc/sys/kernel/osrelease': '6.1.21+\n',
            '/proc/sys/kernel/random/boot_id': '00000000-0000-4000-8000-000000000000\n',
            '/sys/class/ieee80211/phy0/device/driver/module': SYS_MODULE,
            '/sys/class/ieee80211/phy0/device/driver': '/sys/bus/usb/drivers/rtl8814au',
            '/sys/class/ieee80211/phy1/device/driver/module': '/sys/module/other',
            '/sys/class/ieee80211/phy1/device/driver': '/sys/bus/usb/drivers/other',
            '/sys/class/ieee80211/phy0/device/../idVendor': '0bda\n',
            '/sys/class/ieee80211/phy0/device/../idProduct': '8813\n',
            '/sys/class/ieee80211/phy0/device/../bcdDevice': '0000\n',
            '/sys/class/ieee80211/phy0/device/../speed': '5000\n',
            '/sys/class/ieee80211/phy0/device/../busnum': '2\n',
            '/sys/class/ieee80211/phy0/device/../devnum': '3\n',
            SYS_MODULE + '/parameters/rtw_inject_hold_us': '0\n',
            SYS_MODULE + '/parameters/rtw_led_ctrl': '1\n',
            SYS_MODULE + '/parameters/rtw_unknown_one': 'x\n',
        },
        # this driver's wiphy is the recording; `edits` (wiphy_variant) change what a test needs changed
        'wiphys': {
            WIPHY: {'name': PHY, 'recorded': True, 'edits': {}},
            1: {'name': 'phy1', 'iftypes': [2], 'software_iftypes': [], 'commands': [], 'ciphers': [], 'features': 0},
        },
        'ifaces': {
            'wlan0': _recorded_iface(),
            'wlan9': {'ifindex': 9, 'wiphy': 1, 'iftype': 2, 'mac': '02:00:00:00:00:09', 'up': True, 'freq': 2437,
                      'width': 0, 'center_freq1': 2437, 'fcsfail': False},
        },
        'ethtool': {'driver': 'rtl8814au', 'names': ['rx_drop_agg_chain', 'rx_skip_crc_err', 'tx_acked'],
                    'values': [1, 2, 3]},
    }
    w['ifaces']['wlan0']['iftype'] = IFTYPE[iftype]
    if rtw_api is not None:
        w['files'][SYS_MODULE + '/parameters/rtw_api'] = rtw_api + '\n'
    if with_vif:
        w['ifaces']['mon0'] = {'ifindex': IFINDEX + 1, 'wiphy': WIPHY, 'iftype': 6, 'mac': '02:00:00:00:00:01',
                               'up': False, 'freq': None, 'width': None, 'center_freq1': None, 'fcsfail': False,
                               'vif': True}
    if fcsfail_gauges is not None:
        w['ethtool']['names'] += ['mon_fcsfail_if', 'mon_fcsfail_vif']
        w['ethtool']['values'] += list(fcsfail_gauges)
    return w


def edit_wiphy(w, drop_commands=(), features=None, ciphers=None, bands=None):
    """A variant of the recorded wiphy (wiphy_variant): commands removed, features, ciphers or bands replaced
    ({band: [freq, or (freq, 'disabled')]})."""
    e = w['wiphys'][WIPHY]['edits']
    e['drop_commands'] = list(drop_commands)
    for k, v in (('features', features), ('ciphers', ciphers), ('bands', bands)):
        if v is not None:
            e[k] = v
    return w


class FakeTransport(Transport):
    def __init__(self, w=None):
        self.w = w if w is not None else world()
        self.sent = []
        self.calls = []  # (kind, detail) of every call, in the catalog's x-transport kinds
        self.modeled = set()
        self._recorded_wlan0 = _recorded_iface()

    def model(self, owed_id):
        """Note that the answer being built is modeled, which only an entry of tests/owed.json allows."""
        if owed_id not in OWED:
            raise AssertionError('fake: no recording covers this answer and tests/owed.json has no %r' % owed_id)
        self.modeled.add(owed_id)

    def _file(self, path):
        self.calls.append(('procfs' if path.startswith('/proc/') else 'sysfs', path))

    # sysfs and procfs
    def read(self, path):
        self._file(path)
        self.model('files')
        v = self.w['files'].get(path)
        return v if v is None or not v.startswith('/sys/') else None

    def realpath(self, path):
        self._file(path)
        self.model('files')
        v = self.w['files'].get(path)
        return v if v is not None and v.startswith('/sys/') else None

    def listdir(self, path):
        self._file(path)
        self.model('files')
        pre = path.rstrip('/') + '/'
        names = sorted(set(p[len(pre):].split('/')[0] for p in self.w['files'] if p.startswith(pre)))
        return names or None

    def caps(self):
        self.calls.append(('procfs', '/proc/self/status'))
        return set(self.w['caps'])

    def euid(self):
        self.calls.append(('procfs', '/proc/self/status'))
        self.model('files')
        return self.w.get('uid', 0)

    # nl80211: wiphys
    def _wiphy_msgs(self, idx, p):
        if p.get('recorded'):
            msgs = _recorded(SPLIT)
            e = p['edits']
            if any(e.values()):
                self.model('wiphy_variant')
                msgs = [self._edit(m, e) for m in msgs]
                if e.get('bands') is not None:
                    msgs.append({'cmd': 'NL80211_CMD_NEW_WIPHY', 'attrs': {
                        'NL80211_ATTR_WIPHY': idx, 'NL80211_ATTR_WIPHY_NAME': p['name'],
                        'NL80211_ATTR_WIPHY_BANDS': dict(
                            (band, {'NL80211_BAND_ATTR_FREQS': [
                                dict({'NL80211_FREQUENCY_ATTR_FREQ': f[0] if isinstance(f, tuple) else f},
                                     **({'NL80211_FREQUENCY_ATTR_DISABLED': True} if isinstance(f, tuple) else {}))
                                for f in freqs]})
                            for band, freqs in e['bands'].items())}})
            return msgs
        self.model('foreign_wiphy')
        return [{'cmd': 'NL80211_CMD_NEW_WIPHY', 'attrs': {
            'NL80211_ATTR_WIPHY': idx, 'NL80211_ATTR_WIPHY_NAME': p['name'],
            'NL80211_ATTR_SUPPORTED_IFTYPES': [_M.name('nl80211_iftype', t) for t in p['iftypes']],
            'NL80211_ATTR_SOFTWARE_IFTYPES': [_M.name('nl80211_iftype', t) for t in p['software_iftypes']],
            'NL80211_ATTR_SUPPORTED_COMMANDS': [_M.value('nl80211_commands', c) for c in p['commands']],
            'NL80211_ATTR_CIPHER_SUITES': list(p['ciphers']), 'NL80211_ATTR_FEATURE_FLAGS': p['features']}}]

    @staticmethod
    def _edit(msg, e):
        a = dict(msg['attrs'])
        drop = set(_M.value('nl80211_commands', c) for c in e.get('drop_commands', []))
        if 'NL80211_ATTR_SUPPORTED_COMMANDS' in a:
            a['NL80211_ATTR_SUPPORTED_COMMANDS'] = [c for c in a['NL80211_ATTR_SUPPORTED_COMMANDS'] if c not in drop]
        if 'features' in e and 'NL80211_ATTR_FEATURE_FLAGS' in a:
            a['NL80211_ATTR_FEATURE_FLAGS'] = e['features']
        if 'ciphers' in e and 'NL80211_ATTR_CIPHER_SUITES' in a:
            a['NL80211_ATTR_CIPHER_SUITES'] = list(e['ciphers'])
        if e.get('bands') is not None:
            a.pop('NL80211_ATTR_WIPHY_BANDS', None)  # replaced by one message of their own (_wiphy_msgs)
        return {'cmd': msg['cmd'], 'attrs': a}

    # nl80211: interfaces
    def _iface(self, ifindex):
        for n, i in self.w['ifaces'].items():
            if i['ifindex'] == ifindex:
                return n, i
        self.model('get_interface_enodev')
        REC.replay(REC.find('NL80211_CMD_GET_INTERFACE', {'NL80211_ATTR_IFINDEX': 0x7ffffff0}))

    def _iface_msg(self, n, i):
        rec, = _recorded(IFACE_DUMP)
        if n == 'wlan0' and all(i[k] == self._recorded_wlan0[k] for k in ('ifindex', 'wiphy', 'iftype', 'mac', 'freq',
                                                                         'width', 'center_freq1')):
            return rec
        a = dict(rec['attrs'])
        if self.w['wiphys'].get(i['wiphy'], {}).get('recorded') is None:
            self.model('foreign_wiphy')
        elif i.get('vif'):
            self.model('get_interface_vif')
        elif i['iftype'] != self._recorded_wlan0['iftype']:
            self.model('get_interface_station')
        a.update({'NL80211_ATTR_IFNAME': n, 'NL80211_ATTR_IFINDEX': i['ifindex'], 'NL80211_ATTR_WIPHY': i['wiphy'],
                  'NL80211_ATTR_IFTYPE': i['iftype'], 'NL80211_ATTR_MAC': i['mac'],
                  # cfg80211 numbers a wiphy's wdevs in registration order: the adapter's netdev is 1, the vif after
                  'NL80211_ATTR_WDEV': (i['wiphy'] << 32) | (2 if i.get('vif') else 1)})
        if not i.get('freq'):
            self.model('get_interface_no_channel')
            for k in CHANNEL_ATTRS:
                a.pop(k, None)
        elif (i['freq'], i['width'], i['center_freq1']) != (self._recorded_wlan0['freq'], self._recorded_wlan0['width'],
                                                             self._recorded_wlan0['center_freq1']):
            self.model('get_interface_channel')
            for k in CHANNEL_ATTRS:
                a.pop(k, None)
            a.update({'NL80211_ATTR_WIPHY_FREQ': i['freq'], 'NL80211_ATTR_WIPHY_FREQ_OFFSET': 0,
                      'NL80211_ATTR_CHANNEL_WIDTH': i['width'], 'NL80211_ATTR_CENTER_FREQ1': i['center_freq1']})
        return {'cmd': rec['cmd'], 'attrs': a}

    def nl80211(self, cmd, attrs=None, dump=False):
        attrs = attrs or {}
        self.calls.append(('nl80211', cmd))
        if cmd == 'NL80211_CMD_GET_WIPHY':
            if (attrs, dump) != (SPLIT[1], True):
                raise AssertionError('fake: no recording of GET_WIPHY %r dump=%s' % (attrs, dump))
            out = []
            for idx, p in sorted(self.w['wiphys'].items()):
                out.extend(self._wiphy_msgs(idx, p))
            return out
        if cmd == 'NL80211_CMD_GET_INTERFACE':
            if 'NL80211_ATTR_IFINDEX' in attrs:
                self.model('get_interface_by_ifindex')
                return [self._iface_msg(*self._iface(attrs['NL80211_ATTR_IFINDEX']))]
            return [self._iface_msg(n, i) for n, i in sorted(self.w['ifaces'].items(), key=lambda x: x[1]['ifindex'])]
        if cmd == 'NL80211_CMD_GET_PROTOCOL_FEATURES':
            return _recorded((cmd, attrs, dump))
        self.sent.append({'cmd': cmd, 'attrs': copy.deepcopy(attrs)})
        if 'CAP_NET_ADMIN' not in self.w['caps']:
            self.model('write_eperm')
            raise TransportError(errno.EPERM, 'Operation not permitted')
        if cmd == 'NL80211_CMD_SET_INTERFACE':
            n, i = self._iface(attrs['NL80211_ATTR_IFINDEX'])
            self.model('write_ack_set_interface')
            was = i['iftype']
            if 'NL80211_ATTR_MNTR_FLAGS' in attrs and attrs.get('NL80211_ATTR_IFTYPE', was) != 6:
                # nl80211_parse_mon_options answers EINVAL: the op's precondition keeps it from being sent
                raise AssertionError('fake: monitor flags on a non-monitor have no recorded kernel answer')
            i['iftype'] = attrs.get('NL80211_ATTR_IFTYPE', was)
            if 'NL80211_ATTR_MNTR_FLAGS' in attrs:
                i['fcsfail'] = 'NL80211_MNTR_FLAG_FCSFAIL' in attrs['NL80211_ATTR_MNTR_FLAGS']
            elif i['iftype'] != 6 or was != 6:
                i['fcsfail'] = False
            return []
        if cmd == 'NL80211_CMD_SET_CHANNEL':
            n, i = self._iface(attrs['NL80211_ATTR_IFINDEX'])
            if i['iftype'] != 6:
                # no recorded kernel answer for this case: the op's precondition must keep it from being sent
                raise AssertionError('fake: SET_CHANNEL on a non-monitor interface has no recorded kernel answer')
            up = [x for x in self.w['ifaces'].values() if x['wiphy'] == i['wiphy'] and x['up']]
            if not up or any(x['iftype'] != 6 for x in up):
                # cfg80211_has_monitors_only fails (EBUSY in the kernel): the op's precondition keeps it from being sent
                raise AssertionError('fake: SET_CHANNEL unless monitors only are up has no recorded kernel answer')
            self.model('write_ack_set_channel')
            i['freq'] = attrs['NL80211_ATTR_WIPHY_FREQ']
            i['width'] = attrs.get('NL80211_ATTR_CHANNEL_WIDTH')
            i['center_freq1'] = attrs.get('NL80211_ATTR_CENTER_FREQ1')
            return []
        if cmd == 'NL80211_CMD_NEW_INTERFACE':
            if any(i.get('vif') for i in self.w['ifaces'].values()):
                # rtw_cfg80211_add_monitor_if: -EBUSY while the adapter's vif exists, before anything is created
                self.model('new_interface_ebusy')
                raise TransportError(errno.EBUSY, 'Device or resource busy')
            self.model('write_ack_new_interface')
            name = attrs['NL80211_ATTR_IFNAME']
            self.w['ifaces'][name] = {'ifindex': IFINDEX + 1, 'wiphy': attrs['NL80211_ATTR_WIPHY'], 'iftype': 6,
                                      'mac': '02:00:00:00:00:01', 'up': False, 'freq': None, 'width': None,
                                      'center_freq1': None, 'vif': True,
                                      'fcsfail': 'NL80211_MNTR_FLAG_FCSFAIL' in attrs.get('NL80211_ATTR_MNTR_FLAGS', [])}
            return []
        if cmd == 'NL80211_CMD_DEL_INTERFACE':
            n, i = self._iface(attrs['NL80211_ATTR_IFINDEX'])
            if not i.get('vif'):
                # the driver refuses after nl80211 closed the netdev: the op refuses before sending
                raise AssertionError('fake: DEL_INTERFACE of the adapter\'s interface has no recorded kernel answer')
            self.model('write_ack_del_interface')
            del self.w['ifaces'][n]
            return []
        raise AssertionError('fake: no recording of %s and no model of it' % cmd)

    # rtnetlink
    def link(self, ifname):
        self.calls.append(('rtnetlink', 'RTM_GETLINK'))
        self.model('link_state')
        i = self.w['ifaces'].get(ifname)
        if i is None:
            return None
        return {'ifindex': i['ifindex'], 'up': i['up']}

    def set_link(self, ifindex, up):
        self.calls.append(('rtnetlink', 'RTM_NEWLINK'))
        self.sent.append({'rtnl': 'set_link', 'ifindex': ifindex, 'up': up})
        if 'CAP_NET_ADMIN' not in self.w['caps']:
            self.model('write_eperm')
            raise TransportError(errno.EPERM, 'Operation not permitted')
        self.model('link_state')
        self._iface(ifindex)[1]['up'] = up

    # ethtool
    def ethtool_drvinfo(self, ifname):
        self.calls.append(('ethtool', ifname))
        self.model('ethtool_values')
        if ifname not in self.w['ifaces']:
            raise TransportError(errno.ENODEV, 'No such device')
        if self.w['ifaces'][ifname].get('vif'):
            raise TransportError(errno.EOPNOTSUPP, 'Operation not supported')
        return {'driver': self.w['ethtool']['driver'], 'version': 'v5.8.5.1', 'bus_info': '2-1:1.0'}

    def ethtool_stats(self, ifname):
        self.ethtool_drvinfo(ifname)
        names, values = list(self.w['ethtool']['names']), list(self.w['ethtool']['values'])
        if self.w.get('live_gauges'):
            self.model('fcsfail_gauges')
            wiphy = self.w['ifaces'][ifname]['wiphy']
            on = [i for i in self.w['ifaces'].values() if i['wiphy'] == wiphy]
            names += ['mon_fcsfail_if', 'mon_fcsfail_vif']
            values += [int(any(i['fcsfail'] for i in on if not i.get('vif'))),
                       int(any(i['fcsfail'] for i in on if i.get('vif')))]
        return names, values

    # the packet socket: the real capture engine, over a kernel ring on which nothing is heard (packet_ring)
    def sample(self, ifname, max_frames, timeout_ms, payload=False):
        self.calls.append(('packet', ifname))
        self.model('packet_ring')
        _session._whole('max_frames', max_frames, 1)
        _session._whole('timeout_ms', timeout_ms, 1)
        self._engine_checks(ifname)
        fk = FakeKernel()
        return _session._sample(fk, max_frames, timeout_ms, bool(payload), fk.clock)

    def _engine_checks(self, ifname):
        """The engine's own interface check (PacketBackend._check_interface), run on the world's state written as
        the sysfs files it reads: type (the link type) and flags (IFF_UP)."""
        self.model('files')
        i = self.w['ifaces'].get(ifname)
        with tempfile.TemporaryDirectory() as d:
            if i is not None:
                os.mkdir(os.path.join(d, ifname))
                kind = _backend.ARPHRD_IEEE80211_RADIOTAP if i['iftype'] == IFTYPE['monitor'] else ARPHRD_ETHER
                for name, v in (('type', '%d' % kind), ('flags', '0x%x' % (_backend._IFF_UP if i['up'] else 0))):
                    with open(os.path.join(d, ifname, name), 'w') as f:
                        f.write(v + '\n')
            _backend.PacketBackend(ifname, sysfs=d)._check_interface()


def with_live_gauges(w):
    """W whose adapter interface reports mon_fcsfail_if / mon_fcsfail_vif from the interfaces' state (the
    planned driver gauges), so a write is read back."""
    w['live_gauges'] = True
    return w
