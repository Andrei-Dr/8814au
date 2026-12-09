# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""A fake transport: a small in-memory kernel for the op tests (no netlink, no sysfs).

World: one wiphy of this driver (phy0, interfaces wlan0 and, optionally, a
monitor vif), one wiphy of another driver (phy1, wlan9). Writes change the
world, so idempotency and `previous` can be tested; every write is recorded.
"""
import copy
import errno

from rtl8814au.manifest import load
from rtl8814au.transport import Transport, TransportError

SET_CMDS = ['NL80211_CMD_GET_WIPHY', 'NL80211_CMD_SET_INTERFACE', 'NL80211_CMD_NEW_INTERFACE',
            'NL80211_CMD_SET_CHANNEL', 'NL80211_CMD_TRIGGER_SCAN', 'NL80211_CMD_CONNECT']
IFTYPE = {'station': 2, 'ap': 3, 'monitor': 6, 'adhoc': 1}
IFTYPE_NAME = dict((v, k) for k, v in IFTYPE.items())
_M = load()


def world(rtw_api='1.0+6145f1643d3b', with_vif=False, caps=('CAP_NET_ADMIN', 'CAP_NET_RAW'), fcsfail_gauges=None):
    w = {
        'caps': set(caps),
        'files': {
            '/sys/module/8814au/version': 'v5.8.5.1_35583.20191029\n',
            '/sys/module/8814au/srcversion': '0123456789ABCDEF0123456\n',
            '/proc/sys/kernel/osrelease': '6.1.21+\n',
            '/proc/sys/kernel/random/boot_id': '00000000-0000-4000-8000-000000000000\n',
            '/sys/class/ieee80211/phy0/device/driver/module': '/sys/module/8814au',
            '/sys/class/ieee80211/phy0/device/driver': '/sys/bus/usb/drivers/rtl8814au',
            '/sys/class/ieee80211/phy1/device/driver/module': '/sys/module/other',
            '/sys/class/ieee80211/phy1/device/driver': '/sys/bus/usb/drivers/other',
            '/sys/class/ieee80211/phy0/device/../idVendor': '0bda\n',
            '/sys/class/ieee80211/phy0/device/../idProduct': '8813\n',
            '/sys/class/ieee80211/phy0/device/../bcdDevice': '0000\n',
            '/sys/class/ieee80211/phy0/device/../speed': '5000\n',
            '/sys/class/ieee80211/phy0/device/../busnum': '2\n',
            '/sys/class/ieee80211/phy0/device/../devnum': '3\n',
            '/sys/module/8814au/parameters/rtw_inject_hold_us': '0\n',
            '/sys/module/8814au/parameters/rtw_led_ctrl': '1\n',
            '/sys/module/8814au/parameters/rtw_unknown_one': 'x\n',
        },
        'wiphys': {
            0: {'name': 'phy0', 'driver': 'rtl8814au', 'iftypes': [2, 1, 3, 6], 'software_iftypes': [6],
                'commands': list(SET_CMDS), 'ciphers': [0x000fac04], 'features': 0},
            1: {'name': 'phy1', 'driver': 'other', 'iftypes': [2], 'software_iftypes': [], 'commands': list(SET_CMDS),
                'ciphers': [], 'features': 0},
        },
        'ifaces': {
            'wlan0': {'ifindex': 5, 'wiphy': 0, 'iftype': 2, 'mac': '02:00:00:00:00:01', 'up': True, 'freq': 2412,
                      'width': 1, 'center_freq1': 2412, 'fcsfail': False},
            'wlan9': {'ifindex': 9, 'wiphy': 1, 'iftype': 2, 'mac': '02:00:00:00:00:09', 'up': True, 'freq': 2437,
                      'width': 1, 'center_freq1': 2437, 'fcsfail': False},
        },
        'ethtool': {'driver': 'rtl8814au', 'names': ['rx_drop_agg_chain', 'rx_skip_crc_err', 'tx_acked'],
                    'values': [1, 2, 3]},
    }
    if rtw_api is not None:
        w['files']['/sys/module/8814au/parameters/rtw_api'] = rtw_api + '\n'
    if with_vif:
        w['ifaces']['mon0'] = {'ifindex': 6, 'wiphy': 0, 'iftype': 6, 'mac': '02:00:00:00:00:01', 'up': False,
                               'freq': None, 'width': None, 'center_freq1': None, 'fcsfail': False, 'vif': True}
    if fcsfail_gauges is not None:
        w['ethtool']['names'] += ['mon_fcsfail_if', 'mon_fcsfail_vif']
        w['ethtool']['values'] += list(fcsfail_gauges)
    return w


class FakeTransport(Transport):
    def __init__(self, w=None):
        self.w = w if w is not None else world()
        self.sent = []

    # sysfs and procfs
    def read(self, path):
        v = self.w['files'].get(path)
        return v if v is None or not v.startswith('/sys/') else None

    def realpath(self, path):
        v = self.w['files'].get(path)
        return v if v is not None and v.startswith('/sys/') else None

    def listdir(self, path):
        pre = path.rstrip('/') + '/'
        names = sorted(set(p[len(pre):].split('/')[0] for p in self.w['files'] if p.startswith(pre)))
        return names or None

    def caps(self):
        return set(self.w['caps'])

    # nl80211
    def _iface(self, ifindex):
        for n, i in self.w['ifaces'].items():
            if i['ifindex'] == ifindex:
                return n, i
        raise TransportError(errno.ENODEV, 'No such device')

    def _iface_msg(self, n, i):
        a = {'NL80211_ATTR_IFNAME': n, 'NL80211_ATTR_IFINDEX': i['ifindex'], 'NL80211_ATTR_WIPHY': i['wiphy'],
             'NL80211_ATTR_IFTYPE': i['iftype'], 'NL80211_ATTR_MAC': i['mac']}
        if i.get('freq'):
            a['NL80211_ATTR_WIPHY_FREQ'] = i['freq']
            a['NL80211_ATTR_CHANNEL_WIDTH'] = i['width']
            a['NL80211_ATTR_CENTER_FREQ1'] = i['center_freq1']
        return {'cmd': 'NL80211_CMD_NEW_INTERFACE', 'attrs': a}

    def nl80211(self, cmd, attrs=None, dump=False):
        attrs = attrs or {}
        if cmd == 'NL80211_CMD_GET_WIPHY':
            out = []
            for idx, p in sorted(self.w['wiphys'].items()):
                if 'NL80211_ATTR_WIPHY' in attrs and attrs['NL80211_ATTR_WIPHY'] != idx:
                    continue
                out.append({'cmd': 'NL80211_CMD_NEW_WIPHY', 'attrs': {
                    'NL80211_ATTR_WIPHY': idx, 'NL80211_ATTR_WIPHY_NAME': p['name'],
                    'NL80211_ATTR_SUPPORTED_IFTYPES': [_M.name('nl80211_iftype', t) for t in p['iftypes']]}})
                out.append({'cmd': 'NL80211_CMD_NEW_WIPHY', 'attrs': {
                    'NL80211_ATTR_WIPHY': idx,
                    'NL80211_ATTR_SOFTWARE_IFTYPES': [_M.name('nl80211_iftype', t) for t in p['software_iftypes']],
                    'NL80211_ATTR_SUPPORTED_COMMANDS': [_M.value('nl80211_commands', c) for c in p['commands']],
                    'NL80211_ATTR_CIPHER_SUITES': list(p['ciphers']), 'NL80211_ATTR_FEATURE_FLAGS': p['features']}})
                if p.get('bands'):
                    out.append({'cmd': 'NL80211_CMD_NEW_WIPHY', 'attrs': {
                        'NL80211_ATTR_WIPHY': idx, 'NL80211_ATTR_WIPHY_BANDS': dict(
                            (band, {'NL80211_BAND_ATTR_FREQS': [
                                dict({'NL80211_FREQUENCY_ATTR_FREQ': f[0] if isinstance(f, tuple) else f},
                                     **({'NL80211_FREQUENCY_ATTR_DISABLED': True} if isinstance(f, tuple) else {}))
                                for f in freqs]})
                            for band, freqs in p['bands'].items())}})
            return out
        if cmd == 'NL80211_CMD_GET_INTERFACE':
            if 'NL80211_ATTR_IFINDEX' in attrs:
                return [self._iface_msg(*self._iface(attrs['NL80211_ATTR_IFINDEX']))]
            return [self._iface_msg(n, i) for n, i in sorted(self.w['ifaces'].items(), key=lambda x: x[1]['ifindex'])]
        if cmd == 'NL80211_CMD_GET_PROTOCOL_FEATURES':
            return [{'cmd': cmd, 'attrs': {'NL80211_ATTR_PROTOCOL_FEATURES': 1}}]
        self.sent.append({'cmd': cmd, 'attrs': copy.deepcopy(attrs)})
        if 'CAP_NET_ADMIN' not in self.w['caps']:
            raise TransportError(errno.EPERM, 'Operation not permitted')
        if cmd == 'NL80211_CMD_SET_INTERFACE':
            n, i = self._iface(attrs['NL80211_ATTR_IFINDEX'])
            was = i['iftype']
            i['iftype'] = attrs['NL80211_ATTR_IFTYPE']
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
            i['freq'] = attrs['NL80211_ATTR_WIPHY_FREQ']
            i['width'] = attrs.get('NL80211_ATTR_CHANNEL_WIDTH')
            i['center_freq1'] = attrs.get('NL80211_ATTR_CENTER_FREQ1')
            return []
        if cmd == 'NL80211_CMD_NEW_INTERFACE':
            if any(i.get('vif') for i in self.w['ifaces'].values()):
                raise TransportError(errno.EBUSY, 'Device or resource busy')
            name = attrs['NL80211_ATTR_IFNAME']
            self.w['ifaces'][name] = {'ifindex': 6, 'wiphy': attrs['NL80211_ATTR_WIPHY'], 'iftype': 6,
                                      'mac': '02:00:00:00:00:01', 'up': False, 'freq': None, 'width': None,
                                      'center_freq1': None, 'vif': True,
                                      'fcsfail': 'NL80211_MNTR_FLAG_FCSFAIL' in attrs.get('NL80211_ATTR_MNTR_FLAGS', [])}
            return []
        if cmd == 'NL80211_CMD_DEL_INTERFACE':
            n, i = self._iface(attrs['NL80211_ATTR_IFINDEX'])
            if not i.get('vif'):
                raise TransportError(errno.EOPNOTSUPP, 'Operation not supported')
            del self.w['ifaces'][n]
            return []
        raise TransportError(errno.EOPNOTSUPP, 'fake: %s' % cmd)

    # rtnetlink
    def link(self, ifname):
        i = self.w['ifaces'].get(ifname)
        if i is None:
            return None
        return {'ifindex': i['ifindex'], 'up': i['up']}

    def set_link(self, ifindex, up):
        self.sent.append({'rtnl': 'set_link', 'ifindex': ifindex, 'up': up})
        if 'CAP_NET_ADMIN' not in self.w['caps']:
            raise TransportError(errno.EPERM, 'Operation not permitted')
        self._iface(ifindex)[1]['up'] = up

    # ethtool
    def ethtool_drvinfo(self, ifname):
        if ifname not in self.w['ifaces']:
            raise TransportError(errno.ENODEV, 'No such device')
        if self.w['ifaces'][ifname].get('vif'):
            raise TransportError(errno.EOPNOTSUPP, 'Operation not supported')
        return {'driver': self.w['ethtool']['driver'], 'version': 'v5.8.5.1', 'bus_info': '2-1:1.0'}

    def ethtool_stats(self, ifname):
        self.ethtool_drvinfo(ifname)
        names, values = list(self.w['ethtool']['names']), list(self.w['ethtool']['values'])
        if self.w.get('live_gauges'):
            wiphy = self.w['ifaces'][ifname]['wiphy']
            on = [i for i in self.w['ifaces'].values() if i['wiphy'] == wiphy]
            names += ['mon_fcsfail_if', 'mon_fcsfail_vif']
            values += [int(any(i['fcsfail'] for i in on if not i.get('vif'))),
                       int(any(i['fcsfail'] for i in on if i.get('vif')))]
        return names, values


def with_live_gauges(w):
    """W whose adapter interface reports mon_fcsfail_if / mon_fcsfail_vif from the interfaces' state (the
    planned driver gauges), so a write is read back."""
    w['live_gauges'] = True
    return w
