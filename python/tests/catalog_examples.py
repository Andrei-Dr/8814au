# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The catalog's examples, generated: every example in api/openrpc.json is a call run through the SDK over the
adapter recorded in tests/fixtures/nl80211 (tests/fake.py), never a value typed by hand.

  python python/tests/catalog_examples.py --write   rewrite the `examples` of api/openrpc.json
  python python/tests/catalog_examples.py --check   exit 1 when they differ from what the runs give now

A recipe names the request, the state of the fake adapter, the params and the outcome its name promises; values
that depend on the adapter (the interface, a parameter, a frequency, a width) are taken from that adapter: its
recorded interface, the parameters the fake module exposes, and a channel the SDK itself accepts from the
adapter's adapter.capabilities answer. The result (or the refusal's code and hint) is what the SDK answered, and
a run whose outcome is not the promised one fails the generator. Each example's description (docs.source_text)
names the recordings the call replayed and the answers tests/owed.json still models, so a reader can tell a
recorded answer from a modeled one; rule C6 fails an example without it. An op the SDK does not implement yet
(api/pending.json) keeps the examples written for it, which state no adapter value, until it lands.
tests/test_catalog_examples.py fails on drift.
"""
import json
import os
import struct
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..', '..'))
CATALOG = os.path.join(ROOT, 'api', 'openrpc.json')
for p in (os.path.join(ROOT, 'python', 'src'), HERE, os.path.join(ROOT, 'tools', 'api-manifest')):
    if p not in sys.path:
        sys.path.insert(0, p)

import docs  # noqa: E402  (rule C6 reads the descriptions this file writes)
import fake  # noqa: E402
import wpamodel  # noqa: E402
import rtl8814au  # noqa: E402,F401  (registers the ops)
from rtl8814au import ops  # noqa: E402
from rtl8814au import _nl80211  # noqa: E402  (tlv: the example's mlme datagram is built as the kernel sends it)
from rtl8814au._capture import _impl as capture_impl  # noqa: E402
from rtl8814au.manifest import load  # noqa: E402

GENERATED, WRITTEN = docs.GENERATED, docs.WRITTEN
M = load()
OK = 'ok'


class ExampleError(Exception):
    pass


def recorded_iface():
    """The adapter's own interface, as the recording names it (this driver's wiphy, not a vif)."""
    names = [n for n, i in fake.world()['ifaces'].items() if i['wiphy'] == fake.WIPHY and not i.get('vif')]
    if len(names) != 1:
        raise ExampleError('the recorded adapter has %d interfaces of its own, not one' % len(names))
    return names[0]


IF = recorded_iface()

# a made-up probe request (the fixtures' locally administered addresses, an empty frame body)
PROBE_FRAME = '40003c00ffffffffffff02000000000102000000000100000000'
# iface.send_frame's placeholder: opaque filler past its first two octets, which name a management subtype the
# modeled wiphy lists; its examples are refusals made before the send, so no answer about these bytes is shown
OPAQUE_FRAME = 'd000' + 'ee' * 30


def a_parameter():
    """The first parameter of api/params.json (by name) the fake module exposes in sysfs."""
    files = set(os.path.basename(f) for f in fake.world()['files'] if '/parameters/' in f)
    names = sorted(p['name'] for p in M.params['params'] if p['name'] in files and p['name'] != 'rtw_api')
    if not names:
        raise ExampleError('the fake module exposes no parameter of api/params.json')
    return names[0]


def a_parameter_value(live):
    """(name, value) of the first parameter (by name) the fake module exposes whose api/params.json live flag is
    LIVE, with the value params.read answers for it; one that is not live is also read only at load (not
    read_after_load), so it is a setting the module takes when it loads (rtw_api, read after load, is not)."""
    env, _, _ = run('params.read', {}, lone())
    if not env['ok']:
        raise ExampleError('params.read over the fake: %s' % env['error']['code'])
    for x in sorted(env['result']['params'], key=lambda x: x['name']):
        if x.get('live') is live and (live or x.get('read_after_load') is False):
            return x['name'], x['value']
    raise ExampleError('the fake module exposes no parameter with live %s' % live)


def alone(w):
    """W without the other driver's adapter (foreign_wiphy), so a run models no answer it does not need."""
    for k in [k for k, v in w['wiphys'].items() if k != fake.WIPHY]:
        del w['wiphys'][k]
    for k in [k for k, v in w['ifaces'].items() if v['wiphy'] != fake.WIPHY]:
        del w['ifaces'][k]
    return w


def lone(**kw):
    return alone(fake.world(**kw))


def station(w):
    w['ifaces'][IF]['iftype'] = fake.IFTYPE['station']
    return w


def joined(w):
    """W whose station interface has joined an AP: the peer as this driver fills it (rtw_cfg80211_fill_sta_info:
    signal, inactive and connected time, bytes, packets, retries and failures, both rates, the chains' signal, the
    flags and the AP's beacon parameters)."""
    flag = dict((n, v) for n, v in M.enums['nl80211_sta_flags'])

    def bits(*names):
        return sum(1 << flag['NL80211_STA_FLAG_' + n] for n in names)
    sta = 'NL80211_STA_INFO_'
    rate = 'NL80211_RATE_INFO_'
    return fake.with_stations(station(w), IF, {'02:00:00:00:01:01': {
        sta + 'SIGNAL': -41, sta + 'INACTIVE_TIME': 120, sta + 'RX_PACKETS': 1000, sta + 'TX_PACKETS': 900,
        sta + 'TX_RETRIES': 12, sta + 'TX_FAILED': 3,
        sta + 'TX_BITRATE': {rate + 'BITRATE32': 8667, rate + 'BITRATE': 8667, rate + 'VHT_MCS': 9,
                             rate + 'VHT_NSS': 2, rate + '80_MHZ_WIDTH': True, rate + 'SHORT_GI': True},
        sta + 'CONNECTED_TIME': 3600,
        sta + 'RX_BYTES': 123456, sta + 'RX_BYTES64': 123456, sta + 'TX_BYTES': 654321, sta + 'TX_BYTES64': 654321,
        sta + 'RX_BITRATE': {rate + 'BITRATE32': 3900, rate + 'BITRATE': 3900, rate + 'VHT_MCS': 9,
                             rate + 'VHT_NSS': 1, rate + '80_MHZ_WIDTH': True},
        sta + 'BSS_PARAM': {'NL80211_STA_BSS_PARAM_SHORT_SLOT_TIME': True, 'NL80211_STA_BSS_PARAM_DTIM_PERIOD': 3,
                            'NL80211_STA_BSS_PARAM_BEACON_INTERVAL': 100},
        sta + 'CHAIN_SIGNAL': {0: -40, 1: -43},
        sta + 'STA_FLAGS': struct.pack('=II', bits('AUTHORIZED', 'AUTHENTICATED', 'ASSOCIATED', 'WME', 'MFP'),
                                       bits('AUTHORIZED', 'AUTHENTICATED', 'ASSOCIATED', 'WME'))}})


def scanned(w):
    """W whose station interface has scanned near one AP of the test SSID: the entry as cfg80211 puts it for a
    beacon the driver informed (rtw_cfg80211_inform_bss: SSID, supported rates, DS parameter set)."""
    ssid = b'rtl8814au-test'
    ies = b'\x00' + bytes([len(ssid)]) + ssid + b'\x01\x04\x82\x84\x8b\x96' + b'\x03\x01\x06'
    b = 'NL80211_BSS_'
    return fake.with_bsses(station(w), IF, [{
        b + 'BSSID': '02:00:00:00:02:01', b + 'FREQUENCY': 2437, b + 'TSF': 123456789, b + 'BEACON_INTERVAL': 100,
        b + 'CAPABILITY': 0x0411, b + 'INFORMATION_ELEMENTS': ies, b + 'BEACON_IES': ies, b + 'BEACON_TSF': 123456789,
        b + 'SIGNAL_MBM': -4100, b + 'SEEN_MS_AGO': 800, b + 'LAST_SEEN_BOOTTIME': 5000000000}])


def linked(w):
    """W whose station interface is associated with the AP it scanned: that scan entry carries the status cfg80211
    puts on the BSS of the link, and the AP's station entry is the joined peer's, under the AP's BSSID."""
    w = joined(scanned(w))
    b = w['bsses'][IF][0]
    b['NL80211_BSS_STATUS'] = M.value('nl80211_bss_status', 'NL80211_BSS_STATUS_ASSOCIATED')
    w['stations'][IF] = {b['NL80211_BSS_BSSID']: list(w['stations'][IF].values())[0]}
    return w


def down(w):
    w['ifaces'][IF]['up'] = False
    return w


def hears(w):
    w['self_rx'] = True
    return w


def watched(w):
    """W whose next mlme subscription answers one disconnect of the adapter at time 0 (owed: events_watch, modeled:
    no mlme datagram was ever recorded). The answer is deterministic: the fake clock reads the event at the moment
    the watch opens, so t_ms and elapsed_ms are 0 on every host."""
    a = lambda n: M.value('nl80211_attrs', n)
    i = w['ifaces'][IF]
    attrs = (_nl80211.tlv(a('NL80211_ATTR_WIPHY'), struct.pack('=I', i['wiphy']))
             + _nl80211.tlv(a('NL80211_ATTR_IFINDEX'), struct.pack('=I', i['ifindex']))
             + _nl80211.tlv(a('NL80211_ATTR_DISCONNECTED_BY_AP'), b''))
    body = struct.pack('=BBxx', M.value('nl80211_commands', 'NL80211_CMD_DISCONNECT'), 1) + attrs
    # 0x1c: nl80211's generic netlink family id on the hosts the fake stands for (the kernel assigns it at boot)
    datagram = struct.pack('=IHHII', 16 + len(body), 0x1c, 0, 0, 0) + body
    return fake.with_events(w, [(0, datagram)])


def this_module(w):
    """W as the module of this tree answers: with the fcsfail gauges (catalog x-gauges) when its stat table
    (api/counters.json) has them, so a monitor flag's effect is read back as that module reports it."""
    have = set(c['name'] for c in M.counters['counters'])
    return fake.with_live_gauges(w) if set(M.catalog['x-gauges'].values()) <= have else w


def ampdu(w):
    """W whose monitor interface counts A-MPDUs between two reads (the rx_mon_ampdu rows and the fcsfail
    gauges): 1,000 first MPDUs with 3,000 matches behind them, and 30 MPDUs in 12 runs that matched none."""
    zero = {'rx_mon_ampdu_head': 5000, 'rx_mon_ampdu_hit': 15000, 'rx_mon_ampdu_orphan': 40,
            'rx_mon_ampdu_orphan_burst': 4, 'mon_fcsfail_if': 0, 'mon_fcsfail_vif': 0}
    later = dict(zero, rx_mon_ampdu_head=6000, rx_mon_ampdu_hit=18000, rx_mon_ampdu_orphan=70,
                 rx_mon_ampdu_orphan_burst=16)
    return fake.with_counter_reads(w, zero, later)


def tele(w):
    """W as the module of this tree answers while its phydm tick runs: the ethtool telemetry rows, with one
    tick's computed values (a busy channel: some false alarms, a few bad CRCs, an offset the driver averaged
    under -3 kHz, handed over as ethtool hands a signed row over: two's complement in a u64)."""
    from rtl8814au.op_counters import TELE_ORDER
    tick, vals = 41, {}
    for i, n in enumerate(TELE_ORDER):
        vals[n] = 100 * tick + i
    vals.update({'fa_cck': 800, 'fa_ofdm': 400, 'cca_cck': 200, 'cca_ofdm': 100,
                 'crc_ok_cck': 900, 'crc_err_cck': 100, 'crc_ok_ofdm': 950, 'crc_err_ofdm': 50,
                 'crc_ok_ht': 90, 'crc_err_ht': 10, 'crc_ok_vht': 80, 'crc_err_vht': 20,
                 'crc_ok_all': 2065, 'crc_err_all': 185,
                 'edcca_on': 1, 'nhm_ratio': 7, 'nhm_period': 500, 'clm_ratio': 23,
                 'clm_result': 2500, 'clm_period': 10000, 'phydm_tick': tick,
                 'phydm_tick_ns': 2000000000 * tick, 'phydm_period_ms': 2000,
                 'phydm_inits': 0, 'phydm_ticked': 1, 'phydm_fa_fresh': 1,
                 'cfo_khz': (1 << 64) - 3000, 'cfo_crystal_cap': 126, 'cfo_adjusted': 1})
    # the rows the record keeps narrow (u8, one tick's small state): their example values are possible ones
    vals.update({'nhm_igi': 94, 'nhm_sum': 118, 'nhm_stamp': 33, 'nhm_incl_cca': 1, 'nhm_incl_txon': 0,
                 'nhm_divider': 2, 'clm_stamp': 44})
    for k in range(12):
        vals['nhm_bin_%02d' % k] = 12 - k
    for k in range(11):
        vals['nhm_th_%02d' % k] = 90 - 3 * k
    w['ethtool']['names'] += list(TELE_ORDER)
    w['ethtool']['values'] += [vals[n] for n in TELE_ORDER]
    w['files']['/proc/uptime'] = '84.00 66.00\n'  # two seconds after that tick: fresh
    return w


def no_daemons(w):
    w['daemons'] = {}
    return w


def associated(w):
    """W with its wpa_supplicant connected to the modeled network (owed: wpa_ctrl), through a network sta.connect
    added."""
    net = {'ssid': wpamodel.NETWORK, 'key_mgmt': 'WPA-PSK', 'psk': wpamodel.PASSPHRASE, 'id_str': 'rtl8814au'}
    w['daemons'][wpamodel.SUPPLICANT_SOCKET] = wpamodel.Supplicant(connected=net)
    return w


def content_key(fx):
    return json.dumps(fx, sort_keys=True)


def fixture_paths(directory):
    """{content key: path under DIRECTORY} of every recording, state subdirectories included; two files with one
    content cannot be told apart, so they are an error."""
    out = {}
    for rel in sorted(docs.fixture_files(directory)):
        with open(os.path.join(directory, *rel.split('/')), encoding='utf-8') as f:
            key = content_key(json.load(f))
        if key in out:
            raise ExampleError('%s and %s hold the same recording' % (out[key], rel))
        out[key] = rel
    return out


PATHS = fixture_paths(os.path.join(ROOT, docs.FIXTURES))


def run(op, params, w, allow=(), dry_run=False):
    """OP called with PARAMS over the fake world W: (envelope, recordings the call replayed, answers modeled).

    The host clock of an example run is virtual: it stands still except for the SDK's own sleeps (whole
    nanoseconds, no drift). An example must answer the same on every host and in every run, and an op that
    waits (monitor.exchange listens a window) would otherwise pin a wall-clock timestamp and a deadline
    verdict that move run to run."""
    t = fake.FakeTransport(w)  # built before the count: its own setup replays the interface dump
    t.modeled.clear()
    used = []
    replay = fake.REC.replay

    def note(fx):
        used.append(PATHS[content_key(fx)])
        return replay(fx)
    fake.REC.replay = note
    # Whether this host built the optional C capture helper is a fact of the host, not of the recorded adapter:
    # the runs see the pure-Python engine every install has, so the examples read the same on every host.
    installed = capture_impl._installed
    capture_impl._installed = lambda: None
    mono, time_ns, sleep = time.monotonic, time.time_ns, time.sleep
    v_now = [1000 * 10 ** 9]                        # the virtual monotonic clock, in whole nanoseconds
    epoch0 = 1765238400 * 10 ** 9                   # the fake kernel's epoch: stamps of send and receive agree

    def restore():
        time.monotonic, time.time_ns, time.sleep = mono, time_ns, sleep
    time.monotonic = lambda: v_now[0] / 10 ** 9
    time.time_ns = lambda: epoch0 + v_now[0]
    time.sleep = lambda s: v_now.__setitem__(0, v_now[0] + int(round(s * 10 ** 9)))
    try:
        env = ops.Caller(M, ops.REGISTRY, t).call(op, dict(params), allow=allow, dry_run=dry_run)
    finally:
        fake.REC.replay = replay
        capture_impl._installed = installed
        restore()
    return env, sorted(set(used)), sorted(t.modeled)


def channel_choice(caps, accepts):
    """A channel from the adapter's own bands that the SDK accepts (ACCEPTS(freq, width) asks it, as a dry run):
    the widest width first, then the band, then the first frequency neither disabled nor flagged. Also a
    frequency no band lists, a disabled one of that band, and a width wider than that band offers."""
    bands = caps['bands']
    order = sorted(((w, b) for b in bands for w in bands[b]['widths']), key=lambda x: (-x[0], x[1]))
    for width, band in order:
        b = bands[band]
        for f in b['freqs']:
            if f in b['disabled'] or str(f) in b['flags'] or not accepts(f, width):
                continue
            listed = set(x for v in bands.values() for x in v['freqs'] + v['disabled'])
            return {'freq': f, 'width': width, 'band': band,
                    'unlisted': next(x for x in range(f + 1, f + 1000) if x not in listed),
                    'disabled': b['disabled'][0] if b['disabled'] else None,
                    'too_wide': 2 * max(b['widths'])}
    raise ExampleError('adapter.capabilities lists no channel the SDK accepts')


def recipes():
    """(op, example name, world, params, allow, outcome its name promises: OK, an error code, or None)."""
    caps, _, _ = run('adapter.capabilities', {'adapter': fake.PHY}, lone())
    if not caps['ok']:
        raise ExampleError('adapter.capabilities over the recording: %s' % json.dumps(caps['error']))

    def accepts(freq, width):
        env, _, _ = run('iface.set_channel', {'ifname': IF, 'freq': freq, 'width': width}, lone(), dry_run=True)
        return env['ok']
    ch = channel_choice(caps['result'], accepts)
    reg, _, _ = run('reg.get', {}, lone())
    if not reg['ok']:
        raise ExampleError('reg.get over the fake: %s' % json.dumps(reg['error']))
    live, cold = a_parameter_value(True), a_parameter_value(False)
    on = {'ifname': IF, 'freq': ch['freq'], 'width': ch['width']}
    out = [
        ('driver.identity', 'the module, loaded', lone(), {}, (), OK),
        ('driver.doctor', 'a process without privileges', lone(caps=()), {}, (), OK),
        ('ops.list', 'the read ops, for a process without privileges', lone(caps=()), {'safety': 'read'}, (), OK),
        ('manifest.get', 'the versions', lone(), {}, (), OK),
        ('adapter.list', 'an adapter of this driver beside one of another', fake.world(), {}, (), OK),
        ('adapter.capabilities', 'what the adapter offers now', lone(), {'adapter': fake.PHY}, (), OK),
        ('iface.list', "the adapter's interface", lone(), {}, (), OK),
        ('iface.info', 'a monitor interface', lone(), {'ifname': IF}, (), OK),
        ('counters.read', 'the counters of an interface', lone(), {'ifname': IF}, (), OK),
        ('counters.telemetry', "one tick's telemetry of an interface", tele(lone()), {'ifname': IF}, (), OK),
        ('counters.watch', 'two seconds of a monitor interface receiving A-MPDUs', ampdu(lone()),
         {'ifname': IF, 'duration_ms': 2000}, (), OK),
        ('counters.watch', 'a gauge named as a counter', this_module(lone()), {'ifname': IF, 'duration_ms': 10,
                                                               'names': ['mon_fcsfail_if']},
         (), 'invalid_argument'),
        ('station.list', 'a station joined to an AP', joined(lone()), {'ifname': IF}, (), OK),
        ('scan.results', 'one AP a scan found', scanned(lone()), {'ifname': IF}, (), OK),
        ('station.link', 'a station associated with an AP', linked(lone()), {'ifname': IF}, (), OK),
        ('station.link', 'a monitor interface, linked to nothing', lone(), {'ifname': IF}, (), OK),
        # the time a scan takes is the machine's, so an answer would differ on each run: the example is a refusal
        ('scan.run', 'a station interface whose link is down', down(station(lone())), {'ifname': IF},
         ('transmit',), 'wrong_state'),
        ('iface.set_mac', 'a new address on a down interface', down(lone()),
         {'ifname': IF, 'mac': '02:00:00:00:10:01'}, ('disruptive',), OK),
        # the recorded wiphy dump is of a module before rtw_api 1.5, which published cfg80211's defaults (7/4,
        # RTS off) and programmed none of them: the example is that module's answer, not one of this tree
        ('adapter.wiphy_params', 'a module before rtw_api 1.5: cfg80211\'s defaults, never programmed',
         lone(rtw_api='1.4'), {'adapter': IF}, (), OK),
        ('adapter.set_wiphy_params', 'a station\'s retry limits and RTS off', lone(),
         {'adapter': IF, 'retry_short': 48, 'retry_long': 48, 'rts_threshold': 'off'}, (), OK),
        ('iface.set_bitrates', 'OFDM rates only on 2.4 GHz', fake.with_band_rates(lone()),
         {'ifname': IF, 'bands': {'2ghz': {'legacy': [6, 12, 24, 54]}}}, (), OK),
        ('iface.set_power_save', 'power save off on a station', station(lone()), {'ifname': IF, 'enabled': False},
         (), OK),
        ('params.read', 'one parameter', lone(), {'names': [a_parameter()]}, (), OK),
        ('monitor.profile', 'the module of this tree', this_module(lone()), {'ifname': IF}, (), OK),
        ('monitor.profile', 'a module that reports no rtw_api', lone(rtw_api=None), {'ifname': IF}, (), OK),
        ('monitor.sample', 'on a station interface', station(lone()), {'ifname': IF}, (), 'wrong_state'),
        ('monitor.sample', 'a monitor interface whose link is down', down(lone()), {'ifname': IF}, (),
         'wrong_state'),
        ('monitor.capture', 'on a station interface', station(lone()),
         {'ifname': IF, 'path': '/var/tmp/capture.pcapng', 'duration_ms': 10000}, (), 'wrong_state'),
        ('monitor.capture', 'a monitor interface whose link is down', down(lone()),
         {'ifname': IF, 'path': '/var/tmp/capture.pcapng', 'duration_ms': 10000}, (), 'wrong_state'),
        ('iface.send_frame', 'a monitor interface', fake.with_frame_types(lone()),
         {'ifname': IF, 'frame': OPAQUE_FRAME}, ('transmit',), 'wrong_state'),
        ('iface.send_frame', 'a station interface whose link is down', down(fake.with_frame_types(station(lone()))),
         {'ifname': IF, 'frame': OPAQUE_FRAME}, ('transmit',), 'wrong_state'),
        ('iface.send_frame', 'a wait on a wiphy without off-channel transmit', fake.with_frame_types(station(lone())),
         {'ifname': IF, 'frame': OPAQUE_FRAME, 'wait_ms': 20}, ('transmit',), 'unsupported'),
        ('monitor.inject', 'on a station interface', station(lone()), {'ifname': IF, 'frames': [PROBE_FRAME]},
         ('transmit',), 'wrong_state'),
        ('monitor.inject', 'a monitor interface whose link is down', down(lone()),
         {'ifname': IF, 'frames': [PROBE_FRAME]}, ('transmit',), 'wrong_state'),
        ('monitor.inject', 'a probe request, once, asking no ACK', lone(),
         {'ifname': IF, 'frames': [PROBE_FRAME], 'tx': {'no_ack': True}}, ('transmit',), OK),
        ('monitor.exchange', 'on a station interface', station(lone()), {'ifname': IF, 'frames': [PROBE_FRAME]},
         ('transmit',), 'wrong_state'),
        ('monitor.exchange', 'a monitor interface whose link is down', down(lone()),
         {'ifname': IF, 'frames': [PROBE_FRAME]}, ('transmit',), 'wrong_state'),
        ('monitor.exchange', 'a probe request, once, on an adapter that hears nothing', lone(),
         {'ifname': IF, 'frames': [PROBE_FRAME]}, ('transmit',), OK),
        ('monitor.exchange', 'a probe request, once, on an adapter that hears its own frames', hears(lone()),
         {'ifname': IF, 'frames': [PROBE_FRAME]}, ('transmit',), OK),
        ('link.set_state', 'take the link down', lone(), {'ifname': IF, 'up': False}, ('disruptive',), OK),
        ('iface.set_type', 'make a station interface a monitor (its link down first)', down(station(lone())),
         {'ifname': IF, 'iftype': 'monitor'}, ('disruptive',), OK),
        ('iface.set_monitor_flags', 'ask for frames with a bad FCS', this_module(lone()),
         {'ifname': IF, 'flags': ['fcsfail']}, (), None),
        ('iface.set_monitor_flags', 'clear the flags of a station interface', station(lone()),
         {'ifname': IF, 'flags': []}, (), 'wrong_state'),
        ('iface.set_channel', 'the widest width the adapter offers on a free channel', lone(), on, (), OK),
        ('iface.set_channel', 'a frequency the adapter does not list', lone(), dict(on, freq=ch['unlisted']), (),
         'invalid_argument'),
        ('iface.set_channel', 'a width wider than the band offers', lone(), dict(on, width=ch['too_wide']), (),
         'invalid_argument'),
        ('iface.set_channel', 'on a station interface', station(lone()), on, (), 'wrong_state'),
        ('iface.set_channel', 'a monitor interface whose link is down', down(lone()), on, (), 'wrong_state'),
        ('iface.add_monitor', 'a monitor vif beside the interface', lone(), {'adapter': fake.PHY, 'name': 'mon0'},
         (), OK),
        ('iface.add_monitor', 'a second monitor vif on the same adapter', lone(with_vif=True),
         {'adapter': fake.PHY, 'name': 'mon1'}, (), 'busy'),
        ('iface.del', 'delete the monitor vif', lone(with_vif=True), {'ifname': 'mon0'}, ('disruptive',), OK),
        ('iface.del', 'it is already gone', lone(), {'ifname': 'mon0'}, ('disruptive',), OK),
        ('iface.set_txpower', 'the automatic power', lone(), {'ifname': IF, 'mode': 'automatic'}, (), OK),
        ('reg.get', 'the domain in force', lone(), {}, (), OK),
        ('reg.set', 'the domain already in force', lone(), {'alpha2': reg['result']['global']['alpha2']},
         ('persistent',), OK),
        ('params.set', 'a live parameter, to the value it has', lone(), {'name': live[0], 'value': live[1]}, (), OK),
        ('params.set', 'a parameter read only at load time', lone(), {'name': cold[0], 'value': cold[1]}, (),
         'wrong_state'),
        ('sta.status', 'a station connected to a network', associated(lone()), {'ifname': IF}, (), OK),
        ('sta.status', 'no wpa_supplicant on the interface', no_daemons(lone()), {'ifname': IF}, (), 'unavailable'),
        ('ap.status', 'an access point with two clients', lone(), {'ifname': IF}, (), OK),
        ('sta.connect', 'join a WPA2 network', lone(),
         {'ifname': IF, 'ssid': wpamodel.NETWORK, 'security': 'wpa2-psk', 'passphrase': wpamodel.PASSPHRASE},
         ('disruptive',), OK),
        ('sta.connect', 'the network refuses the passphrase', lone(),
         {'ifname': IF, 'ssid': wpamodel.NETWORK, 'security': 'wpa2-psk', 'passphrase': 'not the passphrase'},
         ('disruptive',), 'invalid_argument'),
        ('sta.disconnect', 'leave the network sta.connect joined', associated(lone()), {'ifname': IF},
         ('disruptive',), OK),
        ('events.watch', 'a disconnect of the station, as the kernel reported it', watched(lone()),
         {'adapter': IF, 'duration_ms': 5000, 'max_events': 1}, (), OK),
        ('events.watch', 'the same kind named twice', lone(),
         {'adapter': IF, 'duration_ms': 5000, 'kinds': ['roam', 'roam']}, (), 'invalid_argument'),
    ]
    if ch['disabled'] is not None:
        at = [r[1] for r in out].index('a width wider than the band offers') + 1
        out.insert(at, ('iface.set_channel', 'a channel the adapter lists as disabled', lone(),
                        dict(on, freq=ch['disabled']), (), 'invalid_argument'))
    return out


def examples(cat):
    """{op: [example]} for every implemented op of CAT."""
    methods = dict((m['name'], m) for m in cat['methods'])
    out = {}
    for op, name, w, params, allow, promised in recipes():
        if op not in methods:
            raise ExampleError('recipe for %s, which the catalog does not have' % op)
        env, used, modeled = run(op, params, w, allow)
        got = OK if env['ok'] else env['error']['code']
        if promised is not None and got != promised:
            raise ExampleError('%s %r: the SDK answered %s, the example promises %s' % (op, name, got, promised))
        ex = {'name': name, 'description': docs.source_text(used, modeled),
              'params': [{'name': k, 'value': v} for k, v in params.items()]}
        if env['ok']:
            ex['result'] = {'name': methods[op]['result']['name'], 'value': env['result']}
        else:
            ex['x-error'] = {'code': env['error']['code'], 'hint': env['error']['hint']}
        out.setdefault(op, []).append(ex)
    return out


def render(text):
    """TEXT (api/openrpc.json) with every method's `examples` replaced by the generated ones, one per line; the
    rest of the file is kept byte for byte."""
    cat = json.loads(text)
    gen = examples(cat)
    pending = docs.pending_ops(ROOT)
    missing = sorted(m['name'] for m in cat['methods'] if m['name'] not in gen and m['name'] not in pending)
    if missing:
        raise ExampleError('no recipe for %s' % ', '.join(missing))
    method_indent = None
    lines = text.split('\n')
    out, i, op = [], 0, None
    while i < len(lines):
        line = lines[i]
        s = line.strip()
        if s == '"methods": [':
            method_indent = len(line) - len(line.lstrip()) + 4
        if method_indent is not None and s.startswith('"name": "') and len(line) - len(line.lstrip()) == method_indent:
            op = json.loads('{%s}' % s.rstrip(','))['name']
        if s.startswith('"examples": [') and op in gen:
            indent = line[:len(line) - len(line.lstrip())]
            close = ']' + (',' if s.endswith(',') else '')
            j = i
            if s.rstrip(',') != '"examples": []':
                j = i + 1
                while lines[j].strip() not in (']', '],'):
                    j += 1
                close = lines[j].strip()
            body = [indent + '  ' + json.dumps(e) for e in gen.pop(op)]
            out += [indent + '"examples": ['] + [b + ',' for b in body[:-1]] + body[-1:] + [indent + close]
            i = j + 1
            continue
        out.append(line)
        i += 1
    if gen:
        raise ExampleError('the catalog has no examples block for %s' % ', '.join(sorted(gen)))
    new = '\n'.join(out)
    try:
        json.loads(new)
    except ValueError as e:
        raise ExampleError('the rewritten catalog is not JSON: %s' % e)
    return new


def main(argv=None):
    argv = sys.argv[1:] if argv is None else argv
    if argv not in (['--write'], ['--check']):
        print(__doc__.split('\n\n')[1])
        return 2
    with open(CATALOG, encoding='utf-8') as f:
        have = f.read()
    try:
        want = render(have)
    except ExampleError as e:
        print('catalog-examples: %s' % e)
        return 1
    if argv == ['--write']:
        if want != have:
            with open(CATALOG, 'w', encoding='utf-8', newline='\n') as f:
                f.write(want)
        return 0
    if want != have:
        print('catalog-examples: api/openrpc.json examples differ from the runs; run %s --write'
              % os.path.relpath(__file__, ROOT))
        return 1
    print('catalog-examples: every example is a run over the recorded adapter')
    return 0


if __name__ == '__main__':
    sys.exit(main())
