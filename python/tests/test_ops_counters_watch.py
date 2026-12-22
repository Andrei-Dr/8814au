# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""counters.watch: two reads of an interface's counters a window apart, their deltas, and the share of A-MPDUs
that lost their first MPDU estimated from the monitor counters' deltas."""
import math
import time

import fake
import pytest
from rtl8814au import _schema, ops
from rtl8814au.manifest import load
from rtl8814au.op_counters import head_loss

M = load()
Z2 = 1.96 ** 2
AMPDU = ('rx_mon_ampdu_head', 'rx_mon_ampdu_hit', 'rx_mon_ampdu_orphan', 'rx_mon_ampdu_orphan_burst')


class Clock(object):
    """time.monotonic and time.sleep on a clock only sleeps advance."""

    def __init__(self, monkeypatch):
        self.now = 1000.0
        self.sleeps = []
        monkeypatch.setattr(time, 'monotonic', lambda: self.now)
        monkeypatch.setattr(time, 'sleep', self.sleep)

    def sleep(self, s):
        self.sleeps.append(s)
        self.now += s


@pytest.fixture
def clock(monkeypatch):
    return Clock(monkeypatch)


def reads(start, end, gauges=((0, 0), (0, 0))):
    """Two reads: the four A-MPDU counters at START then END, and mon_fcsfail_if / _vif at each."""
    return [dict(list(zip(AMPDU, start)) + [('mon_fcsfail_if', gauges[0][0]), ('mon_fcsfail_vif', gauges[0][1])]),
            dict(list(zip(AMPDU, end)) + [('mon_fcsfail_if', gauges[1][0]), ('mon_fcsfail_vif', gauges[1][1])])]


def call(args, w=None, **kw):
    return ops.Caller(M, ops.REGISTRY, fake.FakeTransport(w)).call('counters.watch', args, **kw)


def valid(env):
    assert env['ok'] is True, env
    assert _schema.validate(env['result'], M.methods['counters.watch']['result']['schema'], M.schemas) == []
    return env['result']


def test_two_reads_a_window_apart_give_deltas_and_the_estimate(clock):
    w = fake.with_counter_reads(fake.world(), *reads((100, 400, 0, 0), (190, 700, 20, 10)))
    env = call({'ifname': 'wlan0', 'duration_ms': 2000}, w=w)
    r = valid(env)
    assert clock.sleeps == [2.0] and r['elapsed_ms'] == 2000
    assert r['valid'] is True and r['invalid_reason'] is None and r['read_from'] == 'wlan0'
    got = dict((c['name'], c) for c in r['counters'])
    assert got['rx_mon_ampdu_head'] == {'name': 'rx_mon_ampdu_head', 'unit': 'PPDUs', 'start': 100, 'end': 190,
                                        'delta': 90}
    assert 'mon_fcsfail_if' not in got  # a gauge has no delta
    assert got['tx_acked']['delta'] == 0
    h = r['head_loss']
    assert h['absent'] == [] and h['n'] == 100 and math.isclose(h['b'], 0.1)
    assert round(h['b_low'], 4) == 0.0552 and math.isclose(h['m'], 20.0 / 410)
    assert r['receive_filter'] == {'state': 'default', 'changed': False, 'mon_fcsfail_if': 0, 'mon_fcsfail_vif': 0}
    assert env['warnings'] == []


def test_a_counter_that_went_backward_makes_the_window_invalid(clock):
    w = fake.with_counter_reads(fake.world(), *reads((100, 400, 5, 1), (3, 9, 0, 0)))
    r = valid(call({'ifname': 'wlan0', 'duration_ms': 10}, w=w))
    assert r['valid'] is False and 'rx_mon_ampdu_head' in r['invalid_reason']
    assert all(c['delta'] is None for c in r['counters'])
    assert r['head_loss']['b'] is None and r['head_loss']['m'] is None and r['head_loss']['reason']


@pytest.mark.parametrize('what, change', [
    ('ifindex', lambda w: w['ifaces']['wlan0'].update(ifindex=w['ifaces']['wlan0']['ifindex'] + 100)),
    ('srcversion', lambda w: w['files'].update({fake.SYS_MODULE + '/srcversion': 'FEDCBA9876543210FEDCBA9\n'})),
])
def test_a_reload_inside_the_window_makes_it_invalid_even_when_every_counter_grew(clock, monkeypatch, what, change):
    w = fake.with_counter_reads(fake.world(), *reads((100, 400, 5, 1), (190, 700, 20, 10)))

    def sleep(s):  # the module reloads (or the interface is recreated) while the call waits
        clock.sleep(s)
        change(w)
    monkeypatch.setattr(time, 'sleep', sleep)
    r = valid(call({'ifname': 'wlan0', 'duration_ms': 10}, w=w))
    assert r['valid'] is False and what in r['invalid_reason']
    assert all(c['delta'] is None for c in r['counters']) and r['head_loss']['b'] is None


def test_counters_this_module_lacks_are_named_never_read_as_zero(clock):
    r = valid(call({'ifname': 'wlan0', 'duration_ms': 10}, w=fake.world()))
    h = r['head_loss']
    assert h['absent'] == list(AMPDU) and h['n'] is None and h['b'] is None and h['m'] is None
    assert 'rx_mon_ampdu_head' in h['reason']
    assert r['receive_filter'] == {'state': None, 'changed': None, 'mon_fcsfail_if': None, 'mon_fcsfail_vif': None}


def test_a_receive_filter_change_inside_the_window_withholds_the_estimate(clock):
    w = fake.with_counter_reads(fake.world(), *reads((0, 0, 0, 0), (90, 300, 20, 10), gauges=((0, 0), (1, 0))))
    r = valid(call({'ifname': 'wlan0', 'duration_ms': 10}, w=w))
    assert r['valid'] is True and r['receive_filter']['changed'] is True
    assert r['receive_filter']['state'] == 'fcsfail'
    assert r['head_loss']['b'] is None and 'filter' in r['head_loss']['reason']


def test_a_vif_is_read_on_its_adapter_interface(clock):
    w = fake.with_counter_reads(fake.world(with_vif=True), *reads((0, 0, 0, 0), (9, 1, 0, 1)))
    r = valid(call({'ifname': 'mon0', 'duration_ms': 10}, w=w))
    assert r['read_from'] == 'wlan0' and r['head_loss']['n'] == 10


def test_names_select_and_a_gauge_or_unknown_name_is_refused(clock):
    w = fake.with_counter_reads(fake.world(), *reads((1, 1, 1, 1), (2, 2, 2, 2)))
    r = valid(call({'ifname': 'wlan0', 'duration_ms': 10, 'names': ['rx_mon_ampdu_hit']}, w=w))
    assert [c['name'] for c in r['counters']] == ['rx_mon_ampdu_hit']
    assert r['head_loss']['n'] == 2  # the estimate reads its four counters whatever names selects
    env = call({'ifname': 'wlan0', 'duration_ms': 10, 'names': ['mon_fcsfail_if']},
               w=fake.with_counter_reads(fake.world(), *reads((1, 1, 1, 1), (2, 2, 2, 2))))
    assert env['error']['code'] == 'invalid_argument' and 'counters.read' in env['error']['hint']
    env = call({'ifname': 'wlan0', 'duration_ms': 10, 'names': ['rx_nope']})
    assert env['error']['code'] == 'not_found' and 'rx_nope' in env['error']['message']
    assert clock.sleeps == [0.01]  # a refused call waits for nothing


def test_unlabeled_counters_are_unavailable(clock):
    env = call({'ifname': 'wlan0', 'duration_ms': 10}, w=fake.world(rtw_api=None))
    assert env['error']['code'] == 'unavailable' and clock.sleeps == []


def test_the_wait_is_cut_to_the_time_the_call_has_left(clock):
    w = fake.with_counter_reads(fake.world(), *reads((0, 0, 0, 0), (1, 0, 0, 0)))
    env = call({'ifname': 'wlan0', 'duration_ms': 60000}, w=w, timeout_ms=5000)
    r = valid(env)
    assert r['valid'] is True and clock.sleeps and sum(clock.sleeps) < 5.0
    assert any('duration_ms' in x for x in env['warnings'])


def test_errors():
    assert call({'ifname': 'wlan7', 'duration_ms': 10})['error']['code'] == 'not_found'
    assert call({'ifname': 'wlan9', 'duration_ms': 10})['error']['code'] == 'not_our_driver'
    assert call({'ifname': 'wlan0', 'duration_ms': 0})['error']['code'] == 'invalid_argument'


def test_no_burst_observed_bounds_the_share_from_above():
    # 0 bursts without a first MPDU among 7,818: the share is at most z^2 / (n + z^2), 0.049 %
    e = head_loss(head=7818, hit=1564, orphan=0, orphan_burst=0)
    assert e['n'] == 7818 and e['b'] == 0.0 and e['b_low'] == 0.0
    assert math.isclose(e['b_high'], Z2 / (7818 + Z2), rel_tol=1e-12)
    assert round(e['b_high'] * 100, 3) == 0.049
    assert e['reason'] is None


def test_the_share_has_a_wilson_interval():
    e = head_loss(head=90, hit=300, orphan=20, orphan_burst=10)
    assert e['n'] == 100 and math.isclose(e['b'], 0.1)
    assert round(e['b_low'], 4) == 0.0552 and round(e['b_high'], 4) == 0.1744
    assert math.isclose(e['m'], 20.0 / 410) and math.isclose(e['mpdus_per_burst'], 410.0 / 100)


def test_no_burst_at_all_is_no_estimate_with_a_reason_never_a_division_error():
    e = head_loss(head=0, hit=0, orphan=0, orphan_burst=0)
    assert e['n'] == 0 and e['b'] is None and e['b_low'] is None and e['b_high'] is None
    assert e['m'] is None and e['mpdus_per_burst'] is None
    assert e['reason']


def test_matches_alone_give_the_mpdu_share_but_no_burst_share():
    # a window that opened inside an A-MPDU: matches, but no first MPDU and no run of unmatched MPDUs
    e = head_loss(head=0, hit=5, orphan=0, orphan_burst=0)
    assert e['n'] == 0 and e['b'] is None and e['m'] == 0.0 and e['reason']
