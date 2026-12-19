# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""counters.telemetry: the tick's copy answers with rows ethtool -S also answers; derived says only what raw
says; two reads and the diff between them agree; the epoch is the kernel's; cfo is missing exactly where a link
is missing."""
from ..kernel import SYS_MOD, net_iface

OP = 'counters.telemetry'
TELE_PREFIX = ('fa_', 'cca_', 'crc_', 'nhm_', 'clm_', 'cfo_', 'phydm_', 'edcca')


def _prev(r):
    return {k: r[k] for k in ('tick', 'tick_ms', 'raw', 'epoch')}


def case_raw_is_a_cut_of_the_ethtool_answer(ctx):
    ifname = ctx.need_iface()
    r = ctx.result(OP, {'ifname': ifname})
    stats = ctx.result('counters.read', {'ifname': ifname})
    names = set(c['name'] for c in stats['counters'])
    tele = sorted(n for n in names if n.startswith(TELE_PREFIX))
    ctx.only_when(r['labeled'] and (tele or not r['unsupported']),
                  'unlabeled counters: the rows come back unsupported whatever the module answers')
    ctx.expect(set(r['raw']) | set(r['unsupported']) == set(tele) or not tele,
               'raw and unsupported together are not the tele rows ethtool answers: %s vs %s'
               % (sorted(set(r['raw']) | set(r['unsupported'])), tele))
    ctx.expect(not (set(r['raw']) & set(r['unsupported'])), 'a row is both answered and unsupported')
    # the derived parts that stand agree with raw, recomputed here the way the SDK computes them
    d, raw, used = r['derived'], r['raw'], r['period_ms']['used']
    if d['fa_per_s'] and raw.get('fa_cck') is not None:
        ctx.expect(d['fa_per_s']['cck'] == round(raw['fa_cck'] * 1000.0 / used, 1),
                   'fa_per_s divides by %s: %s vs raw %s' % (used, d['fa_per_s']['cck'], raw['fa_cck']))
    if d['crc'] and d['crc']['cck'] and d['crc']['cck']['total_ppdus']:
        want = round(100.0 * raw['crc_err_cck'] / d['crc']['cck']['total_ppdus'], 2)
        ctx.expect(d['crc']['cck']['err_pct'] == want, 'crc err_pct %s, raw gives %s'
                   % (d['crc']['cck']['err_pct'], want))
    if d['clm']:
        ctx.expect(d['clm']['busy_ms'] is None or d['clm']['busy_ms'] == raw['clm_result'] * 4 / 1000.0,
                   'busy_ms is not clm_result in ms')
    if d['cfo']:
        for k, p in enumerate('abcd'):
            if d['cfo']['khz'][k] is not None:
                ctx.expect(d['cfo']['khz'][k] == round(raw['cfo_tail_%s' % p] * 2.5 / raw['cfo_cnt_%s' % p], 1),
                           'cfo khz for path %s is not tail*2.5/cnt' % p)


def case_two_reads_and_the_diff_agree(ctx):
    ifname = ctx.need_iface()
    a = ctx.result(OP, {'ifname': ifname})
    ctx.only_when(a['tick'] is not None, 'this module answers no phydm_tick: there is nothing to diff')
    b = ctx.result(OP, {'ifname': ifname, 'previous': _prev(a)})
    s = b['since']
    ctx.expect(s is not None and s['comparable'] is True, 'the diff says incomparable: %s' % s.get('reason'))
    ctx.expect(s['tick_delta'] == b['tick'] - a['tick'], 'tick_delta %s, ticks %s -> %s'
               % (s['tick_delta'], a['tick'], b['tick']))
    ctx.expect(s['ms_delta'] == b['tick_ms'] - a['tick_ms'], 'ms_delta does not match the stamps')
    if s['tick_delta'] >= 1 and s['ms_delta'] > 0:
        ctx.expect(b['period_ms']['observed'] == s['ms_delta'], 'the period was not measured from the reads')
    want = sorted(n for n in b['raw'] if isinstance(a['raw'].get(n), int) and b['raw'][n] < a['raw'][n])
    ctx.expect(s['lowered'] == want, 'lowered %s, the raw blocks give %s' % (s['lowered'], want))
    c = ctx.result(OP, {'ifname': ifname, 'previous': dict(_prev(a), tick=a['tick'] + 1000)})
    ctx.expect(c['since']['reset'] is True, 'a previous from the future did not name a restart')


def case_epoch_is_the_kernels(ctx):
    ifname = ctx.need_iface()
    e = ctx.result(OP, {'ifname': ifname})['epoch']
    want = {'boot_id': ctx.read('proc/sys/kernel/random/boot_id'),
            'ifindex': net_iface(ctx, ifname)['ifindex'],
            'srcversion': ctx.read(SYS_MOD + '/srcversion'),
            'rtw_api': ctx.read(SYS_MOD + '/parameters/rtw_api')}
    got = dict((k, e.get(k)) for k in want)
    ctx.expect(got == want, 'epoch %s, kernel %s' % (got, want))


def case_cfo_is_missing_exactly_where_a_link_is(ctx):
    ifname = ctx.need_iface()
    r = ctx.result(OP, {'ifname': ifname})
    i = ctx.result('iface.info', {'ifname': ifname})
    if i['iftype'] != 'station':
        ctx.expect('cfo' in r['unavailable'], 'a %s interface claims a tracked offset' % i['iftype'])
    else:
        ctx.expect(r['in_force']['up'] is False or 'cfo' not in r['unavailable'],
                   'a linked station lost its offset: %s' % r['unavailable'].get('cfo'))
    # in_force is what the state is: the parameter files say what the driver was loaded with
    ctx.expect(r['in_force']['iftype'] == i['iftype'], 'in_force.iftype %s, iface.info %s'
               % (r['in_force']['iftype'], i['iftype']))
    hold = ctx.read(SYS_MOD + '/parameters/rtw_phydm_hold')
    if hold is not None:
        ctx.expect(r['in_force']['phydm_hold'] == int(hold), 'phydm_hold %s, /sys says %s'
                   % (r['in_force']['phydm_hold'], hold))


def case_missing_interface(ctx):
    ctx.error(OP, {'ifname': 'nosuchif99'}, 'not_found')
