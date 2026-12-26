# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Record the netlink fixtures and the default-build golden from a real adapter, scrubbed at capture.

    python -m rtl8814au.conformance.record --out DIR [--golden FILE] [--ifname IF]
    python -m rtl8814au.conformance.record --out DIR --snapshot NAME --ifname IF
    python -m rtl8814au.conformance.record --out DIR --refusals station|monitor|width|vif|unprivileged --ifname IF
    python -m rtl8814au.conformance.record --out DIR --frames N [--wait-ms MS] --ifname IF
    python -m rtl8814au.conformance.record --out DIR --regulatory COUNTRY [--rounds N] --ifname IF
    python -m rtl8814au.conformance.record --out DIR --txpower --ifname IF
    python -m rtl8814au.conformance.record --out DIR --txpower-up --level MBM --ifname IF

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

The fourth form listens on a monitor (a packet socket, nothing sent) and
keeps what the SDK's fake packet ring replays: each frame cut at capture to
its radiotap and 802.11 MAC headers, every address replaced (frames.py).

The fifth form CHANGES THE REGULATORY DOMAIN OF THE WHOLE MACHINE and puts it
back (Recorder.regulatory): run it only as root on a box whose own network
does not depend on the domain. It records GET_REG (doit, doit for the
adapter's wiphy, dumpit), the split wiphy dump, the adapter's channel plan
rows (ethtool -S reg_chplan, reg_country) and rtw_regd_user_hint before and
after a user hint to COUNTRY, a repeat of it, a hint to 00, and the hint that
restores the domain found; it exits 4 when that domain does not come back.
Only COUNTRY and 00 stay in the fixtures; any other domain becomes ZZ (in
REG_ALPHA2 and in the reg_country row). reg_chplan, the plan's ID, is read
but never written, in no form: it names the adapter's region whichever way
its plan was chosen (so also not in the golden form's ethtool values). Each
hint's latency, from its ACK to the domain in force and to the plan rows
moving, goes to reg_latency.json; --rounds N sends the COUNTRY and 00 hints
N-1 more times for more samples.

The sixth form SETS THE ADAPTER'S TX POWER and puts automatic back
(Recorder.txpower): run it only as root, on a module with rtw_api, with IF
down for the whole run, so that nothing is sent while a power is set. It
records SET_WIPHY automatic, limited, fixed and two levels the driver must
refuse, each followed by GET_INTERFACE (the power in force, when the driver
reports one) and the txpower line of `iw dev IF info` when iw is installed,
then automatic again. It never brings IF up; it exits 4 when automatic is not
taken back, IF came up, or the power in force after differs from before (the
two are compared only when both reads carry a level, and the output says so).

The seventh form reads a power back, which the driver reports only while the
chip is up (Recorder.txpower_up): with IF up, not associated and nothing
queued, it sets the fixed level MBM, reads it back, and puts automatic back,
read back too. The driver takes a level per transmit path while a channel's
maximum is the adapter's total, so the caller gives MBM (the channel's maximum
less the margin for the paths it counts); a level above the maximum of the
channel IF is on (read live) is refused with nothing set, and the level is kept
in provenance.json. It exits 4 when automatic is not taken back or the power in
force differs from before; IF is then to be taken down by whoever brought it up.
"""
import argparse
import errno as _errno
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import time

from ..manifest import load
from .check import Ctx, RealFS
from .frames import FrameScrubber
from .kernel import ARPHRD_IEEE80211_RADIOTAP, MODULE, SYS_MOD, adapter_ifname, bound_phys
from . import linux
from .linux import attrs_of, nla
from .scrub import Scrubber

NOBODY = 0x7ffffff0
# the USB device's attributes the SDK reads (driver.identity); the serial, the bus path and the rest are never read
USB_ATTRS = ('idVendor', 'idProduct', 'bcdDevice', 'speed')
MAC_TEXT = re.compile(r'^(?:[0-9A-Fa-f]{2}[:-]){5}[0-9A-Fa-f]{2}$')
COUNTRY_TEXT = re.compile(r'^[A-Za-z]{2}$')
# what must read the same before and after the refusal recordings
WATCHED = ('NL80211_ATTR_IFTYPE', 'NL80211_ATTR_IFNAME', 'NL80211_ATTR_MAC', 'NL80211_ATTR_WIPHY',
           'NL80211_ATTR_WIPHY_FREQ', 'NL80211_ATTR_CHANNEL_WIDTH', 'NL80211_ATTR_CENTER_FREQ1',
           'NL80211_ATTR_CENTER_FREQ2', 'NL80211_ATTR_4ADDR')


SECOND_VIF = 'rtwconf1'
# --regulatory: how long a hint may take to be in force (GET_REG polled every REG_POLL_S), and the settle after it:
# the driver takes a user's country into its channel plan in its command thread a moment after the kernel applied
# it, and writes the plan rows last
REG_WAIT_S, REG_POLL_S, REG_SETTLE_S = 5.0, 0.1, 2.0
# a reg_country row naming neither the country chosen nor 00: 'ZZ' (a code ISO 3166 leaves to users, no country)
REG_COUNTRY_SCRUBBED = ord('Z') * 256 + ord('Z')
# the module parameters whose value names the region the module was loaded for (api/params.json: a channel plan's
# ID; FCC, MKK or ETSI): never written, in no form, set or not; the golden keeps their names
REGION_PARAMS = ('rtw_channel_plan', 'rtw_dfs_region_domain')
# hint latency (reg_latency.json, what reg.set's SETTLE_S / ROWS_WAIT_S are set from): from a hint's ACK, GET_REG and
# the plan rows read every LAT_POLL_S until the domain is in force (at most REG_WAIT_S) and the rows moved (at most
# LAT_ROWS_WINDOW_S after that, 2.5 times reg.set's ROWS_WAIT_S, so that a tail past it is seen); --rounds repeats
# the country and 00 hints for more samples
LAT_POLL_S, LAT_ROWS_WINDOW_S = 0.02, 5.0
MAX_ROUNDS = 20
# --txpower: limited and fixed ask for the lowest maximum of the adapter's enabled channels (its GET_WIPHY) less 3 dB,
# a level every channel allows; then two levels the driver must refuse (cfg80211_rtw_set_txpower: EINVAL outside
# -10000..10000 mBm): the largest NL80211_ATTR_WIPHY_TX_POWER_LEVEL carries (the kernel reads it as an int) and the
# first one past the driver's range
TXP_BELOW_MAX_MBM = 300
TXP_OUT_OF_RANGE = (('fixed_int32_max', 0x7fffffff), ('fixed_10001', 10001))
IFF_UP = 0x1  # include/uapi/linux/if.h
NOT_RESTORED = {'txpower': 'TX POWER NOT RESTORED: set automatic by hand before %s goes up',
                'txpower_up': 'TX POWER NOT RESTORED: take %s down and set automatic by hand'}
# the one line of `iw dev IF info` kept beside the fixtures (iw prints the interface's level as dBm with two decimals)
# the blanks around it stay on its line ([^\S\n], never \s, which spans lines and made a run of empty lines
# quadratic: every line start rescanned the run)
IW_TXPOWER = re.compile(r'^[^\S\n]*(txpower -?\d+\.\d{2} dBm)[^\S\n]*$', re.M)


def _u32(r, name, v):
    return r._attr(name, struct.pack('=I', v))


def _ix(r, ifindex, wiphy):
    return _u32(r, 'NL80211_ATTR_IFINDEX', ifindex)


def _flags(r):
    return r._attr('NL80211_ATTR_MNTR_FLAGS', nla(r.mntr_fcsfail, b''))


def _freq(r, i, w):
    """A frequency this wiphy lists and has not disabled (the refusal comes before the frequency is read)."""
    return _ix(r, i, w) + _u32(r, 'NL80211_ATTR_WIPHY_FREQ', r.chan['listed'])


def _wide(r, i, w):
    f, c, _ = r.chan['wide_160']
    return _ix(r, i, w) + _u32(r, 'NL80211_ATTR_WIPHY_FREQ', f) \
        + _u32(r, 'NL80211_ATTR_CHANNEL_WIDTH', r.width_160) + _u32(r, 'NL80211_ATTR_CENTER_FREQ1', c)


# kind -> [(fixture, command, attributes(recorder, ifindex, wiphy))]; the frequencies come from the adapter's own
# GET_WIPHY (Recorder.chan), never typed in
REFUSALS = {
    'station': [
        ('refuse_set_channel_station', 'NL80211_CMD_SET_CHANNEL', _freq),
        ('refuse_set_interface_flags_station', 'NL80211_CMD_SET_INTERFACE', lambda r, i, w: _ix(r, i, w) + _flags(r)),
    ],
    'monitor': [
        ('refuse_set_channel_no_channel', 'NL80211_CMD_SET_CHANNEL',
         lambda r, i, w: _ix(r, i, w) + _u32(r, 'NL80211_ATTR_WIPHY_FREQ', r.chan['unlisted'])),
    ],
    'width': [
        ('refuse_set_channel_160', 'NL80211_CMD_SET_CHANNEL', _wide),
    ],
    'vif': [
        ('refuse_new_interface_second_vif', 'NL80211_CMD_NEW_INTERFACE',
         lambda r, i, w: _u32(r, 'NL80211_ATTR_WIPHY', w) + r._attr('NL80211_ATTR_IFNAME', SECOND_VIF.encode() + b'\0')
         + _u32(r, 'NL80211_ATTR_IFTYPE', r.iftype['monitor'])),
    ],
    'unprivileged': [
        ('refuse_set_channel_unprivileged', 'NL80211_CMD_SET_CHANNEL', _freq),
        ('refuse_set_interface_unprivileged', 'NL80211_CMD_SET_INTERFACE', lambda r, i, w: _ix(r, i, w) + _flags(r)),
        # the privilege check comes before any lookup: both name nobody, so a kernel that let one through would
        # answer ENODEV and create or delete nothing
        ('refuse_new_interface_unprivileged', 'NL80211_CMD_NEW_INTERFACE',
         lambda r, i, w: _u32(r, 'NL80211_ATTR_WIPHY', NOBODY)
         + r._attr('NL80211_ATTR_IFNAME', SECOND_VIF.encode() + b'\0')
         + _u32(r, 'NL80211_ATTR_IFTYPE', r.iftype['monitor'])),
        ('refuse_del_interface_unprivileged', 'NL80211_CMD_DEL_INTERFACE', lambda r, i, w: _ix(r, NOBODY, w)),
    ],
}
# kind -> [(fixture, rtnetlink message type, ifinfomsg fields)]: link.set_state's RTM_NEWLINK (pyroute2's link('set',
# state='up'): IFF_UP in flags and change), at nobody for the same reason
RTNL_REFUSALS = {
    'unprivileged': [('refuse_newlink_unprivileged', 'RTM_NEWLINK',
                      {'family': 0, 'type': 0, 'index': NOBODY, 'flags': 1, 'change': 1})],
}
# the interface type a kind needs before anything is sent
KIND_IFTYPE = {'station': 'station', 'monitor': 'monitor', 'width': 'monitor'}

# The VHT Capabilities Information field of IEEE Std 802.11-2020 (VHT Capabilities element), as Linux v6.1 names it in
# include/linux/ieee80211.h: IEEE80211_VHT_CAP_SUPP_CHAN_WIDTH_MASK (bits 2-3), IEEE80211_VHT_CAP_EXT_NSS_BW_MASK
# (bits 30-31); the VHT Supported MCS Set's tx_highest bit 13 is IEEE80211_VHT_EXT_NSS_BW_CAPABLE.
VHT_SUPP_CHAN_WIDTH_MASK = 0x0000000C
VHT_EXT_NSS_BW_MASK = 0xC0000000
VHT_EXT_NSS_BW_CAPABLE = 1 << 13


def wiphy_channels(replies, m):
    """{'freqs': {band: [(MHz, disabled)]}, 'vht': {band: (VHT_CAPA, VHT_MCS_SET bytes or None)}, 'max': {MHz:
    max_tx_power mBm}} from the attribute streams of one wiphy's GET_WIPHY (a split dump spreads a band over several
    messages)."""
    battr = dict((n, v) for n, v in m.enums['nl80211_band_attr'])
    fattr = dict((n, v) for n, v in m.enums['nl80211_frequency_attr'])
    bands_at = m.value('nl80211_attrs', 'NL80211_ATTR_WIPHY_BANDS')
    freqs, vht, top = {}, {}, {}
    for attrs in replies:
        for t, bands in attrs_of(attrs):
            if t != bands_at:
                continue
            for band, body in attrs_of(bands):
                inner = dict(attrs_of(body))
                for _, f in attrs_of(inner.get(battr['NL80211_BAND_ATTR_FREQS'], b'')):
                    fa = dict(attrs_of(f))
                    if fattr['NL80211_FREQUENCY_ATTR_FREQ'] in fa:
                        mhz = struct.unpack('=I', fa[fattr['NL80211_FREQUENCY_ATTR_FREQ']][:4])[0]
                        freqs.setdefault(band, []).append((mhz, fattr['NL80211_FREQUENCY_ATTR_DISABLED'] in fa))
                        if fattr['NL80211_FREQUENCY_ATTR_MAX_TX_POWER'] in fa:
                            top[mhz] = struct.unpack('=I', fa[fattr['NL80211_FREQUENCY_ATTR_MAX_TX_POWER']][:4])[0]
                capa = inner.get(battr['NL80211_BAND_ATTR_VHT_CAPA'])
                if capa is not None:
                    vht[band] = (struct.unpack('=I', capa[:4])[0], inner.get(battr['NL80211_BAND_ATTR_VHT_MCS_SET']))
    return {'freqs': freqs, 'vht': vht, 'max': top}


def wide_160(ch, m):
    """(control MHz, center MHz, why it would not be refused or None) for a 160 MHz request in the 5 GHz band: the
    first run of eight enabled channels 20 MHz apart, center 70 MHz above its lowest (a center cfg80211_chandef_valid
    accepts). None as the reason means cfg80211_chandef_usable must refuse it from the band's VHT caps (v6.1
    net/wireless/chan.c, case NL80211_CHAN_WIDTH_160) inside nl80211_parse_chandef, before any driver op."""
    band = m.value('nl80211_band', 'NL80211_BAND_5GHZ')
    on = set(f for f, off in ch['freqs'].get(band, []) if not off)
    start = next((f for f in sorted(on) if all(f + 20 * k in on for k in range(8))), None)
    if start is None:
        return None, None, 'no 160 MHz block of eight enabled 5 GHz channels on this adapter'
    capa, mcs = ch['vht'].get(band, (None, None))
    if capa is None:
        return start, start + 70, None
    ext_nss = mcs is not None and len(mcs) >= 8 and struct.unpack('<H', mcs[6:8])[0] & VHT_EXT_NSS_BW_CAPABLE
    if capa & VHT_SUPP_CHAN_WIDTH_MASK or (ext_nss and capa & VHT_EXT_NSS_BW_MASK):
        return start, start + 70, 'this adapter advertises 160 MHz (VHT_CAPA 0x%08X)' % capa
    return start, start + 70, None


class Recorder(object):
    def __init__(self, genl, fs, manifest=None, ethtool=None, euid=None, rtnl=None):
        m = manifest or load()
        self.euid = os.geteuid() if euid is None else euid
        self.genl = genl
        self.rtnl = rtnl  # an rtnetlink socket (linux.Rtnl), opened by main only for a kind that sends on one
        self.ctx = Ctx(None, fs, argparse.Namespace(ifname=None))
        self.names = m.names
        self.cmd_num = dict((n, v) for n, v in m.enums['nl80211_commands'])
        self.cmd_name = dict((v, m.name('nl80211_commands', v)) for _, v in m.enums['nl80211_commands'])
        self.attr_num = dict((n, v) for n, v in m.enums['nl80211_attrs'])
        self.scrubber = Scrubber(m.names, m.map)
        self.iftype = {'station': m.value('nl80211_iftype', 'NL80211_IFTYPE_STATION'),
                       'monitor': m.value('nl80211_iftype', 'NL80211_IFTYPE_MONITOR')}
        self.mntr_fcsfail = m.value('nl80211_mntr_flags', 'NL80211_MNTR_FLAG_FCSFAIL')
        self.width_160 = m.value('nl80211_chan_width', 'NL80211_CHAN_WIDTH_160')
        self.manifest = m
        # the channel plan rows (chplan, country) and the user-hint parameter, under the names the catalog's
        # x-regplan gives them (rule C3 holds each to the facts or api/pending.json)
        rp = m.catalog['x-regplan']
        self.plan_rows = (rp['chplan']['counter'], rp['country']['counter'])
        self.user_hint = rp['user_hint']['param']
        self.chan = None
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

    def rtnl_fixture(self, name, typ, fields):
        """One rtnetlink request (an ifinfomsg, no attributes) and the kernel's answer. Nothing in it is the
        machine's: the index is nobody's, the flags are the request's."""
        _, error = self.rtnl.request(getattr(linux, typ), linux.ifinfomsg(**fields))
        return {
            'fixture': name, 'source': 'recorded', 'kernel': self.kernel,
            'request': {'type': typ, 'flags': ['request', 'ack'], 'ifinfomsg': dict(fields), 'attrs': ''},
            'replies': [],
            'error': None if error is None else {
                'errno': error.errno, 'errno_name': _errno.errorcode.get(error.errno),
                'extack': {'msg': error.extack_msg, 'offset': error.extack_offset}},
        }

    def _ours(self):
        ours = set(i for i in bound_phys(self.ctx).values() if i is not None)
        if not ours:
            raise SystemExit('no wiphy bound to module %s' % MODULE)
        return ours

    def _seed(self, ours):
        """Seed the scrubber with this driver's interfaces as a GET_INTERFACE dump lists them now (a read), so
        their labels follow ifindex, not the dump's order (Scrubber.seed). Kept in memory, never written."""
        replies, error = self.genl.request(self.cmd_num['NL80211_CMD_GET_INTERFACE'], b'', True)
        if error is not None:
            raise SystemExit('GET_INTERFACE dump: %s; nothing sent' % error)
        at = dict((self.attr_num[n], n) for n in ('NL80211_ATTR_IFINDEX', 'NL80211_ATTR_IFNAME', 'NL80211_ATTR_MAC'))
        found = []
        for _, _, attrs in replies:
            if self._wiphy_of(attrs) in ours:
                d = dict((at[t], v) for t, v in attrs_of(attrs) if t in at)
                if 'NL80211_ATTR_IFINDEX' in d:
                    found.append((struct.unpack('=I', d['NL80211_ATTR_IFINDEX'][:4])[0], d.get('NL80211_ATTR_IFNAME'),
                                  d.get('NL80211_ATTR_MAC')))
        self.scrubber.seed(found)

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
        ours = self._ours()
        self._seed(ours)
        fixtures = [self.fixture('get_interface_' + name, 'NL80211_CMD_GET_INTERFACE', dump=True, ours=ours),
                    self.fixture('get_interface_ifindex_' + name, 'NL80211_CMD_GET_INTERFACE',
                                 _u32(self, 'NL80211_ATTR_IFINDEX', self._ifindex(ifname)))]
        for fx in fixtures:
            if fx['error'] is not None or not fx['replies']:
                raise SystemExit('%s: no replies (%s)' % (fx['fixture'], fx['error']))
        return fixtures

    def record(self, ifname=None):
        ours = self._ours()
        self._seed(ours)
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

    def _channels(self, wiphy):
        """The frequencies the refusals use, from this wiphy's GET_WIPHY (a read): 'listed' (the first enabled
        one), 'unlisted' (100 MHz below the lowest one listed, enabled or not: no channel), 'wide_160'."""
        split = self._attr('NL80211_ATTR_SPLIT_WIPHY_DUMP', b'')
        replies, error = self.genl.request(self.cmd_num['NL80211_CMD_GET_WIPHY'], split, True)
        if error is not None:
            raise SystemExit('GET_WIPHY dump: %s; nothing sent' % error)
        ch = wiphy_channels([a for _, _, a in replies if self._wiphy_of(a) == wiphy], self.manifest)
        every = sorted(f for fs in ch['freqs'].values() for f, _ in fs)
        on = [f for _, fs in sorted(ch['freqs'].items()) for f, off in fs if not off]
        if not on:
            raise SystemExit('wiphy %d lists no enabled frequency; nothing sent' % wiphy)
        return {'listed': on[0], 'unlisted': every[0] - 100, 'wide_160': wide_160(ch, self.manifest)}

    def refusals(self, kind, ifname):
        """Requests the kernel must refuse, recorded with its errno and extack. Each is chosen so that it is
        refused before anything is touched (v6.1 net/wireless/nl80211.c, this driver's ioctl_cfg80211.c):
          station       SET_CHANNEL fails nl80211_can_set_dev_channel (EOPNOTSUPP); monitor flags without a
                        type fail nl80211_parse_mon_options (EINVAL)
          monitor       a frequency with no channel fails nl80211_parse_chandef (EINVAL)
          width         160 MHz on a monitor, on a block of enabled channels, sent only when the band's VHT caps
                        offer no 160 MHz: cfg80211_chandef_usable fails inside nl80211_parse_chandef (EINVAL)
          vif          with this driver's monitor vif present, a second NEW_INTERFACE monitor is refused by the
                        driver (one vif per adapter: EBUSY)
          unprivileged  SET_CHANNEL and SET_INTERFACE from a user without CAP_NET_ADMIN (genl's admin check), and
                        NEW_INTERFACE, DEL_INTERFACE and rtnetlink's RTM_NEWLINK at nobody's index (the privilege
                        check comes before any lookup: EPERM, and anything else fails the run). Only as a user
                        without CAP_NET_ADMIN, and with the adapter's monitor vif present, so the refused second
                        vif's name is wlan2 beside the adapter (wlan0) and its vif (wlan1) in every session.
        IFNAME's type, channel and address and the names of this driver's interfaces are read before and
        after; any difference, or a request that was not refused, ends the run with nothing written (and a
        second vif that was created anyway is deleted)."""
        ours = self._ours()
        self._seed(ours)
        ifindex = self._ifindex(ifname)
        before = self._state(ifindex), self._names(ours)
        have = struct.unpack('=I', before[0].get('NL80211_ATTR_IFTYPE', b'\0\0\0\0'))[0]
        wiphy = struct.unpack('=I', before[0].get('NL80211_ATTR_WIPHY', b'\0\0\0\0'))[0]
        need = KIND_IFTYPE.get(kind)
        if need and have != self.iftype[need]:
            raise SystemExit('%s is not a %s (iftype %d); nothing sent' % (ifname, need, have))
        if kind == 'vif' and len(before[1]) < 2:
            raise SystemExit('no monitor vif beside %s (interfaces %s); nothing sent' % (ifname, before[1]))
        if kind == 'unprivileged':
            if self.euid == 0:
                raise SystemExit('the unprivileged refusals run as a user other than root; nothing sent')
            if self.ctx.cap_net_admin:
                raise SystemExit('the unprivileged refusals run without CAP_NET_ADMIN (CapEff has it); nothing sent')
            if len(before[1]) < 2:
                raise SystemExit('the unprivileged refusals run with the adapter\'s monitor vif present (interfaces '
                                 '%s); nothing sent' % before[1])
        if kind != 'vif':
            self.chan = self._channels(wiphy)
            if kind == 'width' and self.chan['wide_160'][2]:
                raise SystemExit('%s; nothing sent' % self.chan['wide_160'][2])
        fixtures = [self.fixture(name, cmd, extra(self, ifindex, wiphy)) for name, cmd, extra in REFUSALS[kind]]
        fixtures += [self.rtnl_fixture(name, typ, fields) for name, typ, fields in RTNL_REFUSALS.get(kind, ())]
        after = self._state(ifindex), self._names(ours)
        problems = ['the kernel did not refuse %s' % fx['fixture'] for fx in fixtures if fx['error'] is None]
        if kind == 'unprivileged':
            problems += ['%s: %s, not EPERM' % (fx['fixture'], fx['error']['errno_name']) for fx in fixtures
                         if fx['error'] is not None and fx['error']['errno_name'] != 'EPERM']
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

    def frames(self, ifname, max_frames, wait_ms, capture=None):
        """The frames a monitor hears, for the packet ring of the SDK's fake: up to MAX_FRAMES within WAIT_MS on
        IFNAME, which must be this driver's interface, a monitor (GET_INTERFACE) with radiotap headers (sysfs type
        803), on the channel the lab gave it. Each frame is cut and scrubbed at capture (frames.FrameScrubber);
        times are kept as gaps from the first frame. Only reads: nothing is sent to the adapter."""
        ours = self._ours()
        ifindex = self._ifindex(ifname)
        st = self._state(ifindex)
        if struct.unpack('=I', st.get('NL80211_ATTR_WIPHY', b'\xff\xff\xff\xff'))[0] not in ours:
            raise SystemExit('%s is not on a wiphy of %s; nothing captured' % (ifname, MODULE))
        have = struct.unpack('=I', st.get('NL80211_ATTR_IFTYPE', b'\0\0\0\0'))[0]
        if have != self.iftype['monitor']:
            raise SystemExit('%s is not a monitor (iftype %d); nothing captured' % (ifname, have))
        linktype = int(self.ctx.read('sys/class/net/%s/type' % ifname) or 0)
        if linktype != ARPHRD_IEEE80211_RADIOTAP:
            raise SystemExit('%s has link type %d, not radiotap (803); nothing captured' % (ifname, linktype))
        got = (capture or linux.capture)(ifname, max_frames, wait_ms / 1000.0)
        fs = FrameScrubber()
        kept = []
        for data, wire, t in got:
            cut = fs.scrub(data)
            if cut is not None:
                kept.append((cut, wire, t))
        t0 = kept[0][2] if kept else 0
        self.frames_dropped = dict(fs.dropped)
        return [{'fixture': 'monitor_sample', 'source': 'recorded', 'kernel': self.kernel, 'linktype': linktype,
                 'frames': [{'data': d.hex(), 'wire': w, 'sec': (t - t0) // 10 ** 9, 'nsec': (t - t0) % 10 ** 9}
                            for d, w, t in kept]}]

    def _alpha2(self):
        """The global domain now (GET_REG doit, a read), as the kernel names it: kept in memory, never written."""
        replies, error = self.genl.request(self.cmd_num['NL80211_CMD_GET_REG'], b'', False)
        if error is not None or len(replies) != 1:
            raise SystemExit('GET_REG: %s' % (error or '%d replies' % len(replies)))
        want = self.attr_num['NL80211_ATTR_REG_ALPHA2']
        for t, v in attrs_of(replies[0][2]):
            if t & 0x3fff == want:
                return v.rstrip(b'\0').decode('ascii', 'replace')
        raise SystemExit('GET_REG names no domain')

    def _rows(self, ifname):
        """The adapter's channel plan rows now (ethtool -S), unscrubbed and kept in memory; None for a module
        without them."""
        if self.ethtool is None:
            return None
        names, values = self.ethtool(ifname)
        got = dict(zip(names, values))
        if not any(r in got for r in self.plan_rows):
            return None
        return dict((r, got.get(r)) for r in self.plan_rows)

    def _country_row(self, c):
        """A reg_country row value as it may leave the machine: its letters (first * 256 + second) kept only for 00
        or a country a regulatory recording chose itself, else ZZ, as REG_ALPHA2; 0 (a plan chosen by id) stays."""
        if not c:
            return c
        a2 = bytes(((c >> 8) & 0xff, c & 0xff))
        return c if a2 == b'00' or a2 in (self.scrubber.alpha2 or ()) else REG_COUNTRY_SCRUBBED

    def _rows_now(self, ifname):
        """_rows for a latency sample: a read that fails (the interface went away) is no sample, never a stop, so
        that a hint that puts the domain back is still sent and polled."""
        try:
            return self._rows(ifname)
        except OSError:
            return None

    def _drop_plan_id(self):
        """reg_chplan, the channel plan's ID, never leaves the machine: it names the region of the adapter's own plan
        however that was chosen (a country maps to its plan in rtw_chplan.c; a plan by id comes from the EEPROM), so
        it is dropped with nothing in its place, and counted as the scrubber's drops are."""
        self.scrubber._drop('ethtool', self.plan_rows[0])

    def _plan(self, name, ifname):
        """The adapter's channel plan rows (ethtool -S, None for a module without them) as they may leave the machine,
        and rtw_regd_user_hint. reg_chplan is dropped (_drop_plan_id). reg_country names a country as its letters
        (first * 256 + second): one other than the country chosen or 00 (the box's own) becomes ZZ, as REG_ALPHA2
        does; 0 (a plan chosen by id) stays."""
        rows = self._rows(ifname)
        chplan, country = self.plan_rows
        if rows is not None:
            if rows.pop(chplan, None) is not None:
                self._drop_plan_id()
            if rows.get(country) is not None:
                rows[country] = self._country_row(rows[country])
        return {'fixture': name, 'source': 'recorded', 'kernel': self.kernel, 'rows': rows,
                self.user_hint: self._param(self.user_hint)}

    def _reg_reads(self, tag, wiphy, ours, ifname):
        split = self._attr('NL80211_ATTR_SPLIT_WIPHY_DUMP', b'')
        out = [self.fixture('get_reg_' + tag, 'NL80211_CMD_GET_REG'),
               self.fixture('get_reg_wiphy_' + tag, 'NL80211_CMD_GET_REG', _u32(self, 'NL80211_ATTR_WIPHY', wiphy)),
               self.fixture('get_reg_dump_' + tag, 'NL80211_CMD_GET_REG', dump=True),
               self.fixture('get_wiphy_split_' + tag, 'NL80211_CMD_GET_WIPHY', split, dump=True, ours=ours)]
        for fx in out:
            if fx['error'] is not None or not fx['replies']:
                raise SystemExit('%s: no replies (%s)' % (fx['fixture'], fx['error']))
        return out + [self._plan('reg_plan_' + tag, ifname)]

    def _hint(self, tag, alpha2, sleep, clock, ifname):
        """REQ_SET_REG ALPHA2 recorded, then from its ACK GET_REG and IFNAME's plan rows polled every LAT_POLL_S
        until ALPHA2 is in force (at most REG_WAIT_S) and the rows moved from what they were before the hint (at
        most LAT_ROWS_WINDOW_S more), then REG_SETTLE_S more. Appends the step's latency to self.latency (times
        only: no domain or row value). (fixture, in force)."""
        rows0 = self._rows_now(ifname)
        fx = self.fixture('req_set_reg_' + tag, 'NL80211_CMD_REQ_SET_REG',
                          self._attr('NL80211_ATTR_REG_ALPHA2', alpha2.encode('ascii') + b'\0'))
        lat = {'step': tag, 'error': fx['error']['errno_name'] if fx['error'] else None, 'in_force_ms': None,
               'rows_moved_ms': None, 'rows': 'read' if rows0 is not None else 'absent'}
        self.latency.append(lat)
        if fx['error'] is not None:
            return fx, False
        t0 = clock()
        rows_end = None
        while True:
            now = clock()
            if lat['in_force_ms'] is None and self._alpha2() == alpha2:
                lat['in_force_ms'] = round((now - t0) * 1000.0, 1)
                rows_end = now + LAT_ROWS_WINDOW_S
            if rows0 is not None and lat['rows_moved_ms'] is None and self._rows_now(ifname) not in (None, rows0):
                lat['rows_moved_ms'] = round((now - t0) * 1000.0, 1)
            if rows_end is None and now - t0 >= REG_WAIT_S:
                break
            if rows_end is not None and (rows0 is None or lat['rows_moved_ms'] is not None or now >= rows_end):
                break
            sleep(LAT_POLL_S)
        ok = self._alpha2() == alpha2
        sleep(REG_SETTLE_S)
        return fx, ok

    def regulatory(self, country, ifname, sleep=time.sleep, clock=time.monotonic, rounds=1):
        """The regulatory exchanges of a user hint, and the hint that puts the domain back (the fifth form). Refuses
        with nothing sent: not root, a COUNTRY that is not two capitals, or a domain in force that no user hint
        restores (98, an intersection; 99, a driver's own). ROUNDS > 1 repeats the COUNTRY and 00 hints for their
        latency only (steps country_N, world_N; no fixtures). self.hints: [(step, in force)]; self.latency: each
        hint's latency (_hint); self.restored."""
        if not (COUNTRY_TEXT.match(country) and country.isupper()):
            raise SystemExit('--regulatory takes a country in two capitals, not %r; nothing sent' % country)
        if self.euid != 0:
            raise SystemExit('--regulatory sends REQ_SET_REG and runs as root; nothing sent')
        ours = self._ours()
        wiphy = self.ctx.read('sys/class/net/%s/phy80211/index' % ifname)
        if wiphy is None or int(wiphy) not in ours:
            raise SystemExit('%s is not an interface of a wiphy bound to %s; nothing sent' % (ifname, MODULE))
        wiphy = int(wiphy)
        self._seed(ours)
        before = self._alpha2()
        if before != '00' and not (COUNTRY_TEXT.match(before) and before.isupper()):
            raise SystemExit('the domain in force is %s, which no user hint restores; nothing sent' % before)
        self.scrubber.alpha2 = frozenset((country.encode('ascii'), b'00'))
        fixtures = self._reg_reads('before', wiphy, ours, ifname)
        self.hints, self.latency = [], []
        try:
            for tag, a2 in (('country', country), ('repeat', country), ('world', '00')):
                fx, ok = self._hint(tag, a2, sleep, clock, ifname)
                self.hints.append((tag, ok))
                fixtures.append(fx)
                fixtures.extend(self._reg_reads(tag, wiphy, ours, ifname))
            for n in range(2, rounds + 1):
                for tag, a2 in (('country', country), ('world', '00')):
                    self.hints.append(('%s_%d' % (tag, n), self._hint('%s_%d' % (tag, n), a2, sleep, clock, ifname)[1]))
        except BaseException as e:
            # a run that stops after a hint (a read that fails, an interrupt) still puts the domain found back;
            # main exits 4 when that fails too
            try:
                self.restored = self._hint('restore', before, sleep, clock, ifname)[1]
            except SystemExit:
                self.restored = False
            raise SystemExit('%s; the domain found put back: %s' % (str(e) or type(e).__name__,
                                                                   'yes' if self.restored else 'NO'))
        fx, self.restored = self._hint('restore', before, sleep, clock, ifname)
        fixtures.append(fx)
        fixtures.append(self.fixture('get_reg_restore', 'NL80211_CMD_GET_REG'))
        return fixtures

    def _up(self, ifname):
        """Whether IFNAME is up (IFF_UP in its sysfs flags); also True when the flags cannot be read (an interface
        that went away), so that nothing more is sent."""
        v = self.ctx.read('sys/class/net/%s/flags' % ifname)
        try:
            return v is None or bool(int(v, 16) & IFF_UP)
        except ValueError:
            return True

    def _txp_level(self, fx):
        """The power in force (mBm) a GET_INTERFACE fixture carries, or None (the driver's get_tx_power failed)."""
        want = self.attr_num['NL80211_ATTR_WIPHY_TX_POWER_LEVEL']
        for r in fx['replies']:
            for t, v in attrs_of(bytes.fromhex(r['attrs'])):
                if t & 0x3fff == want:
                    return struct.unpack('=i', v[:4])[0]
        return None

    def _txp_start(self, ifname, iw, up):
        """What both TX power kinds check before anything is sent (root, rtw_api, this driver's IFNAME, IFNAME down
        or, with UP, up), then this wiphy's channels from its split GET_WIPHY (a read). Sets up _txp_read/_send."""
        flag = '--txpower-up' if up else '--txpower'
        if self.euid != 0:
            raise SystemExit('%s sends SET_WIPHY and runs as root; nothing sent' % flag)
        if self.ctx.read(SYS_MOD + '/parameters/rtw_api') is None:
            raise SystemExit('module %s has no rtw_api: its TX power request has no automatic to go back to; nothing '
                             'sent' % MODULE)
        ours = self._ours()
        wiphy = self.ctx.read('sys/class/net/%s/phy80211/index' % ifname)
        if wiphy is None or int(wiphy) not in ours:
            raise SystemExit('%s is not an interface of a wiphy bound to %s; nothing sent' % (ifname, MODULE))
        wiphy = int(wiphy)
        ifindex = self._ifindex(ifname)
        if up and not self._up(ifname):
            raise SystemExit('%s is down: --txpower-up reads the power back from an up interface (the driver knows '
                             'one only once the chip is up); bring it up, not associated, first; nothing sent' % ifname)
        if not up and self._up(ifname):
            raise SystemExit('%s is up (or its flags cannot be read): --txpower runs on a down interface, so that '
                             'nothing is sent while a power is set; bring it down first; nothing sent' % ifname)
        split = self._attr('NL80211_ATTR_SPLIT_WIPHY_DUMP', b'')
        replies, error = self.genl.request(self.cmd_num['NL80211_CMD_GET_WIPHY'], split, True)
        if error is not None:
            raise SystemExit('GET_WIPHY dump: %s; nothing sent' % error)
        ch = wiphy_channels([a for _, _, a in replies if self._wiphy_of(a) == wiphy], self.manifest)
        self._seed(ours)
        self._txp_ix, self._txp_ifname, self._txp_iw = _u32(self, 'NL80211_ATTR_IFINDEX', ifindex), ifname, iw
        self.iw_lines = {}
        return wiphy, ch

    def _txp_read(self, tag):
        """GET_INTERFACE of the interface as get_interface_txpower_TAG, and iw's txpower line beside it."""
        fx = self.fixture('get_interface_txpower_' + tag, 'NL80211_CMD_GET_INTERFACE', self._txp_ix)
        if self.iw_lines is not None:
            got = self._txp_iw(self._txp_ifname)
            if got is None:
                self.iw_lines = None  # no iw on this machine
            else:
                m = IW_TXPOWER.search(got[1] or '') if got[0] == 0 else None
                self.iw_lines[tag] = {'rc': got[0], 'txpower': m.group(1) if m else None}
        return fx

    def _txp_send(self, tag, kind, mbm):
        """What iface.set_txpower sends: SET_WIPHY with the interface's index, the setting and, unless automatic,
        the level; as set_wiphy_txpower_TAG."""
        attrs = self._txp_ix + _u32(self, 'NL80211_ATTR_WIPHY_TX_POWER_SETTING',
                                    self.manifest.value('nl80211_tx_power_setting', 'NL80211_TX_POWER_' + kind))
        if mbm is not None:
            attrs += self._attr('NL80211_ATTR_WIPHY_TX_POWER_LEVEL', struct.pack('=i', mbm))
        return self.fixture('set_wiphy_txpower_' + tag, 'NL80211_CMD_SET_WIPHY', attrs)

    def _txp_before(self, tag):
        before = self._txp_read(tag)
        if before['error'] is not None or len(before['replies']) != 1:
            raise SystemExit('get_interface_txpower_%s: %s; nothing sent' % (
                tag, before['error'] or '%d replies' % len(before['replies'])))
        return before

    def _txp_run(self, steps, fixtures, restore_tag, stop=lambda: False):
        """Send STEPS [(tag, setting, mBm)], each read back, until STOP() says to stop before one (True: stopped);
        then automatic as RESTORE_TAG and its read-back. Automatic goes out on every path: a run that stops in the
        middle (a read that fails, an interrupt) still puts it back and says whether it did."""
        stopped = False
        self.restored = None
        try:
            for tag, kind, mbm in steps:
                if stop():
                    stopped = True
                    break
                fixtures.append(self._txp_send(tag, kind, mbm))
                fixtures.append(self._txp_read(tag))
        except BaseException as e:
            try:
                self.restored = self._txp_send(restore_tag, 'AUTOMATIC', None)['error'] is None and not stop()
            except BaseException:
                self.restored = False
            raise SystemExit('%s; automatic put back: %s' % (str(e) or type(e).__name__,
                                                           'yes' if self.restored else 'NO'))
        restore = self._txp_send(restore_tag, 'AUTOMATIC', None)
        fixtures += [restore, self._txp_read(restore_tag)]
        return stopped, restore

    def _txp_report(self, fixtures, before, restore, prefix, **extra):
        """self.txp (the report main prints) and self.restored: automatic taken and, when both reads carry a
        level, the power in force as before."""
        p0, p1 = self._txp_level(before), self._txp_level(fixtures[-1])
        if p0 is not None and p1 is not None:
            compared = 'before %d mBm, after the restore %d mBm: compared, %s' % (
                p0, p1, 'the same' if p0 == p1 else 'DIFFERENT')
        else:
            compared = 'not compared: the driver reports no level %s' % (
                'before and after the restore' if p0 is None and p1 is None else
                'before the run' if p0 is None else 'after the restore')
        self.txp = dict(extra, sets=[(f['fixture'][len(prefix):], f['error']) for f in fixtures
                                     if f['fixture'].startswith(prefix) and f is not restore],
                        restore=restore['error'], compared=compared)
        self.restored = restore['error'] is None and (p0 is None or p1 is None or p0 == p1)

    def txpower(self, ifname, iw):
        """The TX power exchanges of iface.set_txpower on IFNAME, which stays down throughout (the sixth form):
        GET_INTERFACE before; SET_WIPHY automatic, limited and fixed at the lowest maximum of the wiphy's enabled
        channels less TXP_BELOW_MAX_MBM (GET_WIPHY, read live), then the levels TXP_OUT_OF_RANGE, each followed by
        GET_INTERFACE and IW's txpower line; then automatic again and GET_INTERFACE. Refuses with nothing sent: not
        root, a module without rtw_api (its request has no automatic to go back to), IFNAME up or not this driver's,
        or no enabled channel with a maximum. A driver that refuses the first automatic gets nothing else. An
        interface found up before a request stops the run; automatic is put back on every path. self.txp: the
        report; self.restored: automatic taken, IFNAME still down, and the power in force as before when both
        reads carry one."""
        wiphy, ch = self._txp_start(ifname, iw, up=False)
        tops = [ch['max'][f] for fs in ch['freqs'].values() for f, off in fs if not off and f in ch['max']]
        if not tops:
            raise SystemExit('wiphy %d reports no maximum TX power for an enabled channel; nothing sent' % wiphy)
        level = min(tops) - TXP_BELOW_MAX_MBM
        before = self._txp_before('before')
        fixtures = [before]
        fx = self._txp_send('automatic', 'AUTOMATIC', None)
        fixtures.append(fx)
        if fx['error'] is not None:
            raise SystemExit('the driver refuses automatic (%s), so a power it took could not be put back; nothing '
                             'else sent' % fx['error']['errno_name'])
        fixtures.append(self._txp_read('automatic'))
        stopped, restore = self._txp_run(
            [('limited', 'LIMITED', level), ('fixed', 'FIXED', level)] + [(t, 'FIXED', v) for t, v in TXP_OUT_OF_RANGE],
            fixtures, 'restore', stop=lambda: self._up(ifname))
        stayed_down = not stopped and not self._up(ifname)
        self._txp_report(fixtures, before, restore, 'set_wiphy_txpower_', stayed_down=stayed_down)
        self.restored = self.restored and stayed_down
        return fixtures

    def txpower_up(self, ifname, iw, level):
        """The read-back of iface.set_txpower on IFNAME, which is up, not associated and has nothing queued (the
        lab's part; the seventh form): GET_INTERFACE before; SET_WIPHY fixed at LEVEL mBm (the caller's: the driver
        takes it per transmit path), its GET_INTERFACE; automatic and its GET_INTERFACE, with IW's txpower line after
        each read. Refuses with nothing set: not root, no rtw_api, IFNAME down or not this driver's, on no channel,
        on one without a maximum, or LEVEL above that maximum (its GET_INTERFACE frequency and the wiphy's
        GET_WIPHY, read live). self.restored: automatic taken and the power in force as before when both reads carry
        one; main exits 4 otherwise (the lab then takes IFNAME down). self.txp_level: LEVEL, once it is to be set."""
        wiphy, ch = self._txp_start(ifname, iw, up=True)
        before = self._txp_before('up_before')
        got = dict(attrs_of(bytes.fromhex(before['replies'][0]['attrs'])))
        f = got.get(self.attr_num['NL80211_ATTR_WIPHY_FREQ'])
        if f is None:
            raise SystemExit('%s is on no channel (no WIPHY_FREQ in its GET_INTERFACE); nothing sent' % ifname)
        freq = struct.unpack('=I', f[:4])[0]
        on = set(m for fs in ch['freqs'].values() for m, off in fs if not off)
        if freq not in on or freq not in ch['max']:
            raise SystemExit('wiphy %d reports no maximum TX power for %d MHz, the channel %s is on, as an enabled '
                             'channel; nothing sent' % (wiphy, freq, ifname))
        if level > ch['max'][freq]:
            raise SystemExit('--level %d mBm is above %d mBm, the maximum wiphy %d reports for %d MHz, the channel %s '
                             'is on; nothing set' % (level, ch['max'][freq], wiphy, freq, ifname))
        self.txp_level = level
        fixtures = [before]
        _, restore = self._txp_run([('up_fixed', 'FIXED', level)], fixtures, 'up_restore')
        self._txp_report(fixtures, before, restore, 'set_wiphy_txpower_',
                         readback='after fixed %d mBm (%d MHz, maximum %d mBm): %s' % (
                             level, freq, ch['max'][freq], '%d mBm' % self._txp_level(fixtures[2])
                             if self._txp_level(fixtures[2]) is not None else 'none'))
        return fixtures

    def provenance(self):
        """Which module build a recording came from: the module's srcversion and rtw_api, and the kernel; with
        --txpower-up, the level it set."""
        p = {'fixture': 'provenance', 'source': 'recorded', 'kernel': self.kernel,
             'srcversion': self.ctx.read(SYS_MOD + '/srcversion'),
             'rtw_api': self.ctx.read(SYS_MOD + '/parameters/rtw_api')}
        if getattr(self, 'txp_level', None) is not None:
            p['txpower_up_level_mbm'] = self.txp_level
        return p

    def _param(self, name):
        """A module parameter's value for the snapshot: None when it cannot be read (a write-only parameter); an
        address becomes its scrubber pseudonym (rtw_initmac is the adapter's: the netlink fixtures' 02:..:01); a
        country code becomes ZZ (a code ISO 3166 leaves to users, no country)."""
        try:
            v = self.ctx.fs.read('/' + SYS_MOD + '/parameters/' + name)
        except OSError:
            return None
        if v is None:
            return None
        v = v.strip()
        if MAC_TEXT.match(v):
            return ':'.join('%02x' % b for b in self.scrubber._mac(bytes.fromhex(re.sub('[:-]', '', v))))
        if COUNTRY_TEXT.match(v) or (name == 'rtw_country_code' and v):
            return 'ZZ'
        return v

    def files(self, ifname):
        """What the SDK reads from the kernel's files about the module and the adapter, for the fake's world: the
        module's name, version and srcversion, its parameters' values (scrubbed), the adapter's USB ids and speed
        (USB_ATTRS of the USB device above the wiphy's interface, nothing else of it: never its serial or bus
        path), and the kernel release. No host name, boot id or uid is read. REGION_PARAMS are dropped, and counted
        as the scrubber's drops are."""
        phy = os.path.basename(self.ctx.realpath('sys/class/net/%s/phy80211' % ifname) or '')
        if not phy:
            raise SystemExit('%s has no wiphy (no phy80211 in sysfs)' % ifname)
        params = {}
        for n in self.ctx.listdir(SYS_MOD + '/parameters'):
            if n in REGION_PARAMS:
                self.scrubber._drop('parameters', n)
            else:
                params[n] = self._param(n)
        return {
            'fixture': 'sysfs_files', 'source': 'recorded', 'kernel': self.kernel,
            'module': {'name': MODULE, 'version': self.ctx.read(SYS_MOD + '/version'),
                       'srcversion': self.ctx.read(SYS_MOD + '/srcversion')},
            'parameters': params,
            'usb': dict((a, self.ctx.read('sys/class/ieee80211/%s/device/../%s' % (phy, a))) for a in USB_ATTRS),
            'osrelease': self.ctx.read('proc/sys/kernel/osrelease'),
        }

    def golden(self, fixtures, ifname):
        by = dict((fx['fixture'], fx) for fx in fixtures)
        params = self.ctx.listdir(SYS_MOD + '/parameters')
        names, values = self.ethtool(ifname)
        # the values of the same read as the names (one session), for the fake's ethtool, as they may leave the
        # machine: the plan's ID leaves with its name (_drop_plan_id), the plan's country row never names the
        # machine's country; the golden below keeps every name
        chplan, country = self.plan_rows
        kept = [(n, self._country_row(v) if n == country else v) for n, v in zip(names, values) if n != chplan]
        if chplan in names:
            self._drop_plan_id()
        self.ethtool_values = {'fixture': 'ethtool_stats', 'source': 'recorded', 'kernel': self.kernel,
                               'names': [n for n, _ in kept], 'values': [v for _, v in kept]}
        return {
            'golden': 'default build surface', 'source': 'recorded', 'kernel': self.kernel,
            'recorded_from': {'srcversion': self.ctx.read(SYS_MOD + '/srcversion'),
                              'rtw_api': self.ctx.read(SYS_MOD + '/parameters/rtw_api')},
            'nl80211': {'get_wiphy_split': by['get_wiphy_split']['replies'],
                        'get_protocol_features': by['get_protocol_features']['replies']},
            'ethtool_stats': names,
            'params': params,
            'dropped': dict(sorted(self.scrubber.dropped.items())),
        }


def _subdir(d, top, parts):
    """An fd of the directory PARTS below the one open at D (whose path is TOP), each made when missing and opened
    without following a link; one that is a link or not a directory stops the write (SystemExit). D is closed."""
    for i, p in enumerate(parts):
        try:
            try:
                os.mkdir(p, dir_fd=d)
            except FileExistsError:
                pass
            n = os.open(p, os.O_RDONLY | os.O_DIRECTORY | os.O_NOFOLLOW | os.O_CLOEXEC, dir_fd=d)
        except OSError as e:
            os.close(d)
            raise SystemExit('%s is not a directory of its own (%s, a link?): nothing written there' % (
                os.path.join(top, *parts[:i + 1]), e.strerror))
        os.close(d)
        d = n
    return d


def _named(path):
    """PATH without its trailing '/' and '/.' parts, in one pass from its end ('/' and '/.' stay '/', '' stays '').
    A pattern of nested repeats did this, exponential in a run of slashes."""
    i = len(path)
    while i and (path[i - 1] == '/' or (path[i - 1] == '.' and i > 1 and path[i - 2] == '/')):
        i -= 1
    return path[:i] or path[:1]


def _open_out(path):
    """An fd of the directory PATH (--out), made when missing (with the directories above it) and opened without
    following a link at its own name, with trailing slashes or '/.' or without: whoever owns the directory that holds
    it may have planted one there, to a directory or to nothing, and a link there stops the run (SystemExit) with
    nothing written. A PATH ending in '..' is refused as named (O_NOFOLLOW never applies to '..', so a link at the
    component before it would take it anywhere). The directories above it are taken as named."""
    # trailing '/' and '/.' dropped, since either makes the kernel follow a link at the name before them; '/' and '/.'
    # stay '/'; '' stays '' (refused below), never the root
    name = _named(path)
    if os.path.basename(name) == '..':
        raise SystemExit('%s ends in ..: name the output directory itself; nothing written there' % name)
    try:
        os.makedirs(name, exist_ok=True)
        return os.open(name, os.O_RDONLY | os.O_DIRECTORY | os.O_NOFOLLOW | os.O_CLOEXEC)
    except OSError as e:
        raise SystemExit('%s is not a directory of its own (%s, a link?): nothing written there' % (name, e.strerror))


def write_json(top, rel, obj, name=None):
    """TOP/REL holds OBJ as JSON, whole or not at all, readable by its owner only (0600). The recorder runs as root in a
    directory it may not own. TOP is the directory the user named (--out, or the golden's): a path, taken as named,
    or the fd of that directory opened once (NAME is its path, for messages; the fd stays the caller's), so a link
    planted at its name between two writes is never taken; below it nothing planted redirects a write: each directory of REL is made when missing and opened without following a
    link (a link or a file there stops the write), the temporary file is a new one in it (O_CREAT|O_EXCL|O_NOFOLLOW,
    never a name planted there), and os.replace puts it at its name without following a link there either: every
    step is relative to the directory opened, so a link swapped in after the check is never taken."""
    text = json.dumps(obj, indent=1, sort_keys=True) + '\n'
    parts = rel.split('/')
    base = parts.pop()
    if isinstance(top, int):
        top, d = name or '.', os.dup(top)
    else:
        top, d = top or '.', os.open(top or '.', os.O_RDONLY | os.O_DIRECTORY | os.O_CLOEXEC)
    d = _subdir(d, top, parts)
    try:
        for _ in range(100):
            tmp = '.%s.%s.tmp' % (base, os.urandom(6).hex())
            try:
                fd = os.open(tmp, os.O_WRONLY | os.O_CREAT | os.O_EXCL | os.O_NOFOLLOW | os.O_CLOEXEC, 0o600, dir_fd=d)
                break
            except FileExistsError:
                continue
        else:
            raise FileExistsError(_errno.EEXIST, 'no free temporary name', os.path.join(top, rel))
        try:
            with os.fdopen(fd, 'w', encoding='utf-8') as f:
                f.write(text)
            os.replace(tmp, base, src_dir_fd=d, dst_dir_fd=d)
        except BaseException:
            os.unlink(tmp, dir_fd=d)
            raise
    finally:
        os.close(d)


def iw_info(ifname):
    """(rc, stdout) of `iw dev IFNAME info`, or None when iw is not installed: a second reader of the interface's
    GET_INTERFACE, of which --txpower keeps only the txpower line."""
    path = shutil.which('iw')
    if path is None:
        return None
    try:
        p = subprocess.run([path, 'dev', ifname, 'info'], stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=10)
    except subprocess.TimeoutExpired:
        return 124, ''
    return p.returncode, p.stdout.decode('ascii', 'replace')


def main(argv=None, genl=None, fs=None, ethtool=None, stdout=None, euid=None, rtnl=None, capture=None, sleep=None,
         clock=None, iw=None):
    ap = argparse.ArgumentParser(prog='python -m rtl8814au.conformance.record', description=__doc__.split('\n')[0])
    ap.add_argument('--out', required=True, help='directory for the fixtures (created)')
    ap.add_argument('--golden', help='file for the golden (e.g. default-armhf-6.1.json)')
    ap.add_argument('--ifname', help="the adapter's interface for the ethtool names (default: found in sysfs)")
    mode = ap.add_mutually_exclusive_group()
    mode.add_argument('--refusals', choices=sorted(REFUSALS),
                      help='instead of the reads: record the requests the kernel must refuse around IFNAME (station '
                           'and monitor: IFNAME already of that type; width: a monitor; vif: its monitor vif present; '
                           'unprivileged: run as a user); changes nothing, or exits non-zero')
    mode.add_argument('--snapshot', metavar='NAME',
                      help='instead of the reads: record the GET_INTERFACE dump and IFNAME\'s own GET_INTERFACE as '
                           'they are now, as get_interface_NAME and get_interface_ifindex_NAME')
    mode.add_argument('--frames', type=int, metavar='N',
                      help='instead of the reads: up to N frames heard on IFNAME (a monitor), cut to radiotap and the '
                           '802.11 header with every address replaced, as frames/monitor_sample.json')
    mode.add_argument('--regulatory', metavar='COUNTRY',
                      help='instead of the reads: CHANGE THE MACHINE\'S REGULATORY DOMAIN to COUNTRY, repeat it, to 00, '
                           'and put the domain found back, recording GET_REG, the wiphy, the plan rows around each '
                           '(as regulatory/*.json); only on a box whose own network does not depend on the domain')
    mode.add_argument('--txpower', action='store_true',
                      help='instead of the reads: SET THE ADAPTER\'S TX POWER on IFNAME, which must be and stay down: '
                           'automatic, limited and fixed below every channel\'s maximum, two levels the driver must '
                           'refuse, and automatic again, with GET_INTERFACE after each (as txpower/*.json); exits 4 '
                           'unless automatic is back, IFNAME stayed down and the power in force is as before')
    mode.add_argument('--txpower-up', action='store_true',
                      help='instead of the reads: SET THE ADAPTER\'S TX POWER on IFNAME, which must be up, not '
                           'associated and with nothing queued: fixed at --level, read back, and automatic again, read '
                           'back (as txpower_up/*.json); exits 4 unless automatic is back and the power in force is as '
                           'before (then take IFNAME down)')
    ap.add_argument('--level', type=int, metavar='MBM',
                    help='--txpower-up only, and required there: the fixed level in mBm, which the driver takes per '
                         'transmit path (a channel\'s maximum is the total); refused when above the maximum of the '
                         'channel IFNAME is on')
    ap.add_argument('--rounds', type=int, metavar='N',
                    help='--regulatory only: N rounds (1 to %d, default 1); each round after the first sends the '
                         'country and 00 hints again for their latency (reg_latency.json) only' % MAX_ROUNDS)
    ap.add_argument('--wait-ms', type=int, default=5000, help='how long --frames listens at most (default 5000)')
    a = ap.parse_args(argv)
    if a.txpower_up != (a.level is not None):
        ap.error('--txpower-up needs --level MBM, and --level goes only with --txpower-up')
    if a.rounds is not None and (not a.regulatory or not 1 <= a.rounds <= MAX_ROUNDS):
        ap.error('--rounds goes only with --regulatory and takes 1 to %d' % MAX_ROUNDS)
    txk = 'txpower' if a.txpower else 'txpower_up' if a.txpower_up else None
    if (a.refusals or a.snapshot or a.frames or a.regulatory or txk) and (not a.ifname or a.golden):
        ap.error('--refusals, --snapshot, --frames, --regulatory, --txpower and --txpower-up need --ifname and take '
                 'no --golden')
    if a.frames is not None and not 1 <= a.frames <= 1000:
        ap.error('--frames takes 1 to 1000')
    out = stdout or sys.stdout
    if genl is None:
        from .linux import Genl
        genl = Genl()
    if ethtool is None and (a.golden or a.regulatory):
        from .linux import ethtool_stats as ethtool
    if rtnl is None and a.refusals in RTNL_REFUSALS:
        rtnl = linux.Rtnl()
    r = Recorder(genl, fs or RealFS('/'), ethtool=ethtool, euid=euid, rtnl=rtnl)
    if a.refusals:
        fixtures = r.refusals(a.refusals, a.ifname)
    elif a.snapshot:
        fixtures = r.snapshot(a.snapshot, a.ifname)
    elif a.regulatory:
        try:
            fixtures = r.regulatory(a.regulatory, a.ifname, sleep=sleep or time.sleep, clock=clock or time.monotonic,
                                    rounds=a.rounds or 1)
        except SystemExit as e:
            if getattr(r, 'restored', None) is not False:
                raise
            out.write('%s\nTHE DOMAIN FOUND WAS NOT PUT BACK: set it by hand\n' % e.code)
            return 4
    elif txk:
        try:
            fixtures = r.txpower(a.ifname, iw or iw_info) if a.txpower else \
                r.txpower_up(a.ifname, iw or iw_info, a.level)
        except SystemExit as e:
            if getattr(r, 'restored', None) is not False:
                raise
            out.write('%s\n%s\n' % (e.code, NOT_RESTORED[txk] % a.ifname))
            return 4
    elif a.frames:
        fixtures = r.frames(a.ifname, a.frames, a.wait_ms, capture=capture)
        out.write('frames: %d kept; dropped at capture: %s\n' % (len(fixtures[0]['frames']), ', '.join(
            '%s x%d' % kv for kv in sorted(r.frames_dropped.items())) or 'nothing'))
    else:
        fixtures = r.record(a.ifname or adapter_ifname(r.ctx))
    # OUT as the user named it, opened once: a link at its own name stops the write with nothing written, and every
    # fixture goes below the directory opened then (through write_json), none through a link planted at its name
    # later
    od = _open_out(a.out)
    try:
        for fx in fixtures:
            # an rtnetlink fixture (its request has a message type, not a command) goes to rtnetlink/ under OUT, the
            # frames to frames/
            d = 'regulatory/' if a.regulatory else \
                txk + '/' if txk else \
                '' if 'request' in fx and 'cmd' in fx['request'] else \
                'frames/' if 'frames' in fx else 'rtnetlink/'
            write_json(od, d + fx['fixture'] + '.json', fx, a.out)
        if a.regulatory or txk:
            # which module build recorded the fixtures beside it
            write_json(od, ('regulatory' if a.regulatory else txk) + '/provenance.json', r.provenance(), a.out)
        if txk:
            # iw's txpower line after each read, or null when iw is not installed
            write_json(od, txk + '/iw_txpower.json', {'fixture': 'iw_txpower', 'source': 'recorded',
                                                      'kernel': r.kernel, 'lines': r.iw_lines}, a.out)
            t = r.txp
            out.write('set: %s; restore (automatic): %s\n' % (
                ', '.join('%s %s' % (tag, err['errno_name'] if err else 'ok') for tag, err in t['sets']),
                t['restore']['errno_name'] if t['restore'] else 'ok'))
            if 'readback' in t:
                out.write('read back %s\n' % t['readback'])
            out.write('power in force: %s\n' % t['compared'])
            if 'stayed_down' in t:
                out.write('%s stayed down: %s\n' % (a.ifname, 'yes' if t['stayed_down'] else 'NO'))
        if a.golden:
            ifname = a.ifname or adapter_ifname(r.ctx)
            if not ifname:
                raise SystemExit('no interface of an 8814au adapter for the ethtool names (--ifname)')
            # the snapshot first: the golden counts what it dropped
            files = r.files(ifname)
            write_json(os.path.dirname(a.golden), os.path.basename(a.golden), r.golden(fixtures, ifname))
            for sub, fx in (('ethtool', r.ethtool_values), ('files', files)):
                write_json(od, '%s/%s.json' % (sub, fx['fixture']), fx, a.out)
        if a.regulatory:
            # each hint's latency, times only (the domain found is named nowhere)
            write_json(od, 'regulatory/reg_latency.json', {
                'fixture': 'reg_latency', 'source': 'recorded', 'kernel': r.kernel,
                'poll_ms': LAT_POLL_S * 1000.0, 'in_force_window_ms': REG_WAIT_S * 1000.0,
                'rows_window_ms': LAT_ROWS_WINDOW_S * 1000.0, 'hints': r.latency}, a.out)

            def ms(v):
                return '-' if v is None else '%.1f' % v
            out.write('hint latency (ms, in force / plan rows moved): %s\n' % ', '.join(
                '%s %s/%s' % (h['step'], ms(h['in_force_ms']), ms(h['rows_moved_ms'])) for h in r.latency))
            out.write('hints in force: %s; the domain found put back: %s\n' % (
                ', '.join('%s %s' % (t, 'yes' if ok else 'NO') for t, ok in r.hints), 'yes' if r.restored else 'NO'))
        out.write('recorded %d fixtures%s; dropped at capture: %s\n' % (
            len(fixtures), ' and the golden' if a.golden else '',
            ', '.join('%s x%d' % kv for kv in sorted(r.scrubber.dropped.items())) or 'nothing'))
        if a.regulatory and not r.restored:
            out.write('THE DOMAIN FOUND WAS NOT PUT BACK: set it by hand\n')
            return 4
        if txk and not r.restored:
            out.write(NOT_RESTORED[txk] % a.ifname + '\n')
            return 4
        return 0
    finally:
        os.close(od)


if __name__ == '__main__':
    sys.exit(main())
