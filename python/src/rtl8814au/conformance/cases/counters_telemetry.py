# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""counters.telemetry: the tick's copy answers with rows ethtool -S also answers; derived says only what raw
says; two reads and the diff between them agree; the epoch is the kernel's; cfo is missing exactly where an
association is missing; a signed row comes back signed."""
from ..kernel import SYS_MOD, net_iface

OP = 'counters.telemetry'
TELE_PREFIX = ('fa_', 'cca_', 'crc_', 'nhm_', 'clm_', 'cfo_', 'phydm_', 'edcca')


def _prev(r):
    return {k: r[k] for k in ('tick', 'tick_ns', 'raw', 'epoch')}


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
    if d['cfo'] and d['cfo']['khz'] is not None and raw.get('cfo_khz') is not None:
        ctx.expect(d['cfo']['khz'] == raw['cfo_khz'], 'derived khz %s is not the raw row %s'
                   % (d['cfo']['khz'], raw['cfo_khz']))
    # ethtool carries every row as a u64: a signed row of a module that tracks an offset reads signed or null,
    # never the astronomical positive of an undecoded two's complement
    if raw.get('cfo_khz') is not None:
        ctx.expect(-100000 <= raw['cfo_khz'] <= 100000, 'cfo_khz %s is not a decoded kHz value' % raw['cfo_khz'])
    if r['age'] is not None:
        up = ctx.read('proc/uptime')
        now_ms = int(float(up.split()[0]) * 1000) if up else None
        ctx.expect(now_ms is None or r['tick_ns'] is None or 0 <= r['age']['ms'] <= now_ms - r['tick_ns'] // 1000000 + 5000,
                   'age %s ms does not fit the tick stamp %s and /proc/uptime' % (r['age']['ms'], r['tick_ns']))


def case_two_reads_and_the_diff_agree(ctx):
    ifname = ctx.need_iface()
    a = ctx.result(OP, {'ifname': ifname})
    ctx.only_when(a['tick'] is not None, 'this module answers no phydm_tick: there is nothing to diff')
    b = ctx.result(OP, {'ifname': ifname, 'previous': _prev(a)})
    s = b['since']
    ctx.expect(s is not None and s['comparable'] is True, 'the diff says incomparable: %s' % s.get('reason'))
    ctx.expect(s['tick_delta'] == b['tick'] - a['tick'], 'tick_delta %s, ticks %s -> %s'
               % (s['tick_delta'], a['tick'], b['tick']))
    ctx.expect(s['ms_delta'] == (b['tick_ns'] - a['tick_ns']) // 1000000, 'ms_delta does not match the stamps')
    if s['tick_delta'] == 1 and s['ms_delta'] > 0:
        ctx.expect(b['period_ms']['observed'] == s['ms_delta'], 'the period was not measured from consecutive ticks')
    if s['tick_delta'] != 1:
        ctx.expect(b['period_ms']['observed'] is None, 'a period was measured across %d ticks' % s['tick_delta'])
    want = sorted(n for n in b['raw']
                  if isinstance(a['raw'].get(n), int) and isinstance(b['raw'][n], int)
                  and b['raw'][n] < a['raw'][n])
    ctx.expect(s['lowered'] == want, 'lowered %s, the raw blocks give %s' % (s['lowered'], want))
    c = ctx.result(OP, {'ifname': ifname, 'previous': dict(_prev(a), tick=a['tick'] + 1000)})
    ctx.expect(c['since']['reset'] is True, 'a previous from the future did not name a restart')
    d = ctx.result(OP, {'ifname': ifname, 'previous': dict(_prev(a), tick=None, tick_ns=None)})
    ctx.expect(d['since']['comparable'] is False and 'nothing to compare' in d['since']['reason'],
               'a previous answering no tick is not the nothing-to-compare case: %s' % d['since'])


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
        # the kernel's own answer to "is there a link" is the station dump: its one entry is the AP. The
        # driver's carrier and operstate say nothing here - they are up at open, linked or not.
        linked = bool(ctx.result('station.list', {'ifname': ifname})['stations'])
        ctx.expect(r['in_force']['associated'] is linked,
                   'in_force.associated %s, the station dump says %s'
                   % (r['in_force']['associated'], linked))
        ctx.expect(r['in_force']['associated'] is not True or 'cfo' not in r['unavailable'],
                   'an associated station lost its offset: %s' % r['unavailable'].get('cfo'))
        ctx.expect(r['in_force']['associated'] is not False or 'cfo' in r['unavailable'],
                   'an unassociated station claims a tracked offset')
    # in_force is what the state is: the parameter files say what the driver was loaded with
    ctx.expect(r['in_force']['iftype'] == i['iftype'], 'in_force.iftype %s, iface.info %s'
               % (r['in_force']['iftype'], i['iftype']))
    hold = ctx.read(SYS_MOD + '/parameters/rtw_phydm_hold')
    if hold is not None:
        # the parameter is text (the grammar of include/rtw_phydm_hold.h): the field carries it verbatim
        ctx.expect(r['in_force']['phydm_hold_requested'] == hold, 'phydm_hold_requested %s, /sys says %s'
                   % (r['in_force']['phydm_hold_requested'], hold))


def case_both_ops_read_the_same_record(ctx):
    # counters.read and counters.telemetry decode through one function: on one record they cannot disagree,
    # signed rows included; and between a phydm re-init and the tick after it telemetry answers its value
    # rows null while ethtool still carries the re-init's zeroes
    ifname = ctx.need_iface()
    r = ctx.result(OP, {'ifname': ifname})
    stats = dict((c['name'], c['value']) for c in ctx.result('counters.read', {'ifname': ifname})['counters'])
    ctx.only_when(r['labeled'] and 'phydm_ticked' in r['raw'] and 'phydm_ticked' in stats,
                  'this module answers no phydm_ticked: nothing to read back')
    ctx.only_when(r['raw']['phydm_tick'] == stats.get('phydm_tick'),
                  'the tick advanced between the two reads: they are not the same record')
    if stats['phydm_ticked'] == 0:
        for n, v in r['raw'].items():
            if n.startswith('phydm_'):
                ctx.expect(v == stats.get(n), 'the re-init rows disagree with ethtool: %s' % n)
            else:
                ctx.expect(v is None, 'the tick has not run since the re-init, yet %s answers %s' % (n, v))
                ctx.expect(stats.get(n) in (0, None), 'ethtool answers %s = %s after a re-init zeroed it'
                           % (n, stats.get(n)))
        ctx.expect('no_tick_since_init' in r['unavailable'].get('values', ''),
                   'a record no tick has filled answers without saying so: %s' % r['unavailable'])
    else:
        diff = [n for n in r['raw'] if n in stats and r['raw'][n] != stats[n]]
        if stats.get('phydm_fa_fresh') == 0:
            # the tick ran but the ability mask froze the counts: telemetry nulls them while ethtool still
            # carries their last fresh numbers, and says why
            frozen = [n for n in diff if n.startswith(('fa_', 'cca_', 'crc_')) or n == 'edcca_on']
            ctx.expect(all(r['raw'][n] is None for n in frozen),
                       'frozen counts answered a number: %s' % frozen)
            ctx.expect('fa_counter_disabled' in r['unavailable'].get('counts', ''),
                       'counts frozen without a reason: %s' % r['unavailable'])
            diff = [n for n in diff if n not in frozen]
        ctx.expect(not diff, 'counters.read and counters.telemetry disagree on one record: %s' % diff)


def case_missing_interface(ctx):
    ctx.error(OP, {'ifname': 'nosuchif99'}, 'not_found')
