# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Scrub at capture: what the recorder does to every nl80211 attribute stream before it is written.

Walks the stream typed by api/nl80211.map.json and numbered by the vendored
uAPI names, and rebuilds it:
  - a MAC-typed attribute becomes 02:00:00:00:00:NN, numbered in order of
    first sight within one recording (no hash: a hash of a 6-byte address
    with a known vendor prefix can be reversed);
  - an SSID becomes the allowlisted "rtl8814au-test";
  - interface and wiphy names become wlanN and phyN in order of first sight;
  - a regulatory domain (REG_ALPHA2) is kept only when the recording set it
    itself (`alpha2`, given by the kind that sends the hints: its chosen
    country and 00); any other one, the box's own country, becomes ZZ;
    any other string attribute is dropped;
  - the rules and DFS region of a domain (REG_RULES, DFS_REGION) stay
    only when the same message's REG_ALPHA2 is a domain the recording set
    itself; else they are dropped (they name the box's region as well as
    its country letters do);
  - a channel keeps its frequency (FREQ, OFFSET) and nothing else: its
    flags, maximum power and DFS state follow the domain in force, so
    they are dropped, whatever attributes a kernel adds there;
  - seed() numbers this driver's interfaces (name and MAC) first, by
    ascending ifindex, so the adapter is wlan0 and ...:01 in every fixture
    of a session whatever order a dump lists the interfaces in;
  - a binary attribute is kept only when KEEP_BINARY names it (capability
    bitmaps), an attribute the map does not type or an unnamed number is
    dropped; every drop is counted in `dropped` by set and name;
  - containers are rebuilt with their scrubbed children, scalars and flags
    pass unchanged.
tools/api-manifest/leakscan.py (rule C7) checks the result independently.
"""
import struct

NLA_TYPE_MASK = 0x3fff
SSID = b'rtl8814au-test'
SSID_ATTRS = frozenset(('NL80211_ATTR_SSID',))
NAME_ATTRS = {'NL80211_ATTR_IFNAME': 'wlan', 'NL80211_ATTR_WIPHY_NAME': 'phy'}
KEEP_BINARY = {'nl80211_attrs': frozenset(('NL80211_ATTR_EXT_FEATURES', 'NL80211_ATTR_VENDOR_DATA'))}
CONTAINERS = ('nested', 'list', 'indexed')
# a channel's attributes the regulatory domain does not decide; every other one is the region's and dropped
CHANNEL_KEEP = frozenset(('NL80211_FREQUENCY_ATTR_FREQ', 'NL80211_FREQUENCY_ATTR_OFFSET'))
# a domain's own description: kept only beside a REG_ALPHA2 the recording set itself
DOMAIN_ATTRS = frozenset(('NL80211_ATTR_REG_RULES', 'NL80211_ATTR_DFS_REGION'))


def parse(data):
    """[(type with flags, value)] of an attribute stream; ValueError when it is malformed."""
    off, out = 0, []
    while off < len(data):
        if len(data) - off < 4:
            raise ValueError('%d trailing bytes, not an attribute' % (len(data) - off))
        n, t = struct.unpack_from('=HH', data, off)
        if n < 4 or off + n > len(data):
            raise ValueError('attribute length %d overruns the stream at offset %d' % (n, off))
        out.append((t, bytes(data[off + 4:off + n])))
        off += (n + 3) & ~3
    return out


def by_value(rows):
    """{value: name} of an enum's [name, value] rows, first name first (as rtl8814au.manifest names them): an
    alias placed after its canonical name (MAX_NL80211_IFACE_LIMIT after NL80211_IFACE_LIMIT_TYPES) never wins,
    and the __ and NUM_ bookkeeping names are never names."""
    out = {}
    for n, v in rows:
        if not n.startswith(('__', 'NUM_')):
            out.setdefault(int(v), n)
    return out


def build(t, value):
    n = 4 + len(value)
    return struct.pack('=HH', n, t) + value + b'\0' * (-n % 4)


class Scrubber:
    def __init__(self, names, nlmap):
        self.enums = dict((e, by_value(rows)) for e, rows in names['enums'].items())
        self.sets = nlmap['sets']
        self.macs = {}
        self.labels = {}
        self.dropped = {}
        self.alpha2 = None  # the domains a regulatory recording set itself (bytes); None: REG_ALPHA2 is dropped

    def name(self, st, t):
        return self.enums.get(st, {}).get(t & NLA_TYPE_MASK)

    def _drop(self, st, label):
        key = '%s.%s' % (st, label)
        self.dropped[key] = self.dropped.get(key, 0) + 1

    def scrub(self, data, st='nl80211_attrs'):
        out = b''
        rows = parse(data)
        own = self._own_domain(st, rows)
        for t, v in rows:
            name = self.name(st, t)
            if name is None:
                self._drop(st, '#%d' % (t & NLA_TYPE_MASK))
                continue
            if (st == 'nl80211_frequency_attr' and name not in CHANNEL_KEEP) or (name in DOMAIN_ATTRS and not own):
                self._drop(st, name)
                continue
            v = self._value(st, name, self.sets.get(st, {}).get(name), v)
            if v is not None:
                out += build(t, v)
        return out

    def _own_domain(self, st, rows):
        """True when ROWS (one message's attributes) name, in REG_ALPHA2, a domain the recording set itself."""
        if st != 'nl80211_attrs' or self.alpha2 is None:
            return False
        a2 = [v.rstrip(b'\0') for t, v in rows if self.name(st, t) == 'NL80211_ATTR_REG_ALPHA2']
        return len(a2) == 1 and a2[0] in self.alpha2

    def _value(self, st, name, typ, v):
        if name in SSID_ATTRS:
            return SSID
        if name in NAME_ATTRS:
            return self._label(NAME_ATTRS[name], v)
        if name == 'NL80211_ATTR_REG_ALPHA2' and self.alpha2 is not None:
            return v if v.rstrip(b'\0') in self.alpha2 else b'ZZ\0'
        if typ is None or typ == 'string' or (typ == 'binary' and name not in KEEP_BINARY.get(st, ())):
            self._drop(st, name)
            return None
        if typ == 'mac':
            return self._mac(v)
        kind, _, sub = typ.partition(':')
        if kind == 'nested':
            return self.scrub(v, sub)
        if kind in ('list', 'indexed'):
            return b''.join(build(ct, self.scrub(cv, sub)) for ct, cv in parse(v))
        return v

    def seed(self, interfaces):
        """Number this driver's interfaces before anything is scrubbed: INTERFACES [(ifindex, name, mac)] (name and
        mac as the kernel sends them, either may be None), from a GET_INTERFACE dump in any order, get their labels in
        ascending ifindex. The adapter's own interface has the lowest (a vif is created after it), so it is wlan0
        and 02:00:00:00:00:01 in every fixture of a session; a name or address seen later gets the next label."""
        for _, name, mac in sorted(interfaces, key=lambda i: i[0]):
            if name is not None:
                self._label(NAME_ATTRS['NL80211_ATTR_IFNAME'], name)
            if mac is not None:
                self._mac(mac)

    def _mac(self, v):
        if v not in self.macs:
            self.macs[v] = b'\x02\x00\x00' + struct.pack('>I', len(self.macs) + 1)[1:]
        return self.macs[v]

    def _label(self, prefix, v):
        key = (prefix, v.rstrip(b'\0'))
        if key not in self.labels:
            self.labels[key] = '%s%d' % (prefix, sum(1 for p, _ in self.labels if p == prefix))
        return self.labels[key].encode() + b'\0'
