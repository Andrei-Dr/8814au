# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""counters.read: ethtool -S of the adapter, labeled from api/counters.json, with the epoch they count from."""
import errno

import fake
from rtl8814au import _schema, ops
from rtl8814au.transport import TransportError
from rtl8814au.manifest import load

M = load()


def call(op, args=None, w=None, **kw):
    t = fake.FakeTransport(w)
    return ops.Caller(M, ops.REGISTRY, t).call(op, args or {}, **kw)


def valid(env):
    assert env['ok'] is True, env
    assert _schema.validate(env['result'], M.methods[env['op']]['result']['schema'], M.schemas) == []
    return env['result']


def test_counters_in_ethtool_order_labeled():
    env = call('counters.read', {'ifname': 'wlan0'})
    r = valid(env)
    assert r['read_from'] == 'wlan0' and r['labeled'] is True
    # each labeled as this tree's stat table (api/counters.json) labels it
    facts = dict((c['name'], c) for c in M.counters['counters'])
    assert r['counters'] == [dict(dict((k, facts[n].get(k)) for k in ('kind', 'scope', 'unit', 'domain')),
                                  name=n, value=v)
                             for n, v in (('rx_drop_agg_chain', 1), ('rx_skip_crc_err', 2), ('tx_acked', 3))]
    assert r['epoch'] == {'boot_id': '00000000-0000-4000-8000-000000000000', 'ifindex': fake.IFINDEX,
                          'srcversion': '0123456789ABCDEF0123456', 'rtw_api': M.rtw_api, 'usb_devnum': 3}
    assert env['warnings'] == []


def test_a_monitor_vif_reads_its_adapters_interface():
    r = valid(call('counters.read', {'ifname': 'mon0'}, w=fake.world(with_vif=True)))
    assert r['read_from'] == 'wlan0' and r['epoch']['ifindex'] == fake.IFINDEX


def test_names_select_and_an_unknown_name_is_not_found():
    r = valid(call('counters.read', {'ifname': 'wlan0', 'names': ['tx_acked']}))
    assert [c['name'] for c in r['counters']] == ['tx_acked']
    env = call('counters.read', {'ifname': 'wlan0', 'names': ['tx_acked', 'rx_nope']})
    assert env['error']['code'] == 'not_found' and 'rx_nope' in env['error']['message']


def test_domain_needs_the_stat_table(monkeypatch):
    # a manifest whose counters carry no labels (no stat table), whatever this tree's api/counters.json has
    bare = {'counters': [dict((k, v) for k, v in c.items() if k not in ('kind', 'scope', 'unit', 'domain'))
                         for c in M.counters['counters']]}
    monkeypatch.setattr(M, 'counters', bare)
    env = call('counters.read', {'ifname': 'wlan0', 'domain': 'air'})
    assert env['error']['code'] == 'unavailable' and 'domain' in env['error']['message']


def test_a_counter_the_manifest_does_not_know_is_unlabeled_with_a_warning():
    w = fake.world()
    w['ethtool']['names'].append('rx_new_thing')
    w['ethtool']['values'].append(7)
    env = call('counters.read', {'ifname': 'wlan0'}, w=w)
    r = valid(env)
    assert r['counters'][-1] == {'name': 'rx_new_thing', 'value': 7}
    assert any('rx_new_thing' in x for x in env['warnings'])


def test_a_module_without_rtw_api_gives_unlabeled_counters():
    r = valid(call('counters.read', {'ifname': 'wlan0'}, w=fake.world(rtw_api=None)))
    assert r['labeled'] is False and all(set(c) == {'name', 'value'} for c in r['counters'])


def test_errors():
    assert call('counters.read', {'ifname': 'wlan7'})['error']['code'] == 'not_found'
    assert call('counters.read', {'ifname': 'wlan9'})['error']['code'] == 'not_our_driver'


def test_a_domain_the_stat_table_does_not_label_is_refused(monkeypatch):
    # the domains come from the driver's stat table (api/counters.json), never from the catalog
    labeled = {'counters': [dict(c, kind='counter', scope='interface', unit='frames', domain='air')
                            for c in M.counters['counters']]}
    monkeypatch.setattr(M, 'counters', labeled)
    env = call('counters.read', {'ifname': 'wlan0', 'domain': 'space'})
    assert env['error']['code'] == 'invalid_argument' and 'air' in env['error']['hint']
    assert call('counters.read', {'ifname': 'wlan0', 'domain': 'air'})['ok'] is True


def test_no_interface_answering_ethtool_is_not_found():
    class NoStats(fake.FakeTransport):
        def ethtool_stats(self, ifname):
            raise TransportError(errno.EOPNOTSUPP, '%s has no ethtool statistics' % ifname)

    env = ops.Caller(M, ops.REGISTRY, NoStats(fake.world())).call('counters.read', {'ifname': 'wlan0'})
    assert env['error']['code'] == 'not_found' and 'ethtool' in env['error']['message'], env['error']


def test_the_description_maps_the_rx_error_classes_to_counters_the_driver_has_in_the_domain_it_states():
    # the RX error audit: every counter the paragraph names is a row of api/counters.json, in the domain it says
    import re
    text = M.methods['counters.read']['description']
    assert all(cls in text for cls in ('fcs_error', 'truncated', 'length_mismatch', 'usb_dropped'))
    by = dict((c['name'], c) for c in M.counters['counters'])
    named = set(re.findall(r'\brx_[a-z0-9_]+\b', text))
    assert named == {'rx_skip_crc_err', 'rx_drop_runt', 'rx_drop_hdr_short', 'rx_drop_mgmt_short',
                     'rx_drop_data_short', 'rx_drop_desc_len', 'rx_drop_agg_chain', 'rx_urb_bad_len',
                     'rx_urb_skbq_drop'}
    stated = {}
    for names, domain in re.findall(r'((?:rx_[a-z0-9_]+(?:, | and )?)+) \((air|usb|host)\)', text):
        stated.update((n, domain) for n in re.findall(r'rx_[a-z0-9_]+', names))
    assert set(stated) == named
    assert [(n, d) for n, d in sorted(stated.items()) if by[n]['domain'] != d] == []
    assert 'usb' in set(c['domain'] for c in M.counters['counters'])     # "every counter of the domain usb" has some


def test_the_limitations_say_what_the_crc32_and_mac_receive_rows_count():
    import os
    root = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..')
    path = os.path.join(root, 'docs', 'limitations.md')
    if not os.path.isfile(path):
        import pytest
        pytest.skip('an sdist carries the SDK, not the driver docs')
    with open(path, encoding='utf-8') as f:
        text = ' '.join(f.read().split())
    # the baseband's counts are one tick's, the MAC's are totals behind an opt-in, and both families exist
    assert '`crc_ok_*` and `crc_err_*`, the counts of the last 2 s tick only' in text
    assert 'running totals (`mac_rx_*`) only while `rtw_mac_rx_counters=1`' in text
    assert 'neither is confirmed on hardware counter by counter yet' in text
    names = [c['name'] for c in M.counters['counters']]
    for prefix in ('crc_ok_', 'crc_err_', 'mac_rx_'):
        assert [n for n in names if n.startswith(prefix)], prefix
    assert 'rtw_mac_rx_counters' in [p['name'] for p in M.params['params']]


# ---- counters.telemetry ----
# the tele rows in the module's answer: every manifest tele row, value = 100*tick + index, with the
# values the derived checks below name. ethtool carries every row as a u64, so the signed cfo_khz row is
# handed over as the negative two's complement the kernel actually reports.

def tele_world(tick=41, **kw):
    from rtl8814au.op_counters import TELE_ORDER
    w = fake.world(**kw)
    vals = {n: tick * 100 + i for i, n in enumerate(TELE_ORDER)}
    vals.update({'fa_cck': 800, 'fa_ofdm': 400, 'cca_cck': 200, 'cca_ofdm': 100,
                 'crc_ok_cck': 900, 'crc_err_cck': 100, 'crc_ok_ofdm': 950, 'crc_err_ofdm': 50,
                 'crc_ok_ht': 90, 'crc_err_ht': 10, 'crc_ok_vht': 80, 'crc_err_vht': 20,
                 'crc_ok_all': 2065, 'crc_err_all': 185,
                 'edcca_on': 1, 'nhm_ratio': 7, 'nhm_igi': 94, 'nhm_period': 500,
                 'clm_ratio': 23, 'clm_result': 2500, 'clm_period': 10000,
                 'phydm_tick': tick, 'phydm_tick_ns': tick * 2000000000, 'phydm_period_ms': 2000,
                 'phydm_inits': 0, 'phydm_ticked': 1,
                 'cfo_khz': (1 << 64) - 3000, 'cfo_crystal_cap': 126, 'cfo_adjusted': 1})
    for k in range(12):
        vals['nhm_bin_%02d' % k] = k * 10
    for k in range(11):
        vals['nhm_th_%02d' % k] = 60 + k
    w['ethtool']['names'] += list(TELE_ORDER)
    w['ethtool']['values'] += [vals[n] for n in TELE_ORDER]
    w['files']['/proc/uptime'] = '%.2f 66.00\n' % (tick * 2 + 1.0)  # one second after that tick
    return w


def set_row(w, name, value):
    w['ethtool']['values'][w['ethtool']['names'].index(name)] = value


def test_the_telemetry_names_are_the_manifests_tele_rows_in_its_order():
    from rtl8814au.op_counters import TELE_ORDER
    tele = [c['name'] for c in M.counters['counters']
            if c['name'].startswith(('fa_', 'cca_', 'crc_', 'nhm_', 'clm_', 'cfo_', 'phydm_', 'edcca'))]
    assert list(TELE_ORDER) == tele


def test_telemetry_gathers_raw_and_derives_from_it():
    r = valid(call('counters.telemetry', {'ifname': 'wlan0'}, w=tele_world()))
    from rtl8814au.op_counters import TELE_ORDER
    assert r['read_from'] == 'wlan0' and r['labeled'] is True and r['unsupported'] == []
    assert list(r['raw']) == list(TELE_ORDER)  # manifest order, nothing else in it
    assert r['tick'] == 41 and r['tick_ns'] == 82000000000
    assert r['raw']['cfo_khz'] == -3000  # the manifest says signed: the u64 decodes back to the negative
    assert r['age'] == {'ms': 1000, 'stale': False}  # uptime minus the tick stamp, same CLOCK_BOOTTIME
    d = r['derived']
    assert d['fa_per_s'] == {'cck': 400.0, 'ofdm': 200.0}      # per 2 s tick divided by the period it reports
    assert d['cca_per_s'] == {'cck': 100.0, 'ofdm': 50.0}
    assert d['crc']['cck'] == {'total_ppdus': 1000, 'err_pct': 10.0}
    assert d['crc']['all'] == {'total_ppdus': 2250, 'err_pct': 8.22}
    assert set(d['crc']) == {'cck', 'ofdm', 'ht', 'vht', 'all'}  # the ht_agg row is gone: nothing derived from it
    assert d['clm'] == {'busy_pct': 23, 'busy_ms': 10.0, 'period_ms': 40.0}  # 4 us units to ms
    assert d['nhm']['noise_pct'] == 7 and d['nhm']['igi'] == 94 and d['nhm']['period_ms'] == 2.0
    assert d['nhm']['bins_pct'][1] == 3.92 and d['nhm']['bins_pct'][0] == 0.0  # /255 on a percent scale
    assert d['cfo'] == {'khz': -3000, 'crystal_cap': 126, 'adjusted': True}  # phydm's own average, signed
    assert d['edcca_on'] is True
    assert r['raw']['phydm_inits'] == 0 and r['raw']['phydm_ticked'] == 1  # never re-initialized, ticked
    assert r['epoch'] == {'boot_id': '00000000-0000-4000-8000-000000000000', 'ifindex': fake.IFINDEX,
                          'srcversion': '0123456789ABCDEF0123456', 'rtw_api': M.rtw_api, 'usb_devnum': 3}


def test_telemetry_age_says_when_the_tick_stopped():
    w = tele_world()
    w['files']['/proc/uptime'] = '99.00 80.00\n'  # 17 s after the last tick: more than three periods
    r = valid(call('counters.telemetry', {'ifname': 'wlan0'}, w=w))
    assert r['age'] == {'ms': 17000, 'stale': True}
    del w['files']['/proc/uptime']  # no clock to compare against: age says nothing rather than guessing
    assert valid(call('counters.telemetry', {'ifname': 'wlan0'}, w=w))['age'] is None


def test_telemetry_names_the_state_the_values_were_computed_in():
    w = tele_world()
    w['files'][fake.SYS_MODULE + '/parameters/rtw_adaptivity_en'] = '0\n'
    w['files'][fake.SYS_MODULE + '/parameters/rtw_phydm_hold'] = 'none\n'
    r = valid(call('counters.telemetry', {'ifname': 'wlan0'}, w=w))
    assert r['in_force'] == {'iftype': 'monitor', 'up': True, 'associated': None,
                             'freq_mhz': 2437, 'width': '20_noht',
                             'adaptivity_en_requested': 0, 'phydm_hold_requested': 'none'}
    # CFO means nothing on an interface that cannot hold a link: the reason says so, raw still shows the numbers
    assert 'station interface is associated' in r['unavailable']['cfo']
    assert r['raw']['cfo_khz'] == -3000


def test_telemetry_phydm_hold_requested_carries_the_parameters_text():
    # rtw_phydm_hold is a text parameter (include/rtw_phydm_hold.h): the word `none`, or NAME=value items
    # separated by commas. The field carries that text as /sys shows it, without the trailing newline;
    # adaptivity_en above it is a real integer parameter and stays a number.
    for text in ('none', 'edcca=7f:7f,igi=40,cfo=08,dtp=hold'):
        w = tele_world()
        w['files'][fake.SYS_MODULE + '/parameters/rtw_adaptivity_en'] = '2\n'
        w['files'][fake.SYS_MODULE + '/parameters/rtw_phydm_hold'] = text + '\n'
        r = valid(call('counters.telemetry', {'ifname': 'wlan0'}, w=w))
        assert r['in_force']['phydm_hold_requested'] == text, text
        assert r['in_force']['adaptivity_en_requested'] == 2
    # no file to read: null (the same answer as for a number parameter that cannot be read)
    r = valid(call('counters.telemetry', {'ifname': 'wlan0'}, w=tele_world()))
    assert r['in_force']['phydm_hold_requested'] is None


# the AP entry of an associated station's GET_STATION dump (the dump is the link: one entry per peer, the
# station interface's peer is its AP); the address is the fixture pattern, the info only what bool() reads
AP = {'02:00:00:00:00:01': {'NL80211_STA_INFO_SIGNAL': -40}}


def test_telemetry_cfo_is_available_on_an_associated_station():
    w = tele_world(iftype='station')
    w['stations'] = {'wlan0': dict(AP)}
    r = valid(call('counters.telemetry', {'ifname': 'wlan0'}, w=w))
    assert r['in_force']['iftype'] == 'station' and r['in_force']['associated'] is True
    assert r['unavailable'] == {}
    assert r['in_force']['freq_mhz'] is None and r['in_force']['width'] is None  # a station holds no channel


def test_telemetry_cfo_is_unavailable_on_a_station_without_a_link():
    # up with carrier (this driver puts it up at open, before and without any association), no station entry:
    # operstate would say associated here, the kernel's station dump does not
    w = tele_world(iftype='station')
    w['files']['/sys/class/net/wlan0/operstate'] = 'up\n'
    r = valid(call('counters.telemetry', {'ifname': 'wlan0'}, w=w))
    assert r['in_force']['associated'] is False
    assert 'not associated' in r['unavailable']['cfo']
    assert r['derived']['cfo']['khz'] == -3000  # the number is still reported; unavailable says it means nothing


def test_telemetry_previous_measures_the_period_and_says_what_changed():
    w = tele_world(tick=41)
    r = valid(call('counters.telemetry', {'ifname': 'wlan0'}, w=w))
    assert r['period_ms'] == {'nominal': 2000, 'observed': None, 'used': 2000} and r['since'] is None
    prev = {k: r[k] for k in ('tick', 'tick_ns', 'raw', 'epoch')}
    # the very next tick, 2100 ms after the last one; cfo_crystal_cap falls (the tracking restarted)
    set_row(w, 'phydm_tick', 42)
    set_row(w, 'phydm_tick_ns', 84100000000)
    set_row(w, 'cfo_crystal_cap', 5)
    r2 = valid(call('counters.telemetry', {'ifname': 'wlan0', 'previous': prev}, w=w))
    assert r2['period_ms'] == {'nominal': 2000, 'observed': 2100, 'used': 2100}
    assert r2['derived']['fa_per_s'] == {'cck': 381.0, 'ofdm': 190.5}  # 800 over 2.1 s, not over 2
    assert r2['since'] == {'comparable': True, 'reason': None, 'tick_delta': 1, 'ticks_between': 0,
                           'ms_delta': 2100, 'reset': False, 'lowered': ['cfo_crystal_cap']}
    # a gap of ticks: the gauges hold one tick's counts, so the span between the reads measures no period
    set_row(w, 'phydm_tick', 44)
    set_row(w, 'phydm_tick_ns', 88000000000)
    env = call('counters.telemetry', {'ifname': 'wlan0', 'previous': prev}, w=w)
    r3 = valid(env)
    assert r3['period_ms'] == {'nominal': 2000, 'observed': None, 'used': 2000}
    assert r3['since']['tick_delta'] == 3 and r3['since']['ticks_between'] == 2
    assert any('nominal period' in x for x in env['warnings'])
    # a tick that went backwards names a restart of the analysis
    prev2 = dict(prev, tick=90)
    r4 = valid(call('counters.telemetry', {'ifname': 'wlan0', 'previous': prev2}, w=w))
    assert r4['since']['reset'] is True and r4['since']['tick_delta'] == -46
    assert r4['period_ms'] == {'nominal': 2000, 'observed': None, 'used': 2000}


def test_telemetry_a_record_without_a_period_or_a_tick_answers_instead_of_dividing():
    # a record before the first tick (probe without ifup): period 0, tick 0. A period of 0 is no period:
    # the rates answer null with the reason, never a division, and staleness is not decided without one.
    w = tele_world(tick=0)
    for n in ('phydm_tick', 'phydm_tick_ns', 'phydm_period_ms'):
        set_row(w, n, 0)
    r = valid(call('counters.telemetry', {'ifname': 'wlan0'}, w=w))
    assert r['period_ms'] == {'nominal': None, 'observed': None, 'used': None}
    assert r['tick'] == 0 and r['tick_ns'] == 0
    assert r['derived']['fa_per_s'] is None and r['derived']['cca_per_s'] is None
    assert 'unknown period' in r['unavailable']['rates']
    assert r['derived']['crc']['cck'] == {'total_ppdus': 1000, 'err_pct': 10.0}  # what needs no period is derived
    assert r['age']['ms'] > 0 and r['age']['stale'] is None  # no period: no verdict on stale


def test_telemetry_a_phydm_reinit_shows_itself_instead_of_zeroes_under_the_old_tick():
    # phydm re-inits with the hardware: on the first open and on every open, IPS leave or resume that
    # runs after the chip was powered down, not on an open that leaves the chip powered; its record keeps
    # tick and stamp, counts the re-init and clears ticked until the next tick fills the values in again
    w = tele_world()
    r = valid(call('counters.telemetry', {'ifname': 'wlan0'}, w=w))
    prev = {k: r[k] for k in ('tick', 'tick_ns', 'raw', 'epoch')}
    set_row(w, 'phydm_inits', 1)
    set_row(w, 'phydm_ticked', 0)
    for n in ('fa_cck', 'fa_ofdm', 'cfo_khz', 'cfo_crystal_cap'):
        set_row(w, n, 0)
    r2 = valid(call('counters.telemetry', {'ifname': 'wlan0', 'previous': prev}, w=w))
    assert r2['since']['reset'] is True and r2['since']['tick_delta'] == 0 and r2['since']['ms_delta'] == 0
    assert r2['since']['lowered'] == ['phydm_ticked']  # only the flag itself lowered: nulls are not lowerings
    assert r2['raw']['phydm_inits'] == 1 and r2['raw']['phydm_ticked'] == 0
    assert r2['raw']['phydm_tick'] == 41 and r2['raw']['phydm_tick_ns'] == 82000000000  # the meta rows answer
    assert r2['raw']['fa_cck'] is None and r2['raw']['cfo_crystal_cap'] is None  # the values answer null
    assert r2['raw']['cfo_khz'] is None  # even the row a fresh phydm leaves at its default
    assert r2['unavailable']['values'].startswith('no_tick_since_init')
    assert r2['derived']['fa_per_s'] is None and r2['derived']['crc'] is None
    assert r2['age']['ms'] == 1000  # the age names the tick that last wrote, and it keeps aging: stale will say so


def test_counters_read_decodes_the_signed_row_exactly_like_telemetry_does():
    w = tele_world()
    r = valid(call('counters.read', {'ifname': 'wlan0', 'names': ['cfo_khz']}, w=w))
    assert r['counters'] == [{'name': 'cfo_khz', 'value': -3000, 'kind': 'gauge', 'scope': 'device',
                              'unit': 'khz', 'domain': 'air'}]
    t = valid(call('counters.telemetry', {'ifname': 'wlan0'}, w=w))
    assert r['counters'][0]['value'] == t['raw']['cfo_khz']  # one decode, both ops: they cannot disagree


def test_the_ethtool_decode_of_a_negative_row_reaches_both_ops_as_a_negative_number(monkeypatch):
    # through _ethtool's own buffers, not a stub of them: a fake kernel writes its answers to the three requests
    # over the memory each request points at - the gstats answer holds the raw u64 of -3000 - and the number
    # _ethtool hands over is what both ops must answer as -3000
    import ctypes
    import struct as _struct
    import types

    import pyroute2.ethtool.ioctl as pio

    from rtl8814au import _ethtool
    from rtl8814au.op_counters import TELE_ORDER

    u64 = (1 << 64) - 3000
    rows = list(TELE_ORDER)
    at = rows.index('cfo_khz')
    answers = {
        _ethtool.ETHTOOL_GSSET_INFO: _struct.pack('=IIQI', _ethtool.ETHTOOL_GSSET_INFO, 0,
                                                  1 << _ethtool.ETH_SS_STATS, len(rows)),
        _ethtool.ETHTOOL_GSTRINGS: _struct.pack('=III', _ethtool.ETHTOOL_GSTRINGS, _ethtool.ETH_SS_STATS, len(rows))
        + b''.join(n.encode().ljust(_ethtool.ETH_GSTRING_LEN, b'\0') for n in rows),
        _ethtool.ETHTOOL_GSTATS: _struct.pack('=II', _ethtool.ETHTOOL_GSTATS, len(rows))
        + b''.join(_struct.pack('=Q', u64 if n == 'cfo_khz' else 0) for n in rows),
    }

    class Kernel:
        """IoctlEthtool as _ethtool drives it: the request's address in ifreq.gstats, the answer written over it."""

        def __init__(self, ifname):
            self.ifreq = types.SimpleNamespace(gstats=None)

        def ioctl(self):
            cmd = _struct.unpack('=I', ctypes.string_at(self.ifreq.gstats, 4))[0]
            ctypes.memmove(self.ifreq.gstats, answers[cmd], len(answers[cmd]))

        def close(self):
            pass

    monkeypatch.setattr(pio, 'IoctlEthtool', Kernel)
    names, values = _ethtool.stats('wlan0')
    assert names == rows and values[at] == u64  # the SDK's transport path reads the same number

    w = tele_world()
    set_row(w, 'cfo_khz', values[at])
    r = valid(call('counters.read', {'ifname': 'wlan0', 'names': ['cfo_khz']}, w=w))
    t = valid(call('counters.telemetry', {'ifname': 'wlan0'}, w=w))
    assert r['counters'][0]['value'] == -3000 == t['raw']['cfo_khz']  # one u64 in, the same -3000 out, twice


def test_counters_read_decodes_nothing_of_a_module_it_cannot_label():
    # another module's row named cfo_khz is not necessarily this manifest's signed khz row: the signed
    # decode is that manifest speaking, and an unlabeled answer passes the kernel's number through
    w = tele_world(rtw_api='2.0+1234567890ab')
    r = valid(call('counters.read', {'ifname': 'wlan0', 'names': ['cfo_khz']}, w=w))
    assert r['labeled'] is False
    assert r['counters'][0] == {'name': 'cfo_khz', 'value': (1 << 64) - 3000}


def test_telemetry_counts_the_ability_mask_froze_answer_null_and_say_so():
    # ODM_BB_FA_CNT off freezes the false-alarm statistics inside phydm; the tick still runs (NHM, CLM and
    # CFO are other functions' work) and flags the counts it did not refresh
    from rtl8814au.op_counters import _TELE_FA
    w = tele_world()
    set_row(w, 'phydm_fa_fresh', 0)
    r = valid(call('counters.telemetry', {'ifname': 'wlan0'}, w=w))
    assert r['raw']['phydm_fa_fresh'] == 0 and r['unsupported'] == []  # the flag itself answers
    assert all(r['raw'][n] is None for n in _TELE_FA)  # every frozen row, none of the others
    assert r['raw']['edcca_on'] is None  # the dbg-port flag is frozen by the same gate: its read lives inside it
    assert r['raw']['cfo_khz'] == -3000 and r['raw']['nhm_ratio'] == 7 and r['raw']['phydm_tick'] == 41
    assert r['unavailable']['counts'].startswith('fa_counter_disabled')
    assert r['derived']['fa_per_s'] is None and r['derived']['cca_per_s'] is None
    assert r['derived']['crc'] is None
    assert r['derived']['clm'] is not None and r['derived']['cfo']['khz'] == -3000


def test_telemetry_the_rate_window_is_not_measured_across_a_reinit_or_a_pause():
    # tick N+1's counts cover at most one period even when the stamps are far apart: a re-init's idle span
    # and a paused tick's gap are not the window the counts counted
    w = tele_world()
    r = valid(call('counters.telemetry', {'ifname': 'wlan0'}, w=w))
    prev = {k: r[k] for k in ('tick', 'tick_ns', 'raw', 'epoch')}
    set_row(w, 'phydm_tick', 42)
    set_row(w, 'phydm_tick_ns', 82000000000 + 30000000000)
    set_row(w, 'phydm_inits', 1)
    env = call('counters.telemetry', {'ifname': 'wlan0', 'previous': prev}, w=w)
    r2 = valid(env)
    assert r2['since']['reset'] is True and r2['since']['tick_delta'] == 1
    assert r2['period_ms'] == {'nominal': 2000, 'observed': None, 'used': 2000}
    assert any('re-initialized' in x for x in env['warnings'])
    assert r2['derived']['fa_per_s'] == {'cck': 400.0, 'ofdm': 200.0}  # 800 over the nominal 2 s, not over 30
    # the same 30 s apart with no re-init: the tick paused without phydm starting over
    set_row(w, 'phydm_inits', 0)
    env = call('counters.telemetry', {'ifname': 'wlan0', 'previous': prev}, w=w)
    r3 = valid(env)
    assert r3['since']['reset'] is False and r3['since']['tick_delta'] == 1
    assert r3['period_ms'] == {'nominal': 2000, 'observed': None, 'used': 2000}
    assert any('paused' in x for x in env['warnings'])
    # a power-down and open again between consecutive ticks, quick: the span is in bound, so ONLY the re-init
    # condition keeps observed null here - drop it and this read measures 2000 ms as the window
    set_row(w, 'phydm_tick_ns', 84000000000)  # one nominal period after the previous read's tick
    set_row(w, 'phydm_inits', 1)
    env = call('counters.telemetry', {'ifname': 'wlan0', 'previous': prev}, w=w)
    r4 = valid(env)
    assert r4['since']['reset'] is True and r4['since']['tick_delta'] == 1 and r4['since']['ms_delta'] == 2000
    assert r4['period_ms'] == {'nominal': 2000, 'observed': None, 'used': 2000}
    assert any('re-initialized' in x for x in env['warnings'])


def test_telemetry_previous_from_another_epoch_is_incomparable():
    w = tele_world()
    r = valid(call('counters.telemetry', {'ifname': 'wlan0'}, w=w))
    prev = {k: r[k] for k in ('tick', 'tick_ns', 'raw', 'epoch')}
    prev['epoch'] = dict(prev['epoch'], boot_id='11111111-1111-4000-8000-000000000000')
    r2 = valid(call('counters.telemetry', {'ifname': 'wlan0', 'previous': prev}, w=w))
    assert r2['since']['comparable'] is False and 'epoch' in r2['since']['reason']
    assert r2['period_ms']['used'] == 2000


def test_telemetry_rows_the_module_does_not_answer_are_unsupported():
    w = tele_world()
    drop = ['fa_cck', 'phydm_tick', 'phydm_tick_ns', 'phydm_period_ms',
            'cfo_khz', 'cfo_crystal_cap', 'cfo_adjusted']  # unsupported answers in manifest order
    keep = [i for i, n in enumerate(w['ethtool']['names']) if n not in drop]
    w['ethtool']['names'] = [w['ethtool']['names'][i] for i in keep]
    w['ethtool']['values'] = [w['ethtool']['values'][i] for i in keep]
    r = valid(call('counters.telemetry', {'ifname': 'wlan0'}, w=w))
    assert r['unsupported'] == drop
    assert 'phydm_tick' not in r['raw'] and 'fa_cck' not in r['raw']
    assert r['derived']['fa_per_s'] is None  # no counts, no period: the rates answer nothing
    assert r['derived']['cfo'] is None and r['tick'] is None and r['tick_ns'] is None and r['age'] is None
    assert r['period_ms'] == {'nominal': None, 'observed': None, 'used': None}
    prev = {'tick': 1, 'tick_ns': 2000000000, 'raw': {}, 'epoch': r['epoch']}
    assert valid(call('counters.telemetry', {'ifname': 'wlan0', 'previous': prev},
                      w=w))['since'] == {'comparable': False, 'reason': ('this module answers no phydm_tick: '
                                                                          'there is nothing to compare'),
                                         'tick_delta': None, 'ticks_between': None, 'ms_delta': None,
                                         'reset': None, 'lowered': None}


def test_telemetry_an_unlabeled_module_answers_nothing():
    r = valid(call('counters.telemetry', {'ifname': 'wlan0'}, w=tele_world(rtw_api=None)))
    from rtl8814au.op_counters import TELE_ORDER
    assert r['labeled'] is False and r['raw'] == {} and r['unsupported'] == list(TELE_ORDER)
    assert r['tick'] is None and all(v is None for v in r['derived'].values())


def test_telemetry_a_bad_previous_is_invalid_and_a_vif_reads_the_adapter():
    r = valid(call('counters.telemetry', {'ifname': 'mon0'}, w=tele_world(with_vif=True)))
    assert r['read_from'] == 'wlan0'
    env = call('counters.telemetry', {'ifname': 'wlan0', 'previous': {'tick': 'x'}}, w=tele_world())
    assert env['error']['code'] == 'invalid_argument'
    # a previous that answers no tick is not invalid, it is the nothing-to-compare case
    prev = {'tick': None, 'tick_ns': None, 'raw': {}, 'epoch': r['epoch']}
    env2 = call('counters.telemetry', {'ifname': 'mon0', 'previous': prev}, w=tele_world(with_vif=True))
    assert valid(env2)['since']['comparable'] is False


def test_telemetry_errors_match_counters_read():
    assert call('counters.telemetry', {'ifname': 'wlan7'})['error']['code'] == 'not_found'
    assert call('counters.telemetry', {'ifname': 'wlan9'})['error']['code'] == 'not_our_driver'


def _doc(name):
    return dict((c['name'], c['doc']) for c in M.counters['counters'])[name]


def test_h2c_sent_says_a_command_whose_mailbox_write_failed_counts_too():
    # the mailbox writes' USB status is not checked: an agent must not read h2c_sent as "delivered"
    assert 'not checked' in _doc('h2c_sent')


def test_ch_switch_count_counts_switches_not_requests():
    # a request for the channel in force programs nothing and is not counted
    doc = _doc('ch_switch_count')
    assert 'not requests' in doc
    assert 'in force is none' in doc
