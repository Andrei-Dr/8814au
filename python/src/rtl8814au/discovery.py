# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""L, the live module: what the loaded build reports about itself, read once per call.

Identity from /sys/module/<the manifest's module>, wiphys from a split GET_WIPHY dump merged
per wiphy, interfaces from GET_INTERFACE, the driver of each wiphy from
sysfs. evaluate() decides an op's x-requires against L and the manifest: the
answer is (True, None) or (False, the reason), before anything is sent.
"""
import os
import re

from .errors import Rtl8814auError



def module_name(manifest):
    """The name the module loads under, a fact of its build (api/params.json module, from the Makefile)."""
    return manifest.params['module']['name']


def sys_module(manifest):
    return '/sys/module/' + module_name(manifest)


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


def _widths(band, ht, vht, vht_mcs):
    """The channel widths (MHz) a band offers, as cfg80211_chandef_usable (v6.1 and v6.12 net/wireless/chan.c) reads
    the band's capabilities. 6 GHz: no HT or VHT capability is checked. Elsewhere, IEEE 802.11-2020 bits: 40 MHz =
    HT Capability Information B1 (20/40) and not B14 (40 MHz intolerant); 80 = a VHT Capabilities element; 160 =
    its Supported Channel Width Set (B2-B3) 1 or 2, or its Extended NSS BW Support (B30-B31) nonzero with the
    Extended NSS BW Capable bit (B13) of the VHT MCS set's Tx highest rate."""
    if band == '6ghz':
        return [20, 40, 80, 160]
    widths = [20]
    if ht is not None and ht & 0x2 and not ht & 0x4000:
        widths.append(40)
    if vht is not None:
        widths.append(80)
        tx_highest = int.from_bytes(vht_mcs[6:8], 'little') if vht_mcs is not None and len(vht_mcs) >= 8 else 0
        ext_nss_capable = tx_highest & 0x2000
        if (vht >> 2) & 0x3 in (1, 2) or (ext_nss_capable and vht & 0xc0000000):
            widths.append(160)
    return widths


def _strip(s):
    return s.strip() if s is not None else None


class Live(object):
    def __init__(self, transport, manifest, warnings=None):
        self.t = transport
        self.m = manifest
        self.warnings = warnings if warnings is not None else []  # the op's: a decoded unknown value names itself
        self._module = None
        self._wiphys = None
        self._ifaces = None
        self._channels = {}     # wiphy -> its decoded channels, from the _wiphys dump this Live holds
        self._fresh = {}        # ifname -> its view from one GET_INTERFACE, until a write (forget)

    def forget(self):
        """Drop the per-interface reads: a write may have changed what the kernel would answer now."""
        self._fresh = {}

    def forget_wiphys(self):
        """Drop the wiphy dump and the channels decoded from it: a SET_WIPHY changed what the next dump reports."""
        self._wiphys = None
        self._channels = {}

    # identity
    def module(self):
        if self._module is None:
            d = sys_module(self.m)
            version = _strip(self.t.read(d + '/version'))
            src = _strip(self.t.read(d + '/srcversion'))
            api = _strip(self.t.read(d + '/parameters/rtw_api'))
            self._module = {'loaded': version is not None or src is not None, 'version': version,
                            'srcversion': src, 'rtw_api': api}
        return self._module

    def match(self):
        mod = self.module()
        if not mod['loaded']:
            return 'not_loaded'
        api = mod['rtw_api']
        # 0.0+000000000000 is the header a driver tree carries before gen.py writes the id: no manifest at all
        if not api or re.fullmatch(r'0\.0\+0{12}', api):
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
        return bool(w) and self.phy_module(w.get('NL80211_ATTR_WIPHY_NAME')) == module_name(self.m)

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
        ifname, wiphy, raw = a.get('NL80211_ATTR_IFNAME'), a.get('NL80211_ATTR_WIPHY'), a.get('NL80211_ATTR_IFTYPE')
        unknown = []
        t = self.m.uapi_word('nl80211_iftype', raw, unknown, 'iftype of %s' % ifname) if raw is not None else None
        # only an interface of this driver reaches a result: another driver's type is none of the op's business
        if unknown and self.ours(wiphy):
            self.warnings.extend(x for x in unknown if x not in self.warnings)
        return {'ifname': ifname, 'ifindex': a.get('NL80211_ATTR_IFINDEX'), 'wiphy': wiphy, 'iftype': t,
                'mac': a.get('NL80211_ATTR_MAC'), 'attrs': a}

    def netdev(self, ifname):
        """True when IFNAME is a network interface nl80211 does not report (an Ethernet, a bridge, a wireless
        interface of a driver without cfg80211): the kernel lists it in /sys/class/net, so it exists, and it is no
        interface of this driver. sysfs, which every op that names an interface declares (x-transport)."""
        if ifname in self.ifaces() or ifname in ('.', '..'):
            return False
        return self.t.read('/sys/class/net/%s/ifindex' % ifname) is not None

    def iface(self, ifname):
        """IFNAME's view; not_found when no interface has the name, not_our_driver when its wiphy is another
        driver's or it is not a wireless interface at all."""
        i = self.ifaces().get(ifname)
        if i is None:
            if self.netdev(ifname):
                raise Rtl8814auError('not_our_driver', '%s is not an interface of module %s: it is not a wireless '
                                     'interface (nl80211 does not report it)' % (ifname, module_name(self.m)),
                                     hint='iface.list shows the interfaces of this driver')
            raise Rtl8814auError('not_found', 'no interface %s' % ifname,
                                 hint='iface.list shows the interfaces of this driver')
        if not self.ours(i['wiphy']):
            raise Rtl8814auError('not_our_driver', '%s is not an interface of module %s' % (ifname, module_name(self.m)))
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
        """IFNAME as the kernel has it now, or None: one GET_INTERFACE, shared by every check of the call until a
        write (forget), after which the next ask reads it again."""
        if ifname in self._fresh:
            return self._fresh[ifname]
        i = self.ifaces().get(ifname)
        if i is None:
            return None
        msgs = self.t.nl80211('NL80211_CMD_GET_INTERFACE', {'NL80211_ATTR_IFINDEX': i['ifindex']})
        self._fresh[ifname] = self._iface_view(msgs[0]['attrs']) if msgs else None
        return self._fresh[ifname]

    def adapter(self, ref):
        """The wiphy index of a phy name or of an interface on it; not_found / not_our_driver."""
        for idx, w in self.wiphys().items():
            if w.get('NL80211_ATTR_WIPHY_NAME') == ref:
                if not self.ours(idx):
                    raise Rtl8814auError('not_our_driver', '%s is not an adapter of module %s' % (ref, module_name(self.m)))
                return idx
        return self.iface(ref)['wiphy']

    def channels(self, wiphy):
        """The channels of WIPHY as the kernel sent them, one decoder for every op: {band (2ghz, 5ghz, ...): {'freqs':
        {MHz: {'disabled', 'flags', 'max_tx_power_mbm', 'dfs_state', 'dfs_cac_ms'}}, 'widths': [MHz], 'ht_capa',
        'vht_capa'}}. flags are the frequency's flag attributes the map types (no_ir, radar, no_ht40_minus, ...),
        lowercase, in uAPI order; dfs_state is the nl80211_dfs_state word (usable, unavailable, available) or None;
        widths come from the band's capabilities as cfg80211_chandef_usable reads them (IEEE 802.11-2020: HT
        Capability Information B1 = 40 MHz unless B14, 40 MHz intolerant; a VHT Capabilities element = 80 MHz,
        its Supported Channel Width Set B2-B3 = 160 MHz). Decoded once per wiphy for the dump this Live holds."""
        if wiphy not in self._channels:
            self._channels[wiphy] = self._decode_channels(wiphy)
        return self._channels[wiphy]

    def _decode_channels(self, wiphy):
        m = self.m
        typed = m.map['sets']['nl80211_frequency_attr']
        order = [n for n, _ in m.enums['nl80211_frequency_attr']]
        flag_names = [n for n in order if typed.get(n) == 'flag' and n != 'NL80211_FREQUENCY_ATTR_DISABLED']
        out = {}
        for band, b in sorted((self.wiphys().get(wiphy, {}).get('NL80211_ATTR_WIPHY_BANDS') or {}).items()):
            name = m.name('nl80211_band', band)
            key = name[len('NL80211_BAND_'):].lower() if name else str(band)
            freqs = {}
            for f in b.get('NL80211_BAND_ATTR_FREQS', []):
                if 'NL80211_FREQUENCY_ATTR_FREQ' not in f:
                    continue
                mw = f.get('NL80211_FREQUENCY_ATTR_MAX_TX_POWER')
                state = f.get('NL80211_FREQUENCY_ATTR_DFS_STATE')
                fq = f['NL80211_FREQUENCY_ATTR_FREQ']
                freqs[fq] = {
                    'disabled': bool(f.get('NL80211_FREQUENCY_ATTR_DISABLED')),
                    'flags': [n[len('NL80211_FREQUENCY_ATTR_'):].lower() for n in flag_names if f.get(n)],
                    'max_tx_power_mbm': mw,
                    'dfs_state': m.uapi_word('nl80211_dfs_state', state, self.warnings, 'dfs_state of %d MHz' % fq)
                    if state is not None else None,
                    'dfs_cac_ms': f.get('NL80211_FREQUENCY_ATTR_DFS_CAC_TIME')}
            ht, vht = b.get('NL80211_BAND_ATTR_HT_CAPA'), b.get('NL80211_BAND_ATTR_VHT_CAPA')
            out[key] = {'freqs': freqs, 'widths': _widths(key, ht, vht, b.get('NL80211_BAND_ATTR_VHT_MCS_SET')),
                        'ht_capa': ht, 'vht_capa': vht}
        return out

    def commands(self, wiphy):
        w = self.wiphys().get(wiphy, {})
        return set(self.m.name('nl80211_commands', c) for c in w.get('NL80211_ATTR_SUPPORTED_COMMANDS', []))

    def ext_features(self, wiphy):
        """The nl80211_ext_feature_index numbers WIPHY advertises, ascending: bit N of NL80211_ATTR_EXT_FEATURES is
        byte N / 8, bit N % 8 (wiphy_ext_feature_isset). None when the dump carries no such attribute."""
        bits = self.wiphys().get(wiphy, {}).get('NL80211_ATTR_EXT_FEATURES')
        if bits is None:
            return None
        return [n for n in range(len(bits) * 8) if bits[n // 8] & (1 << (n % 8))]

    def iftypes(self, wiphy):
        w = self.wiphys().get(wiphy, {})
        names = w.get('NL80211_ATTR_SUPPORTED_IFTYPES', []) + w.get('NL80211_ATTR_SOFTWARE_IFTYPES', [])
        # the codec keeps the number of a type the vendored names lack: it reads unknown:<N>, which no request names
        return set(self.m.uapi_word('nl80211_iftype', n if isinstance(n, int) else self.m.value('nl80211_iftype', n))
                   for n in names)

    def stat_names(self, ifname):
        return set(self.t.ethtool_stats(ifname)[0])

    def param_names(self):
        return set(self.t.listdir(sys_module(self.m) + '/parameters') or [])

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
            have = self.iftypes(wiphy)
            ok = want in have
            return ok, None if ok else 'interface type %s is not among this adapter\'s types (it offers %s)' % (
                want, ', '.join(sorted(have)))
        if 'monitor_flag' in r:
            flag = r['monitor_flag']
            if flag.startswith('$param:'):
                # each flag the call asks for, as the kernel names it (MONITOR_FLAG_<WORD>)
                for f in args.get(flag[len('$param:'):]) or []:
                    ok, why = self._monitor_flag(f.upper(), method)
                    if not ok:
                        return ok, why
                return True, None
            return self._monitor_flag(flag, method)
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
            if have is None or self.match() == 'absent':  # 0.0+000000000000: the tree before gen.py wrote an id
                return False, ('the module reports no rtw_api (it is not a build of this tree), and %s needs a '
                               'module with API %s; nothing was sent' % (method['name'], r['api']))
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
        read = self.m.nl80211.get('monitor_flags_read', [])
        if flag not in read:
            return False, ('this driver build does not read the %s monitor flag: the kernel would accept the '
                           'request and the driver would ignore it (it reads: %s)'
                           % (flag.lower(), ', '.join(f.lower() for f in read) or 'none'))
        if match == 'same_major':
            since = tuple(int(x) for x in method.get('x-since', '1.0').split('.'))
            if self.module_minor() < since:
                return False, 'the module\'s API %s is older than this op (%s)' % (
                    self.module()['rtw_api'], method.get('x-since'))
        return True, None
