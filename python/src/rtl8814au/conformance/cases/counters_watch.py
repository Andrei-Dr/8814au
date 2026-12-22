# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""counters.watch: its two reads sit between two counters.read calls made around it, each delta is end - start,
the estimate is the formula over those deltas, and a counter the module lacks is named, never read as 0."""
import math

OP = 'counters.watch'
AMPDU = ('rx_mon_ampdu_head', 'rx_mon_ampdu_hit', 'rx_mon_ampdu_orphan', 'rx_mon_ampdu_orphan_burst')


def case_the_window_sits_between_two_reads_around_it(ctx):
    ifname = ctx.need_iface()
    a = ctx.result('counters.read', {'ifname': ifname})
    ctx.only_when(a['labeled'], 'unlabeled counters: counters.watch refuses them')
    w = ctx.result(OP, {'ifname': ifname, 'duration_ms': 1000})
    b = ctx.result('counters.read', {'ifname': ifname})
    ctx.only_when(a['epoch'] == b['epoch'], 'the epoch moved during the case')
    before = dict((c['name'], c['value']) for c in a['counters'])
    after = dict((c['name'], c['value']) for c in b['counters'])
    ctx.expect(w['valid'], 'a window inside one epoch is not valid: %s' % w['invalid_reason'])
    bad = [c['name'] for c in w['counters']
           if not (before.get(c['name'], -1) <= c['start'] and c['end'] is not None
                   and c['end'] <= after.get(c['name'], -1) and c['delta'] == c['end'] - c['start'])]
    ctx.expect(not bad, 'outside the reads around it, or delta != end - start: %s' % bad)
    want = [c['name'] for c in a['counters'] if c.get('kind') == 'counter']
    ctx.expect([c['name'] for c in w['counters']] == want, 'not every counter of kind counter, in ethtool order')
    ctx.expect(w['elapsed_ms'] >= 1000, 'the reads are %d ms apart, less than the window' % w['elapsed_ms'])


def case_the_estimate_is_the_formula_over_the_deltas(ctx):
    ifname = ctx.need_iface()
    r = ctx.result('counters.read', {'ifname': ifname})
    ctx.only_when(r['labeled'], 'unlabeled counters: counters.watch refuses them')
    have = set(c['name'] for c in r['counters'])
    w = ctx.result(OP, {'ifname': ifname, 'duration_ms': 1000})
    h = w['head_loss']
    ctx.expect(h['absent'] == [n for n in AMPDU if n not in have], 'absent %s, the module has %s'
               % (h['absent'], sorted(have & set(AMPDU))))
    ctx.only_when(not h['absent'] and w['valid'] and not w['receive_filter']['changed'], 'no estimate to check')
    d = dict((c['name'], c['delta']) for c in w['counters'])
    head, hit, orphan, burst = [d[n] for n in AMPDU]
    n = head + burst
    ctx.expect(h['n'] == n, 'n %s, head + orphan_burst %d' % (h['n'], n))
    if n == 0:
        ctx.expect(h['b'] is None and h['reason'], 'no A-MPDU counted, yet b is %s' % h['b'])
        return
    b, z2 = float(burst) / n, 1.96 ** 2
    center = (b + z2 / (2 * n)) / (1 + z2 / n)
    half = 1.96 * math.sqrt(b * (1 - b) / n + z2 / (4.0 * n * n)) / (1 + z2 / n)
    ok = (math.isclose(h['b'], b) and math.isclose(h['b_low'], max(0.0, center - half), abs_tol=1e-12)
          and math.isclose(h['b_high'], min(1.0, center + half)))
    ctx.expect(ok, 'b %s [%s, %s], the formula %s [%s, %s]' % (h['b'], h['b_low'], h['b_high'], b, center - half,
                                                              center + half))


def case_the_receive_filter_is_the_gauges_read_live(ctx):
    ifname = ctx.need_iface()
    ctx.only_when(ctx.result('counters.read', {'ifname': ifname})['labeled'],
                  'unlabeled counters: counters.watch refuses them')
    w = ctx.result(OP, {'ifname': ifname, 'duration_ms': 100})
    g = dict((c['name'], c['value']) for c in ctx.result('counters.read', {'ifname': ifname})['counters'])
    ctx.only_when('mon_fcsfail_if' in g, 'the module reports no mon_fcsfail_if')
    f = w['receive_filter']
    ctx.expect(f['mon_fcsfail_if'] == g['mon_fcsfail_if'] and f['mon_fcsfail_vif'] == g.get('mon_fcsfail_vif'),
               'receive_filter %s, the gauges now %s' % (f, g.get('mon_fcsfail_if')))
    ctx.expect(f['state'] == ('fcsfail' if g['mon_fcsfail_if'] else 'default'), 'state %s' % f['state'])


def case_errors(ctx):
    ifname = ctx.need_iface()
    ctx.error(OP, {'ifname': 'nosuchif99', 'duration_ms': 10}, 'not_found')
    gauges = [c['name'] for c in ctx.result('counters.read', {'ifname': ifname})['counters']
              if c.get('kind') == 'gauge']
    ctx.only_when(gauges, 'the module reports no gauge (or its counters are unlabeled)')
    ctx.error(OP, {'ifname': ifname, 'duration_ms': 10, 'names': gauges[:1]}, 'invalid_argument')
