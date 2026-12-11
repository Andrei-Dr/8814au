# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The kernel's files as the conformance cases read them, derived from the fake transport's world.

The world's own files come first; /sys/class/net, /sys/class/ieee80211 and
/proc/self/status are computed from its interfaces, wiphys, capabilities and user id (the one
the fake transport answers euid() with),
so a write through the SDK shows in the readback the way it does on a rig.
"""
CAP_BITS = {'CAP_NET_ADMIN': 12, 'CAP_NET_RAW': 13}


class FakeFS(object):
    def __init__(self, transport):
        self.t = transport

    @property
    def w(self):
        return self.t.w

    def _phy(self, wiphy):
        return self.w['wiphys'][wiphy]['name']

    def _derived(self, path):
        parts = path.strip('/').split('/')
        if parts == ['proc', 'self', 'status']:
            eff = sum(1 << CAP_BITS[c] for c in self.w['caps'] if c in CAP_BITS)
            uid = self.w.get('uid', 0)
            return 'Name:\tpython3\nUid:\t%d\t%d\t%d\t%d\nCapEff:\t%016x\n' % (uid, uid, uid, uid, eff)
        if parts[:3] == ['sys', 'class', 'ieee80211'] and len(parts) == 5 and parts[4] == 'index':
            for idx, p in self.w['wiphys'].items():
                if p['name'] == parts[3]:
                    return '%d\n' % idx
            return None
        if parts[:3] == ['sys', 'class', 'net'] and len(parts) >= 5:
            i = self.w['ifaces'].get(parts[3])
            if i is None:
                return None
            leaf = '/'.join(parts[4:])
            if leaf == 'ifindex':
                return '%d\n' % i['ifindex']
            if leaf == 'type':
                return '803\n' if i['iftype'] == 6 else '1\n'
            if leaf == 'flags':
                return '0x1003\n' if i['up'] else '0x1002\n'
            if leaf == 'address':
                return i['mac'] + '\n'
            if leaf == 'phy80211/index':
                return '%d\n' % i['wiphy']
            if leaf == 'phy80211/name':
                return self._phy(i['wiphy']) + '\n'
            if leaf.startswith('statistics/'):
                # the netdev counters the inject cases read back: what the fake transport's own loop counted
                key = leaf[len('statistics/'):]
                if key in ('tx_packets', 'tx_dropped'):
                    return '%d\n' % self.w.get('tx_stats', {}).get(parts[3], {}).get(key, 0)
        return None

    def read(self, path):
        v = self.t.read(path)
        return v if v is not None else self._derived(path)

    def realpath(self, path):
        parts = path.strip('/').split('/')
        if parts[:3] == ['sys', 'class', 'net'] and len(parts) == 5 and parts[4] == 'phy80211':
            i = self.w['ifaces'].get(parts[3])
            return None if i is None else '/sys/devices/fake/ieee80211/' + self._phy(i['wiphy'])
        return self.t.realpath(path)

    def listdir(self, path):
        p = path.rstrip('/')
        if p == '/sys/class/net':
            return sorted(self.w['ifaces'])
        if p == '/sys/class/ieee80211':
            return sorted(w['name'] for w in self.w['wiphys'].values())
        if p.startswith('/sys/class/net/'):
            rest = p[len('/sys/class/net/'):]
            if rest.endswith('/statistics'):
                return ['tx_dropped', 'tx_packets'] if rest[:-11] in self.w['ifaces'] else None
            return (['address', 'flags', 'ifindex', 'phy80211', 'statistics', 'type']
                    if rest in self.w['ifaces'] else None)
        return self.t.listdir(path)
