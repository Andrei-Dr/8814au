# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""counters.watch: two reads of an interface's counters a window apart, their deltas, and the share of A-MPDUs
that lost their first MPDU estimated from the monitor counters' deltas."""
import math

from rtl8814au.op_counters import head_loss

Z2 = 1.96 ** 2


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
