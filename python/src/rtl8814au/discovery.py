# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""L, the live module: what the loaded build reports about itself, read once per call.

Identity from /sys/module/8814au, wiphys from a split GET_WIPHY dump merged
per wiphy, interfaces from GET_INTERFACE, the driver of each wiphy from
sysfs. evaluate() decides an op's x-requires against L and the manifest: the
answer is (True, None) or (False, the reason), before anything is sent.
"""
import os
import re

from .errors import Rtl8814auError

MODULE = '8814au'
SYS_MODULE = '/sys/module/' + MODULE


def merge(a, b):
    """Merge two chunks of a split dump: dicts key by key, lists concatenated, scalars from the newer."""
    if isinstance(a, dict) and isinstance(b, dict):
        out = dict(a)
        for k, v in b.items():
            out[k] = merge(a[k], v) if k in a else v
        return out
    if isinstance(a, list) and isinstance(b, list):
        return a + b
    return b


def _strip(s):
    return s.strip() if s is not None else None


class Live(object):
    def __init__(self, transport, manifest):
        self.t = transport
        self.m = manifest
        self._module = None
        self._wiphys = None
        self._ifaces = None

    # identity
    def module(self):
        if self._module is None:
            version = _strip(self.t.read(SYS_MODULE + '/version'))
            src = _strip(self.t.read(SYS_MODULE + '/srcversion'))
            api = _strip(self.t.read(SYS_MODULE + '/parameters/rtw_api'))
            self._module = {'loaded': version is not None or src is not None, 'version': version,
                            'srcversion': src, 'rtw_api': api}
        return self._module

    def match(self):
        mod = self.module()
        if not mod['loaded']:
            return 'not_loaded'
        api = mod['rtw_api']
        if not api:
            return 'absent'
        if api == self.m.rtw_api:
            return 'exact'
        mm = re.match(r'(\d+)\.(\d+)', api)
        if mm and int(mm.group(1)) == self.m.ident['major']:
            return 'same_major'
        return 'other_major'

    def module_minor(self):
        mm = re.match(r'(\d+)\.(\d+)', self.module()['rtw_api'] or '')
        return (int(mm.group(1)), int(mm.group(2))) if mm else None

    # wiphys and interfaces
    def wiphys(self):
        if self._wiphys is None:
            out = {}
            for msg in self.t.nl80211('NL80211_CMD_GET_WIPHY', {'NL80211_ATTR_SPLIT_WIPHY_DUMP': True}, dump=True):
                a = msg['attrs']
                idx = a.get('NL80211_ATTR_WIPHY')
                if idx is None:
                    continue
                out[idx] = merge(out.get(idx, {}), a)
            self._wiphys = out
        return self._wiphys

    def phy_module(self, phy):
        p = self.t.realpath('/sys/class/ieee80211/%s/device/driver/module' % phy)
        return os.path.basename(p) if p else None

    def ours(self, wiphy):
        w = self.wiphys().get(wiphy)
        return bool(w) and self.phy_module(w.get('NL80211_ATTR_WIPHY_NAME')) == MODULE

    def ifaces(self):
        if self._ifaces is None:
            out = {}
            for msg in self.t.nl80211('NL80211_CMD_GET_INTERFACE', {}, dump=True):
                a = msg['attrs']
                if 'NL80211_ATTR_IFNAME' not in a:
                    continue
                out[a['NL80211_ATTR_IFNAME']] = self._iface_view(a)
            self._ifaces = out
        return self._ifaces

    def _iface_view(self, a):
        t = self.m.name('nl80211_iftype', a.get('NL80211_ATTR_IFTYPE'))
        return {'ifname': a.get('NL80211_ATTR_IFNAME'), 'ifindex': a.get('NL80211_ATTR_IFINDEX'),
                'wiphy': a.get('NL80211_ATTR_WIPHY'),
                'iftype': t[len('NL80211_IFTYPE_'):].lower() if t else None,
                'mac': a.get('NL80211_ATTR_MAC'), 'attrs': a}

    def iface(self, ifname):
        """IFNAME's view; not_found, or not_our_driver when its wiphy is another driver's."""
        i = self.ifaces().get(ifname)
        if i is None:
            raise Rtl8814auError('not_found', 'no interface %s' % ifname,
                                 hint='iface.list shows the interfaces of this driver')
        if not self.ours(i['wiphy']):
            raise Rtl8814auError('not_our_driver', '%s is not an interface of module %s' % (ifname, MODULE))
        return i

    def role(self, ifname):
        """'adapter' for the adapter's own interface, 'vif' for its monitor vif. Each adapter of this driver owns
        its wiphy, whose first registered wdev is the adapter's netdev; cfg80211 numbers wdevs in registration
        order (the low 32 bits of NL80211_ATTR_WDEV), so any later one on the wiphy is the vif."""
        i = self.iface(ifname)
        ids = [x['attrs'].get('NL80211_ATTR_WDEV') for x in self.ifaces().values() if x['wiphy'] == i['wiphy']]
        if None in ids:
            raise Rtl8814auError('kernel', 'GET_INTERFACE gave no NL80211_ATTR_WDEV for an interface of %s\'s adapter'
                                 % ifname)
        mine = i['attrs']['NL80211_ATTR_WDEV'] & 0xffffffff
        return 'adapter' if mine == min(x & 0xffffffff for x in ids) else 'vif'

    def refresh_iface(self, ifname):
        """IFNAME as the kernel has it now (one GET_INTERFACE), or None."""
        i = self.ifaces().get(ifname)
        if i is None:
            return None
        msgs = self.t.nl80211('NL80211_CMD_GET_INTERFACE', {'NL80211_ATTR_IFINDEX': i['ifindex']})
        return self._iface_view(msgs[0]['attrs']) if msgs else None

    def adapter(self, ref):
        """The wiphy index of a phy name or of an interface on it; not_found / not_our_driver."""
        for idx, w in self.wiphys().items():
            if w.get('NL80211_ATTR_WIPHY_NAME') == ref:
                if not self.ours(idx):
                    raise Rtl8814auError('not_our_driver', '%s is not an adapter of module %s' % (ref, MODULE))
                return idx
        return self.iface(ref)['wiphy']

    def commands(self, wiphy):
        w = self.wiphys().get(wiphy, {})
        return set(self.m.name('nl80211_commands', c) for c in w.get('NL80211_ATTR_SUPPORTED_COMMANDS', []))

    def iftypes(self, wiphy):
        w = self.wiphys().get(wiphy, {})
        names = w.get('NL80211_ATTR_SUPPORTED_IFTYPES', []) + w.get('NL80211_ATTR_SOFTWARE_IFTYPES', [])
        return set(n[len('NL80211_IFTYPE_'):].lower() for n in names if n)

    def stat_names(self, ifname):
        return set(self.t.ethtool_stats(ifname)[0])

    def param_names(self):
        return set(self.t.listdir(SYS_MODULE + '/parameters') or [])

    # x-requires
    def evaluate(self, method, args, wiphy, ifname=None):
        for r in method.get('x-requires', []):
            w = r.get('when')
            if w and 'iface_role' in w:
                if ifname is None or self.role(ifname) != w['iface_role']:
                    continue
            elif w and w.get('contains') not in (args.get(w['param']) or []):
                continue
            ok, why = self._holds(r, method, args, wiphy, ifname)
            if not ok:
                return False, why
        return True, None

    def _holds(self, r, method, args, wiphy, ifname):
        if 'cmd' in r:
            ok = r['cmd'] in self.commands(wiphy)
            return ok, None if ok else 'the module does not offer %s on this adapter' % r['cmd']
        if 'iftype' in r:
            want = r['iftype']
            if want.startswith('$param:'):
                want = args.get(want[len('$param:'):])
            ok = want in self.iftypes(wiphy)
            return ok, None if ok else 'interface type %s is not among this adapter\'s types' % want
        if 'monitor_flag' in r:
            return self._monitor_flag(r['monitor_flag'], method)
        if 'counter' in r:
            ok = ifname is not None and r['counter'] in self.stat_names(ifname)
            return ok, None if ok else 'the module has no counter %s' % r['counter']
        if 'param' in r:
            ok = r['param'] in self.param_names()
            return ok, None if ok else 'the module has no parameter %s' % r['param']
        if 'api' in r:
            have = self.module_minor()
            need = tuple(int(x) for x in r['api'][2:].split('.'))
            ok = have is not None and have >= need
            return ok, None if ok else 'needs a module with API %s' % r['api']
        return False, 'unknown requirement %r' % (r,)

    def _monitor_flag(self, flag, method):
        """nl80211 never reports monitor flags back, so only the manifest the module was built from can say
        whether the driver reads one; a module that names no manifest (no rtw_api) is refused."""
        match = self.match()
        if match in ('absent', 'not_loaded'):
            return False, ('the module reports no rtw_api, so whether it reads the %s monitor flag cannot be '
                           'known; a request would be accepted and possibly ignored' % flag)
        if match == 'other_major':
            return False, 'the module was built from API %s, another MAJOR than this SDK\'s %s' % (
                self.module()['rtw_api'], self.m.rtw_api)
        if flag not in self.m.nl80211.get('monitor_flags_read', []):
            return False, ('this driver build does not read the %s monitor flag: the kernel would accept the '
                           'request and the driver would ignore it' % flag)
        if match == 'same_major':
            since = tuple(int(x) for x in method.get('x-since', '1.0').split('.'))
            if self.module_minor() < since:
                return False, 'the module\'s API %s is older than this op (%s)' % (
                    self.module()['rtw_api'], method.get('x-since'))
        return True, None
