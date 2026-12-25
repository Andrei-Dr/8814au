# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""A fake transport: the op tests' kernel, answering nl80211 from recordings: recorded, never invented.

World: this driver's wiphy as recorded on a real adapter with its interface wlan0 (their ids are the
recordings' own), optionally its monitor vif, another driver's wiphy (phy1, wlan9), and an Ethernet (eth0) that
nl80211 does not report (only /sys/class/net has it). An nl80211 call a
recording covers answers with the recorded replies, decoded by the SDK's codec (tests/recorded.py): the split
wiphy dump, each interface's message as recorded in the state it is in (wlan0 a monitor on 2437 MHz, wlan0 a
station, the monitor vif present), the protocol features, the refusals of a second vif and of an unprivileged
write. Whatever no recording covers is modeled, and every modeled answer names its entry in tests/owed.json, which
says what to
record; an answer that is neither recorded nor listed there fails the test. Writes change the world, so
idempotency and `previous` can be tested; every write is recorded in `sent`. The packet socket
(monitor.sample, monitor.capture) is the real capture engine over the engine tests' kernel ring, on which
nothing is heard (packet_ring); a capture writes its file for real and that file holds its header and no
frames.
"""
import copy
import errno
import json
import os
import struct
import sys
import tempfile
import time as _time

import recorded
from rtl8814au import _nl80211
from rtl8814au import pcap as _pcap
from rtl8814au import transport_linux
import wpamodel
from rtl8814au._capture import backend as _backend
from rtl8814au._capture import session as _session
from rtl8814au.errors import CaptureError
from rtl8814au.manifest import load
from rtl8814au.transport import Transport, TransportError

# the kernel's half of a TPACKET_V3 ring, as the capture engine's own tests play it (tests/capture/fakekernel.py)
sys.path.append(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'capture'))
from fakekernel import FakeKernel  # noqa: E402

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


def _recorded_ids():
    """(wiphy index, phy name, ifindex) of the recorded adapter, read from its recordings (the split wiphy dump and
    the interface dump), never typed."""
    w = _recorded(SPLIT)[0]['attrs']
    i, = [m['attrs'] for m in _recorded(IFACE_DUMP)]
    if i['NL80211_ATTR_WIPHY'] != w['NL80211_ATTR_WIPHY']:
        raise ValueError('the interface dump names wiphy %s, the wiphy dump %s' % (i['NL80211_ATTR_WIPHY'],
                                                                                   w['NL80211_ATTR_WIPHY']))
    return w['NL80211_ATTR_WIPHY'], w['NL80211_ATTR_WIPHY_NAME'], i['NL80211_ATTR_IFINDEX']


WIPHY, PHY, IFINDEX = _recorded_ids()  # the recorded adapter
PHYDIR = '/sys/class/ieee80211/' + PHY


def _recorded_iface():
    """The state of the recorded interface, in the world's terms."""
    a, = [m['attrs'] for m in _recorded(IFACE_DUMP)]
    return {'ifindex': a['NL80211_ATTR_IFINDEX'], 'wiphy': a['NL80211_ATTR_WIPHY'], 'iftype': a['NL80211_ATTR_IFTYPE'],
            'mac': a['NL80211_ATTR_MAC'], 'up': True, 'freq': a['NL80211_ATTR_WIPHY_FREQ'],
            'width': a['NL80211_ATTR_CHANNEL_WIDTH'], 'center_freq1': a['NL80211_ATTR_CENTER_FREQ1'],
            'fcsfail': False}


def _state_msgs(state):
    """{ifindex: attrs} of the interface dump recorded in STATE, a directory of the fixtures named for the state the
    recorder found the adapter in."""
    r = recorded.Recordings(_M, directory=os.path.join(recorded.FIXTURES, state))
    return dict((m['attrs']['NL80211_ATTR_IFINDEX'], m['attrs']) for m in r.replay(r.find(*IFACE_DUMP)))


# the recorded interface messages by role (tests/test_recorded.py holds the states to these roles): the adapter's
# interface a station (station_up; station_down is recorded alike, nl80211 carries no link state) and its monitor
# vif (with_vif; vif_down is recorded alike but for the vif's ids and the generation)
_STATION, = _state_msgs('station_up').values()
_VIF, = [a for i, a in _state_msgs('with_vif').items() if i != IFINDEX]


def recorded_vif():
    """The recorded monitor vif, in the world's terms (down: the recorder found it so)."""
    a = _VIF
    return {'ifindex': a['NL80211_ATTR_IFINDEX'], 'wiphy': a['NL80211_ATTR_WIPHY'], 'iftype': a['NL80211_ATTR_IFTYPE'],
            'mac': a['NL80211_ATTR_MAC'], 'up': False, 'freq': a.get('NL80211_ATTR_WIPHY_FREQ'),
            'width': a.get('NL80211_ATTR_CHANNEL_WIDTH'), 'center_freq1': a.get('NL80211_ATTR_CENTER_FREQ1'),
            'fcsfail': False, 'vif': True}


def _recorded_error(name):
    """Raise the kernel's error that the fixture NAME recorded."""
    fx, = [f for f in REC.by_request.values() if f['fixture'] == name]
    REC.replay(fx)
    raise AssertionError('fake: %s records no error' % name)


# the TX power level of the recorded interface reply (mBm); None: the driver reported none when it was recorded
RECORDED_POWER = _recorded(IFACE_DUMP)[0]['attrs'].get('NL80211_ATTR_WIPHY_TX_POWER_LEVEL')
# a model parameter, not a fact of any adapter: the base TX power of a modeled driver that knows one, for the tests
# that need a power in force (world(base_mbm=...); owed: base_tx_power, which a recording of an interface reply
# carrying its power level replaces). Any power the modeled chip's steps can express does; the tests read it here
MODELED_BASE_MBM = 1800
# the power save state cfg80211 keeps for an interface that is up (owed: power_save): cfg80211 starts it from
# WIPHY_FLAG_PS_ON_BY_DEFAULT, which the driver clears unless rtw_power_mgnt asks for power save (it does not by
# default, and never in a build without power save), and hands it to the driver at interface up, which records it
# (cfg80211_rtw_set_power_mgmt answers 0 in every build). A test that needs the other sets ifaces[n]['ps']
DEFAULT_PS = False
PS_STATE = {False: _M.value('nl80211_ps_state', 'NL80211_PS_DISABLED'),
            True: _M.value('nl80211_ps_state', 'NL80211_PS_ENABLED')}
# the wiphy parameters (owed: wiphy_params): what this driver's cfg80211_rtw_set_wiphy_params takes
# (rtw_wiphy_params_check, include/rtw_wiphy_params.h): retry limits 1-63 (RTW_RETRY_LIMIT_MAX), an RTS threshold up
# to 65535 or off, a fragmentation threshold only at MAX_FRAG_THRESHOLD (include/ieee80211.h) or off, no coverage
# class. Facts of the driver this fake models, never of the SDK, which sends the request and lets the driver answer
DRIVER_RETRY_MAX = 63
DRIVER_RTS_MAX = 0xffff
DRIVER_FRAG_MAX = 2346
WIPHY_PARAMS = ('NL80211_ATTR_WIPHY_RETRY_SHORT', 'NL80211_ATTR_WIPHY_RETRY_LONG', 'NL80211_ATTR_WIPHY_RTS_THRESHOLD',
                'NL80211_ATTR_WIPHY_FRAG_THRESHOLD')
THRESH_OFF = 0xffffffff
# the bands' rates (owed: band_rates; the recording predates the map's typing of NL80211_BAND_ATTR_RATES and
# _HT_MCS_SET): this driver's tables (rtw_2g_rates, rtw_5g_rates in 100 kbps; a 3-stream HT RX mask, MCS 0-23; VHT
# MCS 0-9 on 3 streams in the 5 GHz band's TX map), a model of what a recording of the adapter would carry
MODELED_BAND_RATES = {
    0: {'rates': [10, 20, 55, 110, 60, 90, 120, 180, 240, 360, 480, 540], 'ht': 24, 'vht_tx_map': None},
    1: {'rates': [60, 90, 120, 180, 240, 360, 480, 540], 'ht': 24, 'vht_tx_map': 0xffea},
}


def with_band_rates(w):
    """W whose wiphy dump carries each band's rates (owed: band_rates)."""
    w['wiphys'][WIPHY]['band_rates'] = copy.deepcopy(MODELED_BAND_RATES)
    return w


# the management frame types each interface type may send (owed: mgmt_frame_types; the recording predates the
# map's typing of NL80211_ATTR_TX_FRAME_TYPES): this driver's rtw_cfg80211_default_mgmt_stypes (tx 0xffff for an
# IBSS, a station, an AP and its VLANs, a P2P client and GO; the default build has no mesh and no dedicated P2P
# device), as nl80211_send_mgmt_stypes lists them: (subtype << 4) | IEEE80211_FTYPE_MGMT, one nest per type
MGMT_SENDERS = ('adhoc', 'station', 'ap', 'ap_vlan', 'p2p_client', 'p2p_go')
MODELED_TX_FRAME_TYPES = dict((IFTYPE[n], [s << 4 for s in range(16)] if n in MGMT_SENDERS else [])
                              for n in IFTYPE if n != 'max')  # NL80211_IFTYPE_MAX names the last type again


def with_frame_types(w, offchannel=False, tx=None):
    """W whose wiphy dump carries its TX frame types (owed: mgmt_frame_types): this driver's (MODELED_TX_FRAME_TYPES),
    or TX ({iftype name: [frame type, ...]}) in place of the named types'; OFFCHANNEL models a wiphy with
    WIPHY_FLAG_OFFCHAN_TX (NL80211_ATTR_OFFCHANNEL_TX_OK), which this driver does not set."""
    types = copy.deepcopy(MODELED_TX_FRAME_TYPES)
    types.update((IFTYPE[n], list(v)) for n, v in (tx or {}).items())
    w['wiphys'][WIPHY]['frame_types'] = {'tx': types, 'offchannel': offchannel}
    return w


def _vht_mask(tx_map):
    """The MCS bitmaps per stream a VHT TX MCS map allows (vht_build_mcs_mask, net/wireless/nl80211.c)."""
    return [{0: 0xff, 1: 0x1ff, 2: 0x3ff}.get((tx_map >> (2 * n)) & 3, 0) if tx_map is not None else 0
            for n in range(8)]


def world(rtw_api=_M.rtw_api, with_vif=False, caps=('CAP_NET_ADMIN', 'CAP_NET_RAW'), fcsfail_gauges=None,
          iftype='monitor', base_mbm=None):
    """The recorded adapter; iftype='station' makes wlan0 a station (recorded: station_up, no channel); base_mbm
    models a driver that knows a base TX power (owed: base_tx_power) where the recording has none."""
    if base_mbm is not None and RECORDED_POWER is not None:
        raise AssertionError('fake: the recorded interface reply carries a TX power level, so no base power is '
                             'modeled: drop base_mbm and the owed entry base_tx_power')
    w = {
        'caps': set(caps),
        'files': {
            SYS_MODULE + '/version': 'v5.8.5.1_35583.20191029\n',
            SYS_MODULE + '/srcversion': '0123456789ABCDEF0123456\n',
            '/proc/sys/kernel/osrelease': '6.1.21+\n',
            '/proc/sys/kernel/random/boot_id': '00000000-0000-4000-8000-000000000000\n',
            PHYDIR + '/device/driver/module': SYS_MODULE,
            PHYDIR + '/device/driver': '/sys/bus/usb/drivers/rtl8814au',
            '/sys/class/ieee80211/phy1/device/driver/module': '/sys/module/other',
            '/sys/class/ieee80211/phy1/device/driver': '/sys/bus/usb/drivers/other',
            PHYDIR + '/device/../idVendor': '0bda\n',
            PHYDIR + '/device/../idProduct': '8813\n',
            PHYDIR + '/device/../bcdDevice': '0000\n',
            PHYDIR + '/device/../speed': '5000\n',
            PHYDIR + '/device/../busnum': '2\n',
            PHYDIR + '/device/../devnum': '3\n',
            SYS_MODULE + '/parameters/rtw_inject_hold_us': '0\n',
            SYS_MODULE + '/parameters/rtw_led_ctrl': '1\n',
            SYS_MODULE + '/parameters/rtw_drv_log_level': '1\n',
            SYS_MODULE + '/parameters/rtw_unknown_one': 'x\n',
            # the host's Ethernet: a network interface nl80211 does not report
            '/sys/class/net/eth0/ifindex': '2\n',
        },
        # this driver's wiphy is the recording; `edits` (wiphy_variant) change what a test needs changed
        'wiphys': {
            WIPHY: {'name': PHY, 'recorded': True, 'edits': {}},
            1: {'name': 'phy1', 'iftypes': [IFTYPE['station']], 'software_iftypes': [], 'commands': [], 'ciphers': [], 'features': 0},
        },
        'ifaces': {
            'wlan0': _recorded_iface(),
            'wlan9': {'ifindex': 9, 'wiphy': 1, 'iftype': IFTYPE['station'], 'mac': '02:00:00:00:00:09', 'up': True, 'freq': 2437,
                      'width': 0, 'center_freq1': 2437, 'fcsfail': False},
        },
        'ethtool': {'names': ['rx_drop_agg_chain', 'rx_skip_crc_err', 'tx_acked'],
                    'values': [1, 2, 3]},
    }
    w['ifaces']['wlan0']['iftype'] = IFTYPE[iftype]
    if w['ifaces']['wlan0']['iftype'] == _STATION['NL80211_ATTR_IFTYPE']:
        w['ifaces']['wlan0'].update(freq=None, width=None, center_freq1=None)  # a station reports no channel
    w['reg'] = regulatory()
    # the adapter's TX power (owed: set_wiphy_txpower): the driver's request (auto at load) and what the chip
    # makes of it; auto gives the power of the recorded interface reply. A recording without a power level (the
    # driver reported none) is a driver that knows no base power; a test that needs one models it (base_mbm)
    base = RECORDED_POWER if base_mbm is None else base_mbm
    w['wiphys'][WIPHY]['txpower'] = {'request': ('auto', 0), 'auto_mbm': base, 'limit_mbm': None,
                                     'chip_up': True, 'base_known': base is not None,
                                     'modeled_base': base_mbm is not None}
    if rtw_api is not None:
        w['files'][SYS_MODULE + '/parameters/rtw_api'] = rtw_api + '\n'
    if with_vif:
        w['ifaces']['mon0'] = recorded_vif()
    # the daemons an op drives over their control sockets (owed: wpa_ctrl): a wpa_supplicant and a hostapd on wlan0
    w['daemons'] = {wpamodel.SUPPLICANT_SOCKET: wpamodel.Supplicant(),
                    wpamodel.HOSTAPD_SOCKET: wpamodel.Hostapd()}
    if fcsfail_gauges is not None:
        w['ethtool']['names'] += ['mon_fcsfail_if', 'mon_fcsfail_vif']
        w['ethtool']['values'] += list(fcsfail_gauges)
    return w


# SYNTHETIC channel state (owed: channel_regulatory). A recording keeps no channel's flags, maximum power or DFS
# state: they follow the regulatory domain in force, so they name the region the recorder ran in, and
# conformance/scrub.py drops them. These are made up for the tests and match no real domain on purpose: one or
# two channels per case (no_ir; radar with its DFS state; disabled, also inside an 80 MHz block), 10 dBm everywhere
# and 15 dBm on one channel.
SYNTHETIC_MAX_MBM = 1000
SYNTHETIC_CHANNELS = {
    2422: {'flags': ['NO_IR']},
    2484: {'flags': ['DISABLED']},
    5180: {'NL80211_FREQUENCY_ATTR_MAX_TX_POWER': 1500},
    5260: {'flags': ['NO_IR', 'RADAR'], 'NL80211_FREQUENCY_ATTR_DFS_STATE': 0},
    5280: {'flags': ['NO_IR', 'RADAR'], 'NL80211_FREQUENCY_ATTR_DFS_STATE': 0},
    5300: {'flags': ['NO_IR', 'RADAR'], 'NL80211_FREQUENCY_ATTR_DFS_STATE': 0},
    5320: {'flags': ['NO_IR', 'RADAR'], 'NL80211_FREQUENCY_ATTR_DFS_STATE': 0},
    5560: {'flags': ['DISABLED']},
}


def synthetic_channels(w=None):
    """W (default world()) whose recorded adapter's channels carry the SYNTHETIC state above (owed:
    channel_regulatory): every recorded channel gets SYNTHETIC_MAX_MBM unless the table says otherwise, a disabled
    one no power, and the table's flags."""
    w = world() if w is None else w
    state = {}
    for msg in _recorded(SPLIT):
        for band in (msg['attrs'].get('NL80211_ATTR_WIPHY_BANDS') or {}).values():
            for ch in band.get('NL80211_BAND_ATTR_FREQS') or []:
                f = ch['NL80211_FREQUENCY_ATTR_FREQ']
                s = dict(SYNTHETIC_CHANNELS.get(f, {}))
                s.setdefault('flags', [])
                if 'DISABLED' not in s['flags']:
                    s.setdefault('NL80211_FREQUENCY_ATTR_MAX_TX_POWER', SYNTHETIC_MAX_MBM)
                state[f] = s
    w['wiphys'][WIPHY]['chan_state'] = state
    return w


def reg_rule(start_mhz, end_mhz, bw_mhz, gain_dbi, eirp_dbm, flags=0, cac_ms=0):
    """A rule as nl80211_put_regdom() sends it, from REG_RULE()'s arguments (include/net/cfg80211.h: kHz, mBi,
    mBm)."""
    return {'NL80211_ATTR_REG_RULE_FLAGS': flags, 'NL80211_ATTR_FREQ_RANGE_START': start_mhz * 1000,
            'NL80211_ATTR_FREQ_RANGE_END': end_mhz * 1000, 'NL80211_ATTR_FREQ_RANGE_MAX_BW': bw_mhz * 1000,
            'NL80211_ATTR_POWER_RULE_MAX_ANT_GAIN': gain_dbi * 100,
            'NL80211_ATTR_POWER_RULE_MAX_EIRP': eirp_dbm * 100, 'NL80211_ATTR_DFS_CAC_TIME': cac_ms}


# a channel's flag attributes (NL80211_FREQUENCY_ATTR_*), as the map types them
CHANNEL_FLAGS = tuple(n[len('NL80211_FREQUENCY_ATTR_'):] for n, t in _M.map['sets']['nl80211_frequency_attr'].items()
                      if t == 'flag')
# NL80211_RRF_* (NL80211_RRF_PASSIVE_SCAN and NL80211_RRF_NO_IBSS are #defines of NL80211_RRF_NO_IR)
RRF_NO_OFDM, RRF_DFS, RRF_NO_IR, RRF_AUTO_BW = (_M.value('nl80211_reg_rule_flags', 'NL80211_RRF_' + f)
                                              for f in ('NO_OFDM', 'DFS', 'NO_IR', 'AUTO_BW'))


def regulatory():
    """The kernel's regulatory state (owed: get_reg, req_set_reg). In force: the world domain, world_regdom of
    net/wireless/reg.c (v6.1 and v6.12), all eight rules. The wiphy's own: the custom domain this driver registers,
    rtw_regdom_rd of os_dep/linux/wifi_regd.c, which wiphy_apply_custom_regulatory() keeps as wiphy->regd.
    `domains`: what the regulatory database answers for a country (illustrative rules), and for 00 the world
    domain again (a 00 hint restores world_regdom). A user hint is applied by the kernel's work on the
    `apply_after`-th GET_REG after it was queued, or dropped when `ignore`."""
    world = {'NL80211_ATTR_REG_ALPHA2': '00', 'NL80211_ATTR_REG_RULES': [
        reg_rule(2402, 2472, 40, 6, 20), reg_rule(2457, 2482, 20, 6, 20, RRF_NO_IR | RRF_AUTO_BW),
        reg_rule(2474, 2494, 20, 6, 20, RRF_NO_IR | RRF_NO_OFDM),
        reg_rule(5170, 5250, 80, 6, 20, RRF_NO_IR | RRF_AUTO_BW),
        reg_rule(5250, 5330, 80, 6, 20, RRF_NO_IR | RRF_AUTO_BW | RRF_DFS),
        reg_rule(5490, 5730, 160, 6, 20, RRF_NO_IR | RRF_DFS), reg_rule(5735, 5835, 80, 6, 20, RRF_NO_IR),
        reg_rule(57240, 63720, 2160, 0, 0)]}
    return {
        'global': copy.deepcopy(world),
        'wiphy': {WIPHY: {'NL80211_ATTR_REG_ALPHA2': '99', 'NL80211_ATTR_REG_RULES': [
            reg_rule(2402, 2472, 40, 0, 20), reg_rule(2457, 2482, 40, 0, 20, RRF_NO_IR),
            reg_rule(5140, 5860, 40, 0, 30, RRF_NO_IR)]}},
        'domains': {
            '00': world,
            'DE': {'NL80211_ATTR_REG_ALPHA2': 'DE', 'NL80211_ATTR_DFS_REGION': _M.value('nl80211_dfs_regions', 'NL80211_DFS_ETSI'), 'NL80211_ATTR_REG_RULES': [
                reg_rule(2400, 2483, 40, 0, 20), reg_rule(5150, 5250, 80, 0, 23, RRF_AUTO_BW),
                reg_rule(5250, 5350, 80, 0, 20, RRF_DFS | RRF_AUTO_BW), reg_rule(5470, 5725, 160, 0, 26, RRF_DFS)]},
            'US': {'NL80211_ATTR_REG_ALPHA2': 'US', 'NL80211_ATTR_DFS_REGION': _M.value('nl80211_dfs_regions', 'NL80211_DFS_FCC'), 'NL80211_ATTR_REG_RULES': [
                reg_rule(2400, 2472, 40, 0, 30), reg_rule(5170, 5250, 80, 0, 30, RRF_AUTO_BW),
                reg_rule(5490, 5730, 160, 0, 24, RRF_DFS), reg_rule(5735, 5895, 160, 0, 30)]}},
        'pending': None, 'polls': 0, 'apply_after': 2, 'ignore': False,
    }


def edit_wiphy(w, drop_commands=(), features=None, ciphers=None, bands=None, ext_features=None):
    """A variant of the recorded wiphy (wiphy_variant): commands removed, features, ciphers or bands replaced
    ({band: [freq, or (freq, 'disabled')]}), extended features given (names without NL80211_EXT_FEATURE_, or
    index numbers: the recording's array has none set)."""
    e = w['wiphys'][WIPHY]['edits']
    e['drop_commands'] = list(drop_commands)
    for k, v in (('features', features), ('ciphers', ciphers), ('bands', bands), ('ext_features', ext_features)):
        if v is not None:
            e[k] = v
    return w


class FakeTransport(Transport):
    def __init__(self, w=None):
        self.w = w if w is not None else world()
        self.sent = []
        self.scan_subs = {}
        self.event_subs = None  # the last multicast subscription, so a test can see it closed
        self.event_groups = None  # the groups it joined
        self.link_subs = None  # the last rtnetlink link subscription
        self.calls = []  # (kind, detail) of every call, in the catalog's x-transport kinds
        self.ctrl_sent = []  # every command sent to a daemon's control socket, in order
        self.modeled = set()
        self.streams = []  # (ifname, FakeKernel) of every capture stream the session opened with stream()
        self.frame_txs = []  # every frame transmit socket (FakeFrameTx) the session opened, in order
        self._cookie = 0     # the last cookie drawn (cfg80211_assign_cookie, or the driver's counter on older kernels)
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

    def boottime_ns(self):
        # the world's clock, never the host's: an age test pins it (tests run on hosts with and
        # without CLOCK_BOOTTIME and must answer the same on both); absent: the op falls back to /proc/uptime
        return self.w.get('boottime_ns')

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
            if p.get('derived_from') is not None:
                # with_second_adapter: the recorded dump under this wiphy's index and name
                self.model('second_adapter')
                msgs = [{'cmd': m['cmd'], 'attrs': dict(m['attrs'], **dict(
                    (k, v) for k, v in (('NL80211_ATTR_WIPHY', idx), ('NL80211_ATTR_WIPHY_NAME', p['name']))
                    if k in m['attrs']))} for m in msgs]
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
            if p.get('chan_state'):
                self.model('channel_regulatory')
                msgs = [self._chan_edit(m, p['chan_state']) for m in msgs]
            if p.get('chan_edits'):
                self.model('req_set_reg')
                msgs = [self._chan_edit(m, p['chan_edits']) for m in msgs]
            if p.get('band_rates') is not None:
                self.model('band_rates')
                msgs = msgs + [{'cmd': 'NL80211_CMD_NEW_WIPHY', 'attrs': {
                    'NL80211_ATTR_WIPHY': idx, 'NL80211_ATTR_WIPHY_NAME': p['name'],
                    'NL80211_ATTR_WIPHY_BANDS': dict((band, dict(
                        [('NL80211_BAND_ATTR_RATES', [{'NL80211_BITRATE_ATTR_RATE': r} for r in b['rates']]),
                         ('NL80211_BAND_ATTR_HT_MCS_SET', bytes([0xff] * (b['ht'] // 8) + [0] * (16 - b['ht'] // 8)))]
                        + ([('NL80211_BAND_ATTR_VHT_MCS_SET', struct.pack('<HHHH', b['vht_tx_map'], 0,
                                                                         b['vht_tx_map'], 0))]
                           if b['vht_tx_map'] is not None else [])))
                        for band, b in p['band_rates'].items())}}]
            if p.get('frame_types') is not None:
                self.model('mgmt_frame_types')
                a = {'NL80211_ATTR_WIPHY': idx, 'NL80211_ATTR_WIPHY_NAME': p['name'],
                     'NL80211_ATTR_TX_FRAME_TYPES': copy.deepcopy(p['frame_types']['tx'])}
                if p['frame_types']['offchannel']:
                    a['NL80211_ATTR_OFFCHANNEL_TX_OK'] = True
                msgs = msgs + [{'cmd': 'NL80211_CMD_NEW_WIPHY', 'attrs': a}]
            if p.get('params') is not None:
                # after a SET_WIPHY the dump carries the values the driver took (owed: wiphy_params)
                self.model('wiphy_params')
                msgs = [{'cmd': m['cmd'], 'attrs': dict(m['attrs'], **dict(
                    (k, p['params'][k]) for k in WIPHY_PARAMS if k in m['attrs']))} for m in msgs]
            return msgs
        self.model('foreign_wiphy')
        return [{'cmd': 'NL80211_CMD_NEW_WIPHY', 'attrs': {
            'NL80211_ATTR_WIPHY': idx, 'NL80211_ATTR_WIPHY_NAME': p['name'],
            'NL80211_ATTR_SUPPORTED_IFTYPES': [_M.name('nl80211_iftype', t) for t in p['iftypes']],
            'NL80211_ATTR_SOFTWARE_IFTYPES': [_M.name('nl80211_iftype', t) for t in p['software_iftypes']],
            'NL80211_ATTR_SUPPORTED_COMMANDS': [_M.value('nl80211_commands', c) for c in p['commands']],
            'NL80211_ATTR_CIPHER_SUITES': list(p['ciphers']), 'NL80211_ATTR_FEATURE_FLAGS': p['features']}}]

    @staticmethod
    def _chan_edit(msg, edits):
        """MSG with the channels of EDITS ({freq: {attr: value, 'flags': [FLAG, ...]}}) changed."""
        msg = copy.deepcopy(msg)
        for band in (msg['attrs'].get('NL80211_ATTR_WIPHY_BANDS') or {}).values():
            for ch in band.get('NL80211_BAND_ATTR_FREQS') or []:
                e = edits.get(ch['NL80211_FREQUENCY_ATTR_FREQ'])
                if not e:
                    continue
                for k, v in e.items():
                    if k != 'flags':
                        ch[k] = v
                if 'flags' in e:
                    for f in CHANNEL_FLAGS:
                        ch.pop('NL80211_FREQUENCY_ATTR_' + f, None)
                    ch.update(('NL80211_FREQUENCY_ATTR_' + f, True) for f in e['flags'])
        return msg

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
        if 'ext_features' in e and 'NL80211_ATTR_EXT_FEATURES' in a:
            # nl80211_send_wiphy: the wiphy's ext_features array whole (the recording's has no bit set), bit N of
            # byte N / 8 for index N
            idx = [f if isinstance(f, int) else _M.value('nl80211_ext_feature_index', 'NL80211_EXT_FEATURE_' + f)
                   for f in e['ext_features']]
            bits = bytearray(max([8] + [i // 8 + 1 for i in idx]))
            for i in idx:
                bits[i // 8] |= 1 << (i % 8)
            a['NL80211_ATTR_EXT_FEATURES'] = bytes(bits)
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
        """The interface message, with the TX power level the driver would report now: the recorded one while the
        adapter's power is as recorded, else modeled (set_wiphy_txpower) after cfg80211_rtw_get_txpower: none
        before the chip is up or without a base power."""
        msg = self._iface_msg_channel(n, i)
        p = self.w['wiphys'].get(i['wiphy'], {}).get('txpower')
        if p is None:
            return msg
        power = self._power_in_force(p)
        if power == msg['attrs'].get('NL80211_ATTR_WIPHY_TX_POWER_LEVEL'):
            return msg
        self.model('set_wiphy_txpower')
        if p.get('modeled_base'):
            self.model('base_tx_power')
        a = dict(msg['attrs'])
        a.pop('NL80211_ATTR_WIPHY_TX_POWER_LEVEL', None)
        if power is not None:
            a['NL80211_ATTR_WIPHY_TX_POWER_LEVEL'] = power  # nl80211_send_iface: DBM_TO_MBM(dbm)
        return {'cmd': msg['cmd'], 'attrs': a}

    @staticmethod
    def _power_in_force(p):
        """What this driver's get_tx_power reports (phy_get_tx_power_mbm, include/rtw_txpwr_user.h): the strongest
        rate's power after the request and the regulatory limit, in steps of 0.5 dB rounded down, reported in whole
        dB rounded down; nothing before the chip is up or without a base power."""
        if not p['chip_up'] or not p['base_known']:
            return None
        mode, mbm = p['request']

        def steps(v):
            return (v * 2) // 100  # rtw_txpwr_mbm_to_steps, pdbm 2, rounded down

        if mode == 'auto':
            s = steps(p['auto_mbm'])
        elif mode == 'limit':
            s = min(steps(p['auto_mbm']), steps(mbm))
        else:
            s = steps(mbm) if p['limit_mbm'] is None else min(steps(mbm), steps(p['limit_mbm']))
        return (s * 50) // 100 * 100

    def _iface_msg_channel(self, n, i):
        rec, = _recorded(IFACE_DUMP)
        if n == 'wlan0' and all(i[k] == self._recorded_wlan0[k] for k in ('ifindex', 'wiphy', 'iftype', 'mac', 'freq',
                                                                         'width', 'center_freq1')):
            return rec
        if self.w['wiphys'].get(i['wiphy'], {}).get('derived_from') is not None:
            self.model('second_adapter')
        if self.w['wiphys'].get(i['wiphy'], {}).get('recorded') is None:
            self.model('foreign_wiphy')
            base = rec['attrs']
        elif i.get('vif'):
            base = _VIF
        elif i['iftype'] == _STATION['NL80211_ATTR_IFTYPE']:
            base = _STATION
        elif i['iftype'] == self._recorded_wlan0['iftype']:
            base = rec['attrs']
        else:
            raise AssertionError('fake: no recording of an interface of type %s' % i['iftype'])
        a = dict(base)
        a.update({'NL80211_ATTR_IFNAME': n, 'NL80211_ATTR_IFINDEX': i['ifindex'], 'NL80211_ATTR_WIPHY': i['wiphy'],
                  'NL80211_ATTR_IFTYPE': i['iftype'], 'NL80211_ATTR_MAC': i['mac'],
                  # cfg80211 numbers a wiphy's wdevs in registration order: the adapter's netdev is 1, the vif after
                  'NL80211_ATTR_WDEV': (i['wiphy'] << 32) | (2 if i.get('vif') else 1)})
        recorded_channel = (base.get('NL80211_ATTR_WIPHY_FREQ'), base.get('NL80211_ATTR_CHANNEL_WIDTH'),
                            base.get('NL80211_ATTR_CENTER_FREQ1'))
        if (i['freq'], i['width'], i['center_freq1']) == recorded_channel:
            pass
        elif not i.get('freq'):
            self.model('get_interface_no_channel')
            for k in CHANNEL_ATTRS:
                a.pop(k, None)
        else:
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
                # recorded: one interface's GET_INTERFACE answers its message of the dump (test_recorded.py)
                return [self._iface_msg(*self._iface(attrs['NL80211_ATTR_IFINDEX']))]
            return [self._iface_msg(n, i) for n, i in sorted(self.w['ifaces'].items(), key=lambda x: x[1]['ifindex'])]
        if cmd == 'NL80211_CMD_GET_PROTOCOL_FEATURES':
            return _recorded((cmd, attrs, dump))
        if cmd == 'NL80211_CMD_GET_REG':
            fx = REC.find(cmd, attrs, dump)
            return REC.replay(fx) if fx is not None else self._get_reg(attrs, dump)
        if cmd == 'NL80211_CMD_GET_STATION':
            return self._get_station(attrs, dump)
        if cmd == 'NL80211_CMD_GET_SCAN':
            return self._get_scan(attrs, dump)
        if cmd == 'NL80211_CMD_GET_POWER_SAVE':
            n, i = self._iface(attrs['NL80211_ATTR_IFINDEX'])
            self.model('power_save')
            return [{'cmd': cmd, 'attrs': {'NL80211_ATTR_PS_STATE': PS_STATE[i.get('ps', DEFAULT_PS)]}}]
        self.sent.append({'cmd': cmd, 'attrs': copy.deepcopy(attrs)})
        if 'CAP_NET_ADMIN' not in self.w['caps']:
            # recorded for SET_INTERFACE and SET_CHANNEL; genetlink refuses every GENL_ADMIN_PERM command alike,
            # before its handler (net/netlink/genetlink.c, genl_family_rcv_msg_doit), so the answer is the same
            _recorded_error('refuse_set_channel_unprivileged' if cmd == 'NL80211_CMD_SET_CHANNEL'
                            else 'refuse_set_interface_unprivileged')
        if cmd == 'NL80211_CMD_SET_INTERFACE':
            n, i = self._iface(attrs['NL80211_ATTR_IFINDEX'])
            self.model('write_ack_set_interface')
            was = i['iftype']
            if 'NL80211_ATTR_MNTR_FLAGS' in attrs and attrs.get('NL80211_ATTR_IFTYPE', was) != IFTYPE['monitor']:
                # nl80211_parse_mon_options answers EINVAL: the op's precondition keeps it from being sent
                raise AssertionError('fake: monitor flags on a non-monitor have no recorded kernel answer')
            i['iftype'] = attrs.get('NL80211_ATTR_IFTYPE', was)
            if i['iftype'] == _STATION['NL80211_ATTR_IFTYPE']:
                i.update(freq=None, width=None, center_freq1=None)  # recorded: a station reports no channel
            if 'NL80211_ATTR_MNTR_FLAGS' in attrs:
                i['fcsfail'] = 'NL80211_MNTR_FLAG_FCSFAIL' in attrs['NL80211_ATTR_MNTR_FLAGS']
            elif i['iftype'] != IFTYPE['monitor'] or was != IFTYPE['monitor']:
                i['fcsfail'] = False
            return []
        if cmd == 'NL80211_CMD_SET_CHANNEL':
            n, i = self._iface(attrs['NL80211_ATTR_IFINDEX'])
            if i['iftype'] != IFTYPE['monitor']:
                # no recorded kernel answer for this case: the op's precondition must keep it from being sent
                raise AssertionError('fake: SET_CHANNEL on a non-monitor interface has no recorded kernel answer')
            up = [x for x in self.w['ifaces'].values() if x['wiphy'] == i['wiphy'] and x['up']]
            if not up or any(x['iftype'] != IFTYPE['monitor'] for x in up):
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
                _recorded_error('refuse_new_interface_second_vif')
            self.model('write_ack_new_interface')
            name = attrs['NL80211_ATTR_IFNAME']
            wiphy = attrs['NL80211_ATTR_WIPHY']
            own, = [x for x in self.w['ifaces'].values() if x['wiphy'] == wiphy and not x.get('vif')]
            # as recorded (with_vif): the new vif reports the channel its adapter's interface is on
            fcsfail = 'NL80211_MNTR_FLAG_FCSFAIL' in attrs.get('NL80211_ATTR_MNTR_FLAGS', [])
            self.w['ifaces'][name] = dict(recorded_vif(), wiphy=wiphy, freq=own['freq'], width=own['width'],
                                          center_freq1=own['center_freq1'], fcsfail=fcsfail)
            return []
        if cmd == 'NL80211_CMD_DEL_INTERFACE':
            n, i = self._iface(attrs['NL80211_ATTR_IFINDEX'])
            if not i.get('vif'):
                # the driver refuses after nl80211 closed the netdev: the op refuses before sending
                raise AssertionError('fake: DEL_INTERFACE of the adapter\'s interface has no recorded kernel answer')
            self.model('write_ack_del_interface')
            del self.w['ifaces'][n]
            return []
        if cmd == 'NL80211_CMD_TRIGGER_SCAN':
            return self._trigger_scan(attrs)
        if cmd == 'NL80211_CMD_SET_TX_BITRATE_MASK':
            return self._set_tx_bitrate_mask(attrs)
        if cmd == 'NL80211_CMD_SET_POWER_SAVE':
            # nl80211_set_power_save: 0 without the driver when the state is the one kept; the driver refuses the
            # monitor vif (cfg80211_rtw_set_power_mgmt) and records every other request in every build (0, with or
            # without LPS), and cfg80211 keeps the new state: the read is the request, not what the radio does
            n, i = self._iface(attrs['NL80211_ATTR_IFINDEX'])
            self.model('power_save')
            on = attrs['NL80211_ATTR_PS_STATE'] == PS_STATE[True]
            if on == i.get('ps', DEFAULT_PS):
                return []
            if i.get('vif'):
                raise AssertionError('fake: the op refuses the monitor vif before sending; no recorded answer')
            i['ps'] = on
            return []
        if cmd == 'NL80211_CMD_SET_WIPHY' and 'NL80211_ATTR_WIPHY_TX_POWER_SETTING' not in attrs:
            return self._set_wiphy_params(attrs)
        if cmd == 'NL80211_CMD_SET_WIPHY' and 'NL80211_ATTR_WIPHY_TX_POWER_SETTING' in attrs:
            # nl80211_set_wiphy: the netdev's wiphy; a level is required unless automatic (EINVAL); then the
            # driver's cfg80211_rtw_set_txpower: EINVAL outside -10000..10000 mBm, EOPNOTSUPP without a base power
            self.model('set_wiphy_txpower')
            n, i = self._iface(attrs['NL80211_ATTR_IFINDEX'])
            p = self.w['wiphys'][i['wiphy']].get('txpower')
            if p is None:
                raise TransportError(errno.EOPNOTSUPP, 'Operation not supported')
            kind = {0: 'auto', 1: 'limit', 2: 'fixed'}.get(attrs['NL80211_ATTR_WIPHY_TX_POWER_SETTING'])
            if kind is None:
                raise TransportError(errno.EOPNOTSUPP, 'Operation not supported')
            if kind == 'auto':
                p['request'] = ('auto', 0)
                return []
            if 'NL80211_ATTR_WIPHY_TX_POWER_LEVEL' not in attrs:
                raise TransportError(errno.EINVAL, 'Invalid argument')
            mbm = attrs['NL80211_ATTR_WIPHY_TX_POWER_LEVEL']
            if not -10000 <= mbm <= 10000:
                raise TransportError(errno.EINVAL, 'Invalid argument')
            if not p['base_known']:
                raise TransportError(errno.EOPNOTSUPP, 'Operation not supported')
            if p.get('modeled_base'):
                self.model('base_tx_power')
            p['request'] = (kind, mbm)
            return []
        if cmd == 'NL80211_CMD_REQ_SET_REG':
            # nl80211_req_set_reg -> regulatory_hint_user(): EINVAL unless "00" or two letters (isalpha); else the
            # hint is queued and the command answers 0 before anything is applied
            self.model('req_set_reg')
            a2 = attrs.get('NL80211_ATTR_REG_ALPHA2')
            if a2 is None or (a2 != '00' and not (len(a2) == 2 and a2.isalpha())):
                raise TransportError(errno.EINVAL, 'Invalid argument')
            self.w['reg']['pending'] = a2
            self.w['reg']['polls'] = 0
            return []
        raise AssertionError('fake: no recording of %s and no model of it' % cmd)

    def _set_tx_bitrate_mask(self, attrs):
        """nl80211_parse_tx_bitrate_mask, then cfg80211_rtw_set_bitrate_mask (owed: tx_bitrate_mask). The kernel:
        EINVAL for a band the wiphy lacks, a legacy rate (500 kbps units) or HT MCS (its RX mask) or VHT MCS (its TX
        map) the band lacks, a GI past FORCE_LGI, and a band left with no rate; it stops reading the bands at the
        first one with no legacy rate but an MCS (goto out). The driver: EOPNOTSUPP for a forced short GI, the
        mask kept per interface. The kernel checks its own bands whether or not the dump carries their rates, so
        a world without them (with_band_rates) is checked against MODELED_BAND_RATES."""
        self.model('tx_bitrate_mask')
        n, i = self._iface(attrs['NL80211_ATTR_IFINDEX'])
        if i.get('vif'):
            raise AssertionError('fake: the op refuses the monitor vif before sending; no recorded answer')
        bands = self.w['wiphys'][i['wiphy']].get('band_rates') or MODELED_BAND_RATES

        def refuse(err):
            raise TransportError(err, os.strerror(err))
        sgi = False
        for band, a in (attrs.get('NL80211_ATTR_TX_RATES') or {}).items():
            b = bands.get(band) if bands is not None else None
            if bands is not None and b is None:
                refuse(errno.EINVAL)
            leg, ht = a.get('NL80211_TXRATE_LEGACY'), a.get('NL80211_TXRATE_HT')
            vht = list(struct.unpack('=8H', bytes(a['NL80211_TXRATE_VHT']))) if 'NL80211_TXRATE_VHT' in a else None
            if b is not None:
                if leg is not None and any(r * 5 not in b['rates'] for r in leg):
                    refuse(errno.EINVAL)
                if ht is not None and any(m >= b['ht'] for m in ht):
                    refuse(errno.EINVAL)
                allowed = _vht_mask(b['vht_tx_map'])
                if vht is not None and (b['vht_tx_map'] is None or any(v & ~w for v, w in zip(vht, allowed))):
                    refuse(errno.EINVAL)
            gi = a.get('NL80211_TXRATE_GI', 0)
            if gi > 2:
                refuse(errno.EINVAL)
            sgi = sgi or gi == 1
            if leg == []:
                ht_any = bool(ht) if ht is not None else (b is None or b['ht'] > 0)
                vht_any = any(vht) if vht is not None else (b is not None and b['vht_tx_map'] is not None)
                if not (ht_any or vht_any):
                    refuse(errno.EINVAL)
                break  # goto out: the bands after this one are not read
        if sgi:
            refuse(errno.EOPNOTSUPP)
        if self.w.get('cmd_queue_refused'):
            refuse(errno.EBUSY)  # rtw_run_in_thread_cmd() refused: no command thread, or the device going away
        i['tx_rates'] = copy.deepcopy(attrs.get('NL80211_ATTR_TX_RATES'))
        return []

    def _set_wiphy_params(self, attrs):
        """SET_WIPHY with wiphy parameters (owed: wiphy_params): nl80211_set_wiphy's own checks (EINVAL for a retry
        limit of 0 and a fragmentation threshold under 256, which it rounds down to even), then the driver's
        rtw_wiphy_params_check, the request taken whole or not at all (nl80211 puts the old values back on an
        error): EOPNOTSUPP for a coverage class, EINVAL for a retry limit past 63 or an RTS threshold past 65535,
        and for a fragmentation threshold other than off EOPNOTSUPP under the driver's maximum, EINVAL past it."""
        self.model('wiphy_params')
        p = self.w['wiphys'][attrs['NL80211_ATTR_WIPHY']]
        if not p.get('recorded'):
            raise AssertionError('fake: only this driver\'s wiphy parameters are modeled')
        now = {}
        for m in _recorded(SPLIT):
            now.update((k, m['attrs'][k]) for k in WIPHY_PARAMS if k in m['attrs'])
        new = dict(now, **(p.get('params') or {}))

        def refuse(err):
            raise TransportError(err, os.strerror(err))
        for k in WIPHY_PARAMS[:2]:
            if k in attrs:
                if attrs[k] == 0:
                    refuse(errno.EINVAL)
                new[k] = attrs[k]
        frag = attrs.get('NL80211_ATTR_WIPHY_FRAG_THRESHOLD')
        if frag is not None:
            if frag < 256:
                refuse(errno.EINVAL)
            new['NL80211_ATTR_WIPHY_FRAG_THRESHOLD'] = frag if frag == THRESH_OFF else frag & ~1
        if 'NL80211_ATTR_WIPHY_RTS_THRESHOLD' in attrs:
            new['NL80211_ATTR_WIPHY_RTS_THRESHOLD'] = attrs['NL80211_ATTR_WIPHY_RTS_THRESHOLD']
        if 'NL80211_ATTR_WIPHY_COVERAGE_CLASS' in attrs:
            refuse(errno.EOPNOTSUPP)
        if any(new[k] > DRIVER_RETRY_MAX for k in WIPHY_PARAMS[:2] if k in attrs):
            refuse(errno.EINVAL)
        rts = new['NL80211_ATTR_WIPHY_RTS_THRESHOLD']
        if 'NL80211_ATTR_WIPHY_RTS_THRESHOLD' in attrs and rts != THRESH_OFF and rts > DRIVER_RTS_MAX:
            refuse(errno.EINVAL)
        frag = new['NL80211_ATTR_WIPHY_FRAG_THRESHOLD']
        if 'NL80211_ATTR_WIPHY_FRAG_THRESHOLD' in attrs and frag != THRESH_OFF:
            if frag < DRIVER_FRAG_MAX:
                refuse(errno.EOPNOTSUPP)
            if frag > DRIVER_FRAG_MAX:
                refuse(errno.EINVAL)
        if any(k in attrs for k in WIPHY_PARAMS[:2]) and self.w.get('cmd_queue_refused'):
            refuse(errno.EBUSY)  # the retry limit is written from the command thread, which refused it
        p['params'] = new
        return []

    def _get_station(self, attrs, dump):
        """GET_STATION dump of an interface (owed: station_dump): one NEW_STATION message per peer the world gives
        it (with_stations), in its order, each with the STA_INFO attributes as given (a test gives exactly what the
        driver fills). The monitor vif's dump ends at once: cfg80211_rtw_dump_station answers -ENOENT for it."""
        if not dump:
            return self._get_one_station(attrs)
        n, i = self._iface(attrs['NL80211_ATTR_IFINDEX'])
        self.model('station_dump')
        if i.get('vif'):
            return []
        return [{'cmd': 'NL80211_CMD_NEW_STATION',
                 'attrs': {'NL80211_ATTR_IFINDEX': i['ifindex'], 'NL80211_ATTR_MAC': mac,
                           'NL80211_ATTR_GENERATION': 1, 'NL80211_ATTR_STA_INFO': copy.deepcopy(info)}}
                for mac, info in self.w.get('stations', {}).get(n, {}).items()]

    def _get_one_station(self, attrs):
        """GET_STATION of one peer, NL80211_ATTR_MAC (owed: station_get): that peer's entry as the world gives it
        (with_stations); ENOENT for a peer the interface does not have and on the monitor vif, as
        cfg80211_rtw_get_station answers both."""
        n, i = self._iface(attrs['NL80211_ATTR_IFINDEX'])
        self.model('station_get')
        info = self.w.get('stations', {}).get(n, {}).get(attrs.get('NL80211_ATTR_MAC'))
        if i.get('vif') or info is None:
            raise TransportError(errno.ENOENT, 'No such file or directory')
        return [{'cmd': 'NL80211_CMD_NEW_STATION',
                 'attrs': {'NL80211_ATTR_IFINDEX': i['ifindex'], 'NL80211_ATTR_MAC': attrs['NL80211_ATTR_MAC'],
                           'NL80211_ATTR_GENERATION': 1, 'NL80211_ATTR_STA_INFO': copy.deepcopy(info)}}]

    def _trigger_scan(self, attrs):
        """TRIGGER_SCAN (owed: scan_run) as nl80211_trigger_scan and cfg80211_rtw_scan answer it for the adapter's
        interface up and not a monitor (the op refuses the rest first): the world's outcome for the interface
        (with_scan; default done) is what its scan multicast subscription then reports. busy is EBUSY (a scan
        running, or the driver's linking state), eperm the driver's -1 when it cannot queue the survey. The
        subscription must be open before the trigger: the results can beat the ACK."""
        n, i = self._iface(attrs['NL80211_ATTR_IFINDEX'])
        self.model('scan_run')
        if i.get('vif') or not i['up'] or i['iftype'] == IFTYPE['monitor']:
            raise AssertionError('fake: the op refuses a vif, a down or a monitor interface before sending; no '
                                 'recorded answer')
        sub = self.scan_subs.get(i['ifindex'])
        if sub is None or sub.closed:
            raise AssertionError('fake: TRIGGER_SCAN before the scan multicast group was joined')
        tu = attrs.get('NL80211_ATTR_MEASUREMENT_DURATION')
        if tu is not None and (tu * 1024 + 999) // 1000 > 0xffff:
            # cfg80211_rtw_scan: a dwell whose ms do not fit the survey's u16 (rtw_scan_dwell_ms) is refused
            raise TransportError(errno.EINVAL, 'Invalid argument')
        outcome = self.w.get('scan', {}).get(n, 'done')
        if outcome == 'busy':
            raise TransportError(errno.EBUSY, 'Device or resource busy')
        if outcome == 'eperm':
            raise TransportError(errno.EPERM, 'Operation not permitted')
        sub.outcome = None if outcome == 'timeout' else outcome
        return []

    def scan_events(self, ifindex):
        """The scan multicast subscription of interface IFINDEX (owed: scan_run)."""
        self.calls.append(('nl80211', 'scan multicast group'))
        self.model('scan_run')
        sub = FakeScanEvents()
        self.scan_subs[ifindex] = sub
        return sub

    def frame_tx(self):
        """A frame transmit socket (owed: mgmt_tx), joined to the mlme group as it opens."""
        self.calls.append(('nl80211', 'mlme multicast group'))
        self.model('mgmt_tx')
        sub = FakeFrameTx(self)
        self.frame_txs.append(sub)
        return sub

    def _frame(self, sub, cmd, attrs):
        """NL80211_CMD_FRAME (owed: mgmt_tx) as nl80211_tx_mgmt, cfg80211_mlme_mgmt_tx and cfg80211_rtw_mgmt_tx answer
        it. What the op checks first (the wiphy's frame types for the interface's type, cfg80211's length floor, the
        frequency, the off-channel flag for OFFCHANNEL_TX_OK and DURATION, the link up) has no recorded answer and
        fails the test when it arrives. The world's outcome (with_frame_tx; default acked): acked or not_acked is the
        status the socket then holds for the frame's cookie, no_status none, ebusy / enotconn / einval the kernel's
        refusal. Nothing else of the frame is read: cfg80211_mlme_mgmt_tx's checks of the frame's addresses and of
        an action frame's category (EINVAL for a source address the interface may not use, ENOTCONN for an action
        frame a station sends without the link it names) are not modeled, because the tests' frames are opaque
        filler past their first two octets; a test asks for those refusals with with_frame_tx, and the catalog's
        examples of the op are refusals made before the send, so none shows an answer the kernel would not give."""
        if cmd != 'NL80211_CMD_FRAME':
            raise AssertionError('fake: the frame transmit socket sends only NL80211_CMD_FRAME, not %s' % cmd)
        self.calls.append(('nl80211', cmd))
        self.sent.append({'cmd': cmd, 'attrs': copy.deepcopy(attrs)})
        self.model('mgmt_tx')
        if 'CAP_NET_ADMIN' not in self.w['caps']:
            _recorded_error('refuse_set_interface_unprivileged')  # GENL_UNS_ADMIN_PERM, as every write
        n, i = self._iface(attrs['NL80211_ATTR_IFINDEX'])
        ft = self.w['wiphys'][i['wiphy']].get('frame_types')
        frame = attrs['NL80211_ATTR_FRAME']
        if (ft is None or not i['up'] or len(frame) < 25 or frame[0] & 0x0c
                or frame[0] & 0xf0 not in ft['tx'].get(i['iftype'], [])):
            raise AssertionError('fake: the op refuses this frame or interface before sending; no recorded answer')
        if ('NL80211_ATTR_OFFCHANNEL_TX_OK' in attrs or 'NL80211_ATTR_DURATION' in attrs) and not ft['offchannel']:
            raise AssertionError('fake: the op refuses off-channel and a wait without the wiphy\'s flag first')
        plan = self.w.get('frame_tx', {})
        outcome = plan.get('outcome', 'acked')
        refusal = {'ebusy': errno.EBUSY, 'enotconn': errno.ENOTCONN, 'einval': errno.EINVAL}.get(outcome)
        if refusal is not None:
            raise TransportError(refusal, os.strerror(refusal))
        self._cookie += 1
        for cookie, ifindex, acked in plan.get('others', []):
            sub.statuses[(cookie, ifindex)] = acked
        if outcome in ('acked', 'not_acked'):
            sub.statuses[(self._cookie, i['ifindex'])] = outcome == 'acked'
        if attrs.get('NL80211_ATTR_DONT_WAIT_FOR_ACK'):
            return []  # nl80211_tx_mgmt: no reply, so no cookie, when the caller waits for no ACK
        return [{'cmd': cmd, 'attrs': {'NL80211_ATTR_COOKIE': self._cookie}}]

    def nl80211_events(self, groups, clock=_time.monotonic_ns):
        """A multicast subscription over the script fake.with_events left (owed: events_watch): one entry of the
        script per next() call, on a clock that starts when the subscription opens."""
        self.calls += [('nl80211', '%s multicast group' % g) for g in sorted(groups)]
        self.model('events_watch')
        sub = FakeEvents(self.w.get('events_watch', []), box=self._event_clock())
        self.event_subs = sub
        self.event_groups = list(groups)
        return sub

    def _event_clock(self):
        """The one clock of this transport's event subscriptions: it starts at the real monotonic_ns when the
        first one opens."""
        if getattr(self, '_event_box', None) is None:
            t0 = _time.monotonic_ns()
            self._event_box = {'t0': t0, 'now': t0}
        return self._event_box

    def link_events(self, clock=_time.monotonic_ns):
        """rtnetlink's link group over the script fake.with_link_events left (owed: events_watch), on the clock
        the nl80211 subscription of the same watch reads."""
        self.calls.append(('rtnetlink', 'RTMGRP_LINK multicast group'))
        self.model('events_watch')
        sub = FakeEvents(self.w.get('link_events', []), box=self._event_clock())
        self.link_subs = sub
        return sub

    def wait_events(self, subs, deadline_ns):
        """The subscription whose next scripted entry is due first (the first named of a tie), or None, the shared
        clock moved to the deadline, when none is due by then."""
        due = [(s.due_ns(), k) for k, s in enumerate(subs) if s.due_ns() is not None and s.due_ns() <= deadline_ns]
        if not due:
            subs[0].now_ns = max(subs[0].now_ns, deadline_ns)
            return None
        return subs[min(due)[1]]

    def _get_scan(self, attrs, dump):
        """GET_SCAN dump of an interface (owed: scan_dump): one NEW_SCAN_RESULTS message per BSS the world gives
        the interface (with_bsses), in its order, each with the nested NL80211_BSS_* attributes as given (a test
        gives exactly what cfg80211 puts)."""
        if not dump:
            raise AssertionError('fake: GET_SCAN is a dump only (nl80211 has no doit for it)')
        n, i = self._iface(attrs['NL80211_ATTR_IFINDEX'])
        self.model('scan_dump')
        return [{'cmd': 'NL80211_CMD_NEW_SCAN_RESULTS',
                 'attrs': {'NL80211_ATTR_IFINDEX': i['ifindex'], 'NL80211_ATTR_GENERATION': 1,
                           'NL80211_ATTR_BSS': copy.deepcopy(b)}}
                for b in self.w.get('bsses', {}).get(n, [])]

    def _get_reg(self, attrs, dump):
        """nl80211_get_reg_do / nl80211_get_reg_dump (net/wireless/nl80211.c v6.1, v6.12). A queued hint is applied
        as the kernel's regulatory work does it: __reg_process_hint_user answers ALREADY_SET for a hint whose
        country is in force (the hint is dropped: no change, no reg notifier), except after an AP's country was
        intersected (98 in force); otherwise set_regdom() updates every wiphy
        (handle_channel_single_rule: each channel's max power from the new rule, DFS state usable) before this
        driver's notifier rewrites the channels' flags from its own plan (rtw_regd_apply_flags)."""
        self.model('get_reg')
        r = self.w['reg']
        if r['pending'] is not None:
            r['polls'] += 1
            if r['polls'] >= r['apply_after']:
                a2, r['pending'] = r['pending'], None
                in_force = r['global'].get('NL80211_ATTR_REG_ALPHA2')
                if not r['ignore'] and a2 in r['domains'] and a2 != in_force:
                    r['global'] = copy.deepcopy(r['domains'][a2])
                    self._apply_domain(r['global'], self.w.get('reg_flags', {}).get(a2))
                    self._plan_hint(a2)
        glob = {'cmd': 'NL80211_CMD_GET_REG', 'attrs': copy.deepcopy(r['global'])}
        if dump:
            out = [glob]
            for idx, regd in sorted(r['wiphy'].items()):
                if idx in self.w['wiphys']:
                    out.append({'cmd': 'NL80211_CMD_GET_REG', 'attrs': dict(copy.deepcopy(regd), NL80211_ATTR_WIPHY=idx)})
            return out
        if 'NL80211_ATTR_WIPHY' in attrs:
            idx = attrs['NL80211_ATTR_WIPHY']
            if idx not in self.w['wiphys']:
                raise TransportError(errno.ENODEV, 'No such device')
            if idx in r['wiphy']:
                return [{'cmd': 'NL80211_CMD_GET_REG',
                         'attrs': dict(copy.deepcopy(r['wiphy'][idx]), NL80211_ATTR_WIPHY=idx)}]
        return [glob]

    def _apply_domain(self, regd, flags_by_freq):
        """The new domain on this driver's channels: each channel inside a rule gets max power min(orig_mpwr, the
        rule's EIRP) and DFS state usable (handle_channel_single_rule); its flags stay (the driver's plan) unless
        FLAGS_BY_FREQ (a driver that applies a user's country to its plan) names them. orig_mpwr is what
        wiphy_register() copied from max_power after wiphy_apply_custom_regulatory() set it from the driver's custom
        domain (handle_channel_custom): that domain's rule EIRP, and for a channel outside its rules the power the
        channel shows (a synthetic world's; a recording keeps none, so then the new rule's EIRP)."""
        edits = self.w['wiphys'][WIPHY].setdefault('chan_edits', {})
        custom = self.w['reg']['wiphy'][WIPHY]['NL80211_ATTR_REG_RULES']

        def inside(rules, f):
            return [x for x in rules if x['NL80211_ATTR_FREQ_RANGE_START'] <= (f - 10) * 1000
                    and (f + 10) * 1000 <= x['NL80211_ATTR_FREQ_RANGE_END']]
        # the channels as served: the recording carries no channel state, a synthetic world's (chan_state) does
        state = self.w['wiphys'][WIPHY].get('chan_state')
        for msg in (self._chan_edit(m, state) if state else m for m in _recorded(SPLIT)):
            for band in (msg['attrs'].get('NL80211_ATTR_WIPHY_BANDS') or {}).values():
                for ch in band.get('NL80211_BAND_ATTR_FREQS') or []:
                    f = ch['NL80211_FREQUENCY_ATTR_FREQ']
                    rule = inside(regd['NL80211_ATTR_REG_RULES'], f)
                    e = edits.setdefault(f, {})
                    if rule:
                        own = inside(custom, f)
                        orig = (own[0]['NL80211_ATTR_POWER_RULE_MAX_EIRP'] if own
                                else ch.get('NL80211_FREQUENCY_ATTR_MAX_TX_POWER'))
                        eirp = rule[0]['NL80211_ATTR_POWER_RULE_MAX_EIRP']
                        e['NL80211_FREQUENCY_ATTR_MAX_TX_POWER'] = eirp if orig is None else min(orig, eirp)
                        if 'NL80211_FREQUENCY_ATTR_DFS_STATE' in ch:
                            e['NL80211_FREQUENCY_ATTR_DFS_STATE'] = 0
                    if flags_by_freq and f in flags_by_freq:
                        e['flags'] = flags_by_freq[f]

    def _plan_hint(self, a2):
        """The driver's reg notifier with a user hint the kernel applied (owed: reg_plan_rows): two letters
        with a plan -> that plan, 00 -> the load-time plan, the country in force -> nothing; nothing either when
        rtw_regd_user_hint is 0, the plan is EEPROM-enforced (follow 'locked') or there is no plan for the country.
        A suspended adapter owes the change (follow 'suspended'). The rows change `lag` ethtool reads later (the
        command thread applies it, rows last)."""
        p = self.w.get('plan')
        if p is None:
            return
        self.model('reg_plan_rows')
        if (self.w['files'].get(USER_HINT_FILE) == '0\n'
                or p['follow'] == 'locked' or (a2 != '00' and a2 not in p['plans'])):
            return
        target = p['load'] if a2 == '00' else (p['plans'][a2], ord(a2[0]) * 256 + ord(a2[1]))
        if p['follow'] == 'suspended':
            p['owed'] = target
            return
        if target != (p['chplan'], p['country']):
            p['pending'], p['reads'] = target, 0

    def write(self, path, text):
        """A module parameter's store (owed: sysfs_param_write): ENOENT for a file that is not there (never
        created), then the parameter's own parse as param_set_int/_uint do it (kstrtoint/kstrtouint, base 0, one trailing newline allowed):
        EINVAL for text that does not parse, ERANGE past the type."""
        self.model('sysfs_param_write')
        self.sent.append({'sysfs': path, 'value': text})
        if path not in self.w['files']:
            raise TransportError(errno.ENOENT, 'No such file or directory')
        kind = dict((p['name'], p['type']) for p in _M.params['params']).get(path.rsplit('/', 1)[-1])
        if kind in ('int', 'uint'):
            try:
                v = int(text[:-1] if text.endswith('\n') else text, 0)
            except ValueError:
                raise TransportError(errno.EINVAL, 'Invalid argument')
            lo, hi = (-2 ** 31, 2 ** 31 - 1) if kind == 'int' else (0, 2 ** 32 - 1)
            if not lo <= v <= hi:
                raise TransportError(errno.ERANGE, 'Numerical result out of range')
            text = '%d' % v
        self.w['files'][path] = text.rstrip('\n') + '\n'

    # rtnetlink
    def link(self, ifname):
        self.calls.append(('rtnetlink', 'RTM_GETLINK'))
        self.model('link_state')
        i = self.w['ifaces'].get(ifname)
        if i is None:
            return None
        return {'ifindex': i['ifindex'], 'up': i['up'], 'mtu': i.get('mtu', 1500),
                'max_mtu': i.get('max_mtu')}

    def set_link(self, ifindex, up):
        self.calls.append(('rtnetlink', 'RTM_NEWLINK'))
        self.sent.append({'rtnl': 'set_link', 'ifindex': ifindex, 'up': up})
        if 'CAP_NET_ADMIN' not in self.w['caps']:
            self.model('write_eperm')
            raise TransportError(errno.EPERM, 'Operation not permitted')
        self.model('link_state')
        self._iface(ifindex)[1]['up'] = up

    def set_address(self, ifindex, mac):
        """RTM_NEWLINK with IFLA_ADDRESS (owed: set_mac), as rtw_net_set_mac_address and the vif's eth_mac_addr
        answer it for a down interface and a valid address (the op refuses the rest first): the address is taken;
        a world interface marked busy (linked, joining or scanning) is the driver's -1 (EPERM)."""
        self.calls.append(('rtnetlink', 'RTM_NEWLINK'))
        self.sent.append({'rtnl': 'set_address', 'ifindex': ifindex, 'address': mac})
        if 'CAP_NET_ADMIN' not in self.w['caps']:
            self.model('write_eperm')
            raise TransportError(errno.EPERM, 'Operation not permitted')
        self.model('set_mac')
        n, i = self._iface(ifindex)
        if i['up']:
            raise AssertionError('fake: the op refuses an up interface before sending; no recorded answer')
        if i.get('busy'):
            raise TransportError(errno.EPERM, 'Operation not permitted')
        i['mac'] = mac

    # ethtool
    def _ethtool_reachable(self, ifname):
        """The ethtool ioctl's answer for IFNAME: ENODEV without the interface, EOPNOTSUPP on a monitor vif."""
        self.calls.append(('ethtool', ifname))
        self.model('ethtool_values')
        if ifname not in self.w['ifaces']:
            raise TransportError(errno.ENODEV, 'No such device')
        if self.w['ifaces'][ifname].get('vif'):
            raise TransportError(errno.EOPNOTSUPP, 'Operation not supported')

    def ethtool_stats(self, ifname):
        self._ethtool_reachable(ifname)
        names, values = list(self.w['ethtool']['names']), list(self.w['ethtool']['values'])
        p = self.w.get('plan')
        if p is not None:
            self.model('reg_plan_rows')
            if p['pending'] is not None:
                p['reads'] += 1
                if p['reads'] >= p['lag']:
                    (p['chplan'], p['country']), p['pending'] = p['pending'], None
            names += list(PLAN_ROWS)
            values += [p['chplan'], p['country']]
        row = self.w.get('ps_row')
        if row is not None:
            # the driver's power_save row (include/rtw_ps_state.h): the build has LPS, the module was loaded with
            # power save, power save is asked for on the interface and the interface is a station
            self.model('power_save')
            i = self.w['ifaces'][ifname]
            names += ['power_save']
            values += [int(bool(row.get('lps') and row.get('leisure', True) and i.get('ps', DEFAULT_PS)
                                and i['iftype'] == IFTYPE['station']))]
        if self.w.get('live_gauges'):
            self.model('fcsfail_gauges')
            wiphy = self.w['ifaces'][ifname]['wiphy']
            on = [i for i in self.w['ifaces'].values() if i['wiphy'] == wiphy]
            names += ['mon_fcsfail_if', 'mon_fcsfail_vif']
            values += [int(any(i['fcsfail'] for i in on if not i.get('vif'))),
                       int(any(i['fcsfail'] for i in on if i.get('vif')))]
        reads = self.w.get('ethtool_reads')
        if reads:
            # read k of the module's counters answers reads[k] over the base rows (the last one from then on)
            k = self.w['ethtool_read_count'] = self.w.get('ethtool_read_count', -1) + 1
            for n, v in reads[min(k, len(reads) - 1)].items():
                if n in names:
                    values[names.index(n)] = v
                else:
                    names.append(n)
                    values.append(v)
        return names, values

    def ethtool_drvinfo(self, ifname):
        """The driver information of the recorded module, which reports no firmware (fw_version ''); a test
        models a driver that does with the world's 'drvinfo' (owed: ethtool_drvinfo)."""
        self._ethtool_reachable(ifname)
        self.model('ethtool_drvinfo')
        out = {'driver': 'rtl8814au', 'version': 'v5.8.5.1_35583.20191029', 'fw_version': '', 'bus_info': '2-1:1.0'}
        out.update(self.w.get('drvinfo', {}))
        return out

    # the daemons' control interface: the SDK's own client over a modeled daemon (wpa_ctrl)
    def ctrl_open(self, path, missing_hint):
        self.calls.append(('wpa_ctrl', path))
        model = self.w.get('daemons', {}).get(path)
        if model is not None:
            self.model('wpa_ctrl')
        return wpamodel.FakeConn(path, missing_hint, model, self.ctrl_sent, self.sent)

    # the packet socket: the real capture engine, over a kernel ring on which nothing is heard (packet_ring)
    def sample(self, ifname, max_frames, timeout_ms, payload=False):
        self.calls.append(('packet', ifname))
        self.model('packet_ring')
        _session._whole('max_frames', max_frames, 1)
        _session._whole('timeout_ms', timeout_ms, 1)
        self._engine_checks(ifname)
        fk = FakeKernel()
        return _session._sample(fk, max_frames, timeout_ms, bool(payload), fk.clock)

    # the packet socket: monitor.capture, the same engine writing a real file over the ring nothing is heard on
    def capture(self, ifname, path, format='pcapng', snaplen=None, duration_ms=None, max_frames=None,
                max_bytes=None, info=None):
        """The real capture engine (_capture.session._capture) over the kernel ring it plays, on which nothing
        is heard: the file is written for real and holds its header and no frames. The checks session.capture()
        makes before the socket (path, format, the bounds, info) are run here in its order with its messages,
        because the fake stands in for the socket, as it does for sample(); the file must not exist is the
        engine's own check inside _capture. The duration must be given: on a ring that stays silent a capture
        with no duration waits for traffic that never comes (the fake says so)."""
        self.calls.append(('packet', ifname))
        self.model('packet_ring')
        if not isinstance(path, str) or not os.path.isabs(path) or '\0' in path:
            raise CaptureError('invalid_argument', 'path must be an absolute path, not %r' % (path,))
        if format not in _pcap.FORMATS:
            raise CaptureError('invalid_argument', 'format must be one of %s, not %r'
                               % (', '.join(_pcap.FORMATS), format))
        for name, value, least in (('snaplen', snaplen, 1), ('duration_ms', duration_ms, 1),
                                   ('max_frames', max_frames, 1), ('max_bytes', max_bytes,
                                                                   _session._MIN_FILE_BYTES)):
            if value is not None:
                _session._whole(name, value, least)
        if duration_ms is None and max_frames is None and max_bytes is None:
            raise CaptureError('invalid_argument', 'a capture needs a bound: give at least one of duration_ms, '
                               'max_frames and max_bytes')
        if duration_ms is None:
            raise CaptureError('invalid_argument', 'the fake hears nothing: a capture over it needs a '
                               'duration_ms, or it waits for traffic that never comes')
        if info is not None:
            try:
                if not isinstance(info, dict):
                    raise ValueError('info must be a dict of text to text, not %r' % (info,))
                _pcap.describe(info)
            except ValueError as error:
                raise CaptureError('invalid_argument', str(error)) from None
        self._engine_checks(ifname)
        fk = FakeKernel()
        return _session._capture(fk, path, format, snaplen, duration_ms, max_frames, max_bytes, info, fk.clock)

    def inject(self, ifname, buffers, count, interval_ms, deadline, timestamp=False):
        """The real sending loop (transport_linux.run_inject) over a scripted kernel: time stands still except
        for the loop's own waits, so pacing and elapsed are exact; the world key inject_enobufs makes that many
        sends refuse with ENOBUFS first, and each accepted frame counts in the interface's tx_packets. The
        answer carries the transport's report too: this world's kernel takes PACKET_QDISC_BYPASS and has a
        TPACKET_V2 transmit ring, so qdisc_bypass is True and a plan the real transport would put on the ring
        answers path 'ring' — the loop underneath is the shared run_inject either way."""
        self.calls.append(('packet', ifname))
        self.model('packet_inject')
        if self.w.get('inject_error'):             # the send itself fails: a netdev gone, a ring that
            raise TransportError(self.w['inject_error'], 'the fake kernel refused the send outright')  # cannot be mapped
        clock = [0.0]
        enobufs = [self.w.get('inject_enobufs', 0)]
        sent = []

        def send(buf):
            if enobufs[0]:
                enobufs[0] -= 1
                raise OSError(errno.ENOBUFS, os.strerror(errno.ENOBUFS))
            sent.append(bytes(buf))
            stats = self.w.setdefault('tx_stats', {}).setdefault(ifname, {'tx_packets': 0, 'tx_dropped': 0})
            stats['tx_packets'] += 1

        def wait(seconds):                        # the scripted clock stands still except for the loop's waits
            clock[0] += seconds

        def nap(seconds):
            clock[0] += seconds

        res = transport_linux.run_inject(send, wait, lambda: clock[0], nap, ifname, list(buffers), count,
                                         interval_ms, deadline - _time.monotonic())
        res['path'] = ('ring' if not timestamp and transport_linux.use_ring(count, len(buffers), interval_ms)
                       else 'send')
        res['qdisc_bypass'] = True
        if timestamp:
            # the kernel's error queue of the sending socket, read by the real reader: one SCM_TSTAMP_SND report
            # per accepted frame, keyed from 0, its stamp on the host's realtime clock; the world key
            # tx_stamps_missing leaves that many (the last ones: frames the driver dropped before the submit) out
            queue = []
            now = _time.time_ns()
            for k in range(max(0, res['sent'] - self.w.get('tx_stamps_missing', 0))):
                ns = now + k * 1000
                queue.append((b'', [(1, 37, struct.pack('@llllll', ns // 10**9, ns % 10**9, 0, 0, 0, 0)),
                                    (263, 16, struct.pack('=IBBBBII', errno.ENOMSG, 4, 0, 0, 0, 0, k))], 0, None))

            def recvmsg():
                if not queue:
                    raise OSError(errno.EAGAIN, os.strerror(errno.EAGAIN))
                return queue.pop(0)
            res['tx_times_ns'] = transport_linux.TxStamps(recvmsg).finish(res['sent'], lambda: clock[0], nap,
                                                                          clock[0] + 1.0)
        # the host-clock stamps of the accepted sends: the fake's send completes when inject returns; the
        # world's inject_send_span (seconds from now to the first send, seconds from it to the last)
        # shapes them the way a real backpressure wait would - monitor.exchange anchors its window here
        if res['sent']:
            span = self.w.get('inject_send_span') or (0.0, 0.0)
            base = _time.monotonic()
            res['first_send_ns'] = int(round((base + span[0]) * 1e9))
            res['last_send_ns'] = int(round((base + span[0] + span[1]) * 1e9))
        else:
            res['first_send_ns'] = res['last_send_ns'] = None
        self.sent.append({'inject': ifname, 'buffers': sent, 'bytes': res['bytes']})
        self._echo(ifname, list(buffers), res['sent'])
        return res

    def _echo(self, ifname, buffers, accepted):
        """What a hearing radio hands back: if the world says self_rx, every frame the kernel accepted arrives
        again, byte for byte, in every stream opened on IFNAME before the send, stamped with the host's clock;
        then the scripted answers of with_exchange_replies, each delivered behind the host clock at its own
        offset from the send. Whether a radio hears its own transmission is a property of the radio, so the
        default world is silent about it, like the recording. The block is retired so the next poll finds it,
        as the kernel's retire timer would."""
        replies = self.w.get('exchange_replies', [])
        echo = bool(self.w.get('self_rx'))
        if not accepted or not (echo or replies):
            return
        now = _time.time_ns()
        for name, fk in self.streams:
            if name != ifname:
                continue
            if echo:
                for k in range(accepted):
                    fk.deliver(bytes(buffers[k % len(buffers)]), sec=now // 10**9, nsec=now % 10**9)
            for data, off in replies:
                t = now + off
                fk.deliver(_RX_HEADER + bytes(data), sec=t // 10**9, nsec=t % 10**9)
            fk.tick()

    # the packet socket: an open capture the caller reads, over a fake kernel that echoes what is injected
    def stream(self, ifname, store='full'):
        """An open capture over the same fake kernel monitor.sample and monitor.capture use, with one
        difference: this one hears. Everything injected on the same interface after the stream opens is echoed
        into it (self-RX, the same bytes with the host clock stamped on them), and so is every scripted answer
        of with_exchange_replies. Empty waits cost real time here: an op's window runs on the host's clock
        and this ring must not outpace it."""
        self.calls.append(('packet', ifname))
        self.model('packet_ring')
        self._engine_checks(ifname)
        fk = FakeKernel()
        real_poll = fk._poll

        def paced_poll(timeout_ms):
            ready = real_poll(timeout_ms)
            if ready == 0:
                _time.sleep(timeout_ms / 1000.0)      # an empty slice waits on the real clock, as the kernel's does
            return ready

        fk._poll = paced_poll
        cap = _session._open(fk, store, block_bytes=_session._CAPTURE_RING['block_bytes'],
                             blocks=_session._CAPTURE_RING['blocks'], retire_ms=_session._CAPTURE_RING['retire_ms'],
                             clock=fk.clock)
        self.streams.append((ifname, fk))
        return cap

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


# the driver's channel plan rows and its user-hint parameter, under the names the catalog's x-regplan gives them
# (rule C3 holds each to the facts or api/pending.json)
PLAN_ROWS = tuple(_M.catalog['x-regplan'][r]['counter'] for r in ('chplan', 'country'))
USER_HINT_FILE = SYS_MODULE + '/parameters/' + _M.catalog['x-regplan']['user_hint']['param']


def with_plan_rows(w, chplan, plans, country='', follow='running', user_hint='1', lag=2):
    """W whose module has the plan rows (owed: reg_plan_rows): ethtool -S reg_chplan and reg_country of the
    adapter's netdev (country = first letter * 256 + second, 0 for a plan chosen by ID) and the parameter
    rtw_regd_user_hint. PLANS: {country: plan id} the driver has. FOLLOW:
    running, suspended (the change is owed until resume) or locked (EEPROM-enforced plan)."""
    code = ord(country[0]) * 256 + ord(country[1]) if country else 0
    w['plan'] = {'chplan': chplan, 'country': code, 'load': (chplan, code), 'plans': dict(plans), 'follow': follow,
                 'lag': lag, 'pending': None, 'reads': 0, 'owed': None}
    w['files'][USER_HINT_FILE] = user_hint + '\n'
    return w


def with_second_adapter(w, drop_commands=()):
    """W with a second adapter of this driver (owed: second_adapter): no two were ever present to record, so it is
    the recorded adapter again, DERIVED from the split wiphy dump and the interface dump (provenance: the same
    fixtures as the first), under a wiphy index, phy name, ifindex and ifname no other wiphy or interface of W has,
    and a locally administered MAC. DROP_COMMANDS removes supported commands from it alone (wiphy_variant).
    Returns (W, phy name, ifname) of the second adapter."""
    idx = max(w['wiphys']) + 1
    names = set(p['name'] for p in w['wiphys'].values())
    while 'phy%d' % idx in names:
        idx += 1
    phy = 'phy%d' % idx
    w['wiphys'][idx] = {'name': phy, 'recorded': True, 'derived_from': WIPHY,
                        'edits': {'drop_commands': list(drop_commands)} if drop_commands else {},
                        'txpower': copy.deepcopy(w['wiphys'][WIPHY]['txpower'])}
    pdir = '/sys/class/ieee80211/' + phy
    w['files'][pdir + '/device/driver/module'] = SYS_MODULE
    w['files'][pdir + '/device/driver'] = w['files'][PHYDIR + '/device/driver']
    first = w['ifaces']['wlan0']
    ifindex = max(i['ifindex'] for i in w['ifaces'].values()) + 1
    n = 1
    while 'wlan%d' % n in w['ifaces']:
        n += 1
    octets = [int(x, 16) for x in first['mac'].split(':')]
    octets[0] = (octets[0] | 0x02) & ~0x01      # locally administered, unicast
    octets[-1] ^= 0x01                          # never the first adapter's address
    w['ifaces']['wlan%d' % n] = dict(first, ifindex=ifindex, wiphy=idx,
                                     mac=':'.join('%02x' % x for x in octets))
    return w, phy, 'wlan%d' % n


def with_stations(w, ifname, stations):
    """W whose IFNAME has STATIONS ({mac: NL80211_STA_INFO_* attributes, as the codec decodes them}) in its
    station dump (owed: station_dump): no station dump was recorded yet."""
    w.setdefault('stations', {})[ifname] = dict(stations)
    return w


class FakeScanEvents(object):
    """A scan subscription: wait() answers the outcome the trigger left ('done', 'aborted'; None: the deadline
    passed with neither)."""

    def __init__(self):
        self.outcome = None
        self.closed = False
        self.waited = None

    def wait(self, deadline):
        self.waited = deadline
        return self.outcome

    def close(self):
        self.closed = True


class FakeFrameTx(object):
    """A frame transmit socket: request() is the transport's model of NL80211_CMD_FRAME, status() answers the TX
    status the model left for a cookie and interface (None: the deadline passed with none); closed says close()
    ran. It joins the mlme group as it opens (FakeTransport.frame_tx), so before its first frame."""

    def __init__(self, transport):
        self.t = transport
        self.closed = False
        self.statuses = {}
        self.waited = []

    def request(self, cmd, attrs, deadline):
        assert not self.closed, 'fake: a request on a closed frame transmit socket'
        return self.t._frame(self, cmd, attrs)

    def status(self, cookie, ifindex, deadline):
        assert not self.closed, 'fake: a wait on a closed frame transmit socket'
        self.waited.append((cookie, ifindex))
        return self.statuses.get((cookie, ifindex))

    def close(self):
        self.closed = True


def with_frame_tx(w, outcome, others=()):
    """W whose next frame sent with NL80211_CMD_FRAME ends OUTCOME (owed: mgmt_tx): acked, not_acked, no_status (no
    TX status before the deadline), or the kernel's refusal ebusy, enotconn, einval; OTHERS, (cookie, ifindex,
    acked) triples, are TX status events of other frames the socket also hears."""
    w['frame_tx'] = {'outcome': outcome, 'others': list(others)}
    return w


def with_scan(w, ifname, outcome):
    """W whose IFNAME's next scan ends OUTCOME (owed: scan_run): done, aborted, timeout (no end event before the
    deadline), busy (EBUSY to the trigger) or eperm (the driver's -1 to the trigger)."""
    w.setdefault('scan', {})[ifname] = outcome
    return w


class FakeEvents(object):
    """A multicast subscription: next() answers the scripted (t_ms, datagram bytes | 'overrun') entries in
    order, moving its clock to each entry's t_ms (its clock starts at the real monotonic_ns when the subscription
    opens, so a deadline built from time.monotonic() stays comparable); an entry due after the deadline stays
    unread, and an exhausted script moves the clock to the deadline and answers None. The op decodes the
    messages with codec and checks them against family, as it does with the real subscription."""

    codec = _nl80211.Codec(_M)   # the codec of the same manifest the fake answers netlink from
    family = 0x1c                # the family id the test datagrams carry (the kernel assigns it at boot)

    def __init__(self, script, start_ns=None, box=None):
        self.script = list(script)
        # BOX: the clock this subscription shares with the other subscriptions of one transport ({'t0', 'now'}),
        # so two subscriptions of one watch read one time line
        if box is None:
            t0 = _time.monotonic_ns() if start_ns is None else start_ns
            box = {'t0': t0, 'now': t0}
        self.box = box
        self._t0 = box['t0']
        self.closed = False
        self.asked = 0

    @property
    def now_ns(self):
        return self.box['now']

    @now_ns.setter
    def now_ns(self, v):
        self.box['now'] = v

    def due_ns(self):
        """When the next scripted entry arrives (nanoseconds of the shared clock), or None when none is left."""
        return self._t0 + self.script[0][0] * 10 ** 6 if self.script else None

    def clock(self):
        return self.now_ns

    def next(self, deadline_ns):
        self.asked += 1
        assert self.asked < 10000, 'the op spins: it asks for events and never waits'
        if not self.script:
            self.now_ns = max(self.now_ns, deadline_ns)
            return None
        t_ms, payload = self.script[0]
        if self._t0 + t_ms * 10 ** 6 > deadline_ns:
            self.now_ns = max(self.now_ns, deadline_ns)  # the datagram arrives after the deadline: unread
            return None
        self.script = self.script[1:]
        self.now_ns = self._t0 + t_ms * 10 ** 6
        return 'overrun' if payload == 'overrun' else list(_nl80211.messages(payload))

    def close(self):
        self.closed = True


def with_events(w, entries):
    """W whose next multicast subscription answers ENTRIES, (t_ms, datagram bytes | 'overrun') pairs (owed:
    events_watch): no mlme datagram was ever recorded."""
    w['events_watch'] = list(entries)
    return w


def with_link_events(w, entries):
    """W whose next rtnetlink link subscription answers ENTRIES, (t_ms, datagram bytes | 'overrun') pairs (owed:
    events_watch): no link datagram was ever recorded."""
    w['link_events'] = list(entries)
    return w


def with_bsses(w, ifname, bsses):
    """W whose IFNAME has BSSES (a list of NL80211_BSS_* attributes, as the codec decodes them) in its scan dump
    (owed: scan_dump): no scan dump was recorded yet."""
    w.setdefault('bsses', {})[ifname] = list(bsses)
    return w


def with_counter_reads(w, *reads):
    """W whose ethtool -S answers READS in turn ({name: value} over the base rows; the last one from then on):
    counters that move between two reads."""
    w['ethtool_reads'] = list(reads)
    return w


def with_link_down(w, *names):
    """W whose interfaces NAMES are down (rtnetlink)."""
    for n in names:
        w['ifaces'][n]['up'] = False
    return w


def with_live_gauges(w):
    """W whose adapter interface reports mon_fcsfail_if / mon_fcsfail_vif from the interfaces' state (the
    planned driver gauges), so a write is read back."""
    w['live_gauges'] = True
    return w


# the smallest radiotap header a received frame can carry: it_len 8, no fields, no flags
_RX_HEADER = struct.pack('<BBHI', 0, 0, 8, 0)


def with_exchange_replies(w, replies):
    """W whose fake monitor answers every accepted send on an interface a stream has open: each
    (802.11 bytes, offset_ns) of REPLIES arrives with the host's clock stamped offset_ns behind the send
    (negative: before it). monitor.exchange classifies by that stamp, so a test scripts what falls inside the
    window and what does not. The echo of the sent frames is separate (with_self_rx): answers say nothing
    about whether the radio hears itself."""
    w['exchange_replies'] = list(replies)
    return w


def with_self_rx(w):
    """W whose radio hears the frames it sends: every accepted send arrives back, byte for byte, in every
    stream opened on the interface before it (self-RX). The default world does not say this of itself: the
    recording hears nothing, and whether a radio hears its own transmission is exactly what self_rx reports."""
    w['self_rx'] = True
    return w


def with_connection(w):
    """W with its wpa_supplicant connected, through a network sta.connect added (owed: wpa_ctrl)."""
    w['daemons'][wpamodel.SUPPLICANT_SOCKET] = wpamodel.Supplicant(connected={
        'ssid': wpamodel.NETWORK, 'key_mgmt': 'WPA-PSK', 'psk': wpamodel.PASSPHRASE, 'id_str': 'rtl8814au'})
    return w
