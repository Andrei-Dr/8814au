# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""counters.read: ethtool -S of the adapter, labeled from api/counters.json, with the epoch they count from and
the signed rows decoded. counters.telemetry: the phydm tick's computed values, the same rows gathered with what the
SDK derives from them."""
import errno
import math
import time

from .discovery import Live, module_name
from .errors import Rtl8814auError
from .op_iface import _width
from .op_station import station_dump
from .ops import op
from .transport import TransportError

LABELS = ('kind', 'scope', 'unit', 'domain')


def _stats(ctx, i, live=None):
    """(interface read, names, values): IFACE itself, or for a monitor vif (no ethtool ops of its own) the
    adapter interface on the same wiphy that has them, as LIVE (default the call's view) lists them."""
    live = live or ctx.live
    same = sorted((x for x in live.ifaces().values() if x['wiphy'] == i['wiphy']),
                  key=lambda x: (x['ifname'] != i['ifname'], x['ifindex']))
    for x in same:
        try:
            names, values = ctx.transport.ethtool_stats(x['ifname'])
        except TransportError as e:
            if e.errno == errno.EOPNOTSUPP and e.code is None:
                continue  # this interface has no ethtool statistics (a vif): try the next
            raise
        return x, names, values
    raise Rtl8814auError('not_found', 'no interface of %s\'s adapter answers ethtool -S' % i['ifname'])


def _int(text):
    try:
        return int((text or '').strip())
    except ValueError:
        return None


def _text(text):
    """The content of a parameter that is text rather than a number, as /sys shows it without the trailing
    newline; None when the file could not be read."""
    return None if text is None else text.strip()


def _tele_signed(facts, name, value):
    """ethtool carries every row as a u64; a row the manifest marks signed is the two's complement of its
    value in that u64 (api/counters.json says which), and comes back as the number the row documents. Both ops
    read the rows through this one decode, so they cannot disagree on what a row says."""
    if value is None or not facts.get(name, {}).get('signed'):
        return value
    return value - (1 << 64) if value >= (1 << 63) else value


Z = 1.96  # the 95 % interval of the head-loss estimate


def head_loss(head, hit, orphan, orphan_burst):
    """The share of A-MPDUs that lost their first MPDU (or its PHY status), from the deltas of the four
    rx_mon_ampdu_* counters over one window. The trials are A-MPDUs, not MPDUs (the MPDUs of one A-MPDU fare
    together): b = orphan_burst / n over n = head + orphan_burst, with its Wilson 95 % interval; at b = 0 the
    interval's top is z^2 / (n + z^2), the most the share can be when none was seen. m, the MPDUs without a PHY
    status of their own among all aggregated MPDUs counted, is a point estimate only. Both are lower bounds: two
    runs in a row with one transmitter, rate and seed count as one, and an A-MPDU whose first MPDU was lost can
    still match the one before it. Every ratio whose denominator is 0 is None, never a division error."""
    n = head + orphan_burst
    mpdus = head + hit + orphan
    out = {'n': n, 'b': None, 'b_low': None, 'b_high': None, 'm': float(orphan) / mpdus if mpdus else None,
           'mpdus_per_burst': None, 'reason': None}
    if n == 0:
        out['reason'] = ('no A-MPDU was counted in the window (no first MPDU and no run of unmatched MPDUs): the '
                         'counters count only frames monitor mode delivers to the interface')
        return out
    b = float(orphan_burst) / n
    z2 = Z * Z
    center = (b + z2 / (2 * n)) / (1 + z2 / n)
    half = Z * math.sqrt(b * (1 - b) / n + z2 / (4.0 * n * n)) / (1 + z2 / n)
    out.update(b=b, b_low=max(0.0, center - half), b_high=min(1.0, center + half),
               mpdus_per_burst=float(mpdus) / n)
    return out


@op('counters.read')
def counters_read(ctx, ifname, names=None, domain=None):
    live = ctx.live
    i = live.iface(ifname)
    facts = dict((c['name'], c) for c in ctx.manifest.counters['counters'])
    if domain is not None and not any(c.get('domain') for c in facts.values()):
        raise Rtl8814auError('unavailable', 'counters carry no domain yet: the manifest has no stat table with '
                             'kind, scope, unit and domain', hint='read them without domain and group by name')
    domains = sorted(set(c['domain'] for c in facts.values() if c.get('domain')))
    if domain is not None and domain not in domains:
        raise Rtl8814auError('invalid_argument', 'no counter of this driver is labeled with domain %s' % domain,
                             hint='its domains (api/counters.json): %s' % ', '.join(domains))
    src, have, values = _stats(ctx, i)
    if names is not None:
        missing = sorted(set(names) - set(have))
        if missing:
            raise Rtl8814auError('not_found', 'the module has no counter %s' % ', '.join(missing),
                                 hint='counters.read with no names lists every counter it has')
    labeled = live.match() not in ('absent', 'other_major')
    if live.match() == 'other_major':
        ctx.warnings.append('the module was built from API %s, another MAJOR than this SDK\'s %s: its counters come '
                            'unlabeled' % (live.module()['rtw_api'], ctx.manifest.rtw_api))
    out = []
    for n, v in zip(have, values):
        if names is not None and n not in names:
            continue
        # the signed decode is this SDK's manifest speaking: an other-major module's row keeps the number
        # ethtool carried until a manifest that knows it says otherwise (labeled False says so too)
        entry = {'name': n, 'value': _tele_signed(facts, n, v) if labeled else v}
        c = facts.get(n) if labeled else None
        if c is not None:
            entry.update((k, c.get(k)) for k in LABELS)
        elif labeled:
            ctx.warnings.append('%s is not in the manifest: the module has a counter this SDK does not know' % n)
        if domain is not None and entry.get('domain') != domain:
            continue
        out.append(entry)
    return {'read_from': src['ifname'], 'labeled': labeled, 'counters': out, 'epoch': _epoch(ctx, i, src)}


def _epoch(ctx, i, src, live=None):
    """The record the counters of SRC (the interface read for I) count in: the boot, the interface, the module and
    the adapter's USB device, as LIVE (default the call's view) reports them. Two reads with one epoch count in one
    record."""
    live = live or ctx.live
    phy = live.wiphys().get(i['wiphy'], {}).get('NL80211_ATTR_WIPHY_NAME')
    boot = ctx.transport.read('/proc/sys/kernel/random/boot_id')
    return {'boot_id': boot.strip() if boot else None, 'ifindex': src['ifindex'],
            'srcversion': live.module()['srcversion'], 'rtw_api': live.module()['rtw_api'],
            'usb_devnum': _int(ctx.transport.read('/sys/class/ieee80211/%s/device/../devnum' % phy)) if phy else None}


AMPDU = ('rx_mon_ampdu_head', 'rx_mon_ampdu_hit', 'rx_mon_ampdu_orphan', 'rx_mon_ampdu_orphan_burst')
FILTER = ('mon_fcsfail_if', 'mon_fcsfail_vif')
END_READ_MS = 500  # what the wait leaves of the call for the end read


@op('counters.watch')
def counters_watch(ctx, ifname, duration_ms, names=None):
    live = ctx.live
    i = live.iface(ifname)
    if live.match() in ('absent', 'other_major'):
        raise Rtl8814auError('unavailable', 'the module\'s counters are not labeled by this SDK\'s manifest (its API '
                             'is %s): no kind tells a counter from a gauge, and the estimate needs their meaning'
                             % (live.module()['rtw_api'] or 'not reported'),
                             hint='counters.read reads them unlabeled')
    facts = dict((c['name'], c) for c in ctx.manifest.counters['counters'])
    src, have, values = _stats(ctx, i)
    t0 = time.monotonic()
    start = dict(zip(have, values))
    epoch0 = _epoch(ctx, i, src)
    if names is not None:
        missing = sorted(set(names) - set(have))
        if missing:
            raise Rtl8814auError('not_found', 'the module has no counter %s' % ', '.join(missing),
                                 hint='counters.read with no names lists every counter it has')
        other = sorted(n for n in names if facts.get(n, {}).get('kind') != 'counter')
        if other:
            raise Rtl8814auError('invalid_argument', '%s %s no counter (kind counter in api/counters.json): a '
                                 'delta means nothing for it' % (', '.join(other), 'is' if len(other) == 1 else 'are'),
                                 hint='counters.read reads gauges and thresholds as they are now')
    picked = [n for n in have if (n in names if names is not None else facts.get(n, {}).get('kind') == 'counter')]
    left_ms = max(0, int((ctx.deadline - t0) * 1000) - END_READ_MS)
    if left_ms < duration_ms:
        ctx.warnings.append('duration_ms %d is cut to %d ms, the time left of the call\'s timeout_ms less what the '
                            'end read needs; give a larger timeout_ms to watch longer' % (duration_ms, left_ms))
        duration_ms = left_ms
    time.sleep(duration_ms / 1000.0)
    t1 = time.monotonic()
    # the end read takes a fresh view, not the call's: that one caches the module and the interfaces, so a reload or
    # a recreated interface inside the window would not show in the epoch
    live1 = Live(ctx.transport, ctx.manifest, ctx.warnings)
    i1 = live1.iface(ifname)
    src1, have1, values1 = _stats(ctx, i1, live1)
    end = dict(zip(have1, values1))
    epoch1 = _epoch(ctx, i1, src1, live1)
    why = None
    if epoch1 != epoch0:
        why = ('the epoch changed between the two reads (%s): the module reloaded, the interface was recreated or '
               'the machine rebooted' % ', '.join(k for k in sorted(epoch0) if epoch0[k] != epoch1.get(k)))
    else:
        back = [n for n in have if facts.get(n, {}).get('kind') == 'counter' and n in end and end[n] < start[n]]
        if back:
            why = 'a counter went backward between the two reads: %s' % ', '.join(back)
    counters = [{'name': n, 'unit': facts.get(n, {}).get('unit'), 'start': start[n], 'end': end.get(n),
                 'delta': end[n] - start[n] if why is None and n in end else None} for n in picked]
    gauges0, gauges1 = [start.get(n) for n in FILTER], [end.get(n) for n in FILTER]
    known = None not in gauges0 + gauges1
    flt = {'state': None if gauges1[0] is None else ('fcsfail' if gauges1[0] else 'default'),
           'changed': (gauges0 != gauges1) if known else None,
           'mon_fcsfail_if': gauges1[0], 'mon_fcsfail_vif': gauges1[1]}
    absent = [n for n in AMPDU if n not in have or n not in end]
    if absent:
        loss = dict(head_loss(0, 0, 0, 0), n=None, reason='this module counts no %s (its live counters)'
                    % ', '.join(absent))
    elif why is not None:
        loss = dict(head_loss(0, 0, 0, 0), n=None, reason='the window is not valid: %s' % why)
    elif flt['changed']:
        loss = dict(head_loss(0, 0, 0, 0), n=None, reason='the receive filter changed inside the window '
                    '(mon_fcsfail_if or mon_fcsfail_vif): head and orphan count other things before and after')
    else:
        loss = head_loss(*[end[n] - start[n] for n in AMPDU])
    loss['absent'] = absent
    return {'read_from': src1['ifname'], 'elapsed_ms': int(round((t1 - t0) * 1000)), 'valid': why is None,
            'invalid_reason': why, 'counters': counters, 'head_loss': loss, 'receive_filter': flt, 'epoch': epoch1}


# the ethtool -S rows the phydm tick fills (include/rtw_phydm_tele.h): the names counters.telemetry gathers.
# test_ops_counters fails the moment api/counters.json gains or loses one of these shapes.
TELE_NAMES = (
    'fa_cck', 'fa_ofdm', 'cca_cck', 'cca_ofdm',
    'crc_ok_cck', 'crc_err_cck', 'crc_ok_ofdm', 'crc_err_ofdm', 'crc_ok_ht', 'crc_err_ht',
    'crc_ok_vht', 'crc_err_vht', 'crc_ok_all', 'crc_err_all',
    'edcca_on',
    'nhm_ratio', 'nhm_igi', 'nhm_period', 'nhm_sum', 'nhm_stamp', 'nhm_incl_cca', 'nhm_incl_txon', 'nhm_divider',
    tuple('nhm_bin_%02d' % n for n in range(12)), tuple('nhm_th_%02d' % n for n in range(11)),
    'clm_ratio', 'clm_result', 'clm_period', 'clm_stamp',
    'phydm_tick', 'phydm_tick_ns', 'phydm_period_ms', 'phydm_inits', 'phydm_ticked', 'phydm_fa_fresh',
    'cfo_khz', 'cfo_crystal_cap', 'cfo_adjusted')
TELE_ORDER = tuple(n for g in TELE_NAMES for n in (g if isinstance(g, tuple) else (g,)))
_TELE_CRC = ('cck', 'ofdm', 'ht', 'vht', 'all')
# the rows that describe the record itself, not one tick's measurements: they keep their value when the
# record holds a phydm re-init's zeroes (phydm_ticked 0) instead of a tick's numbers
_TELE_META = ('phydm_tick', 'phydm_tick_ns', 'phydm_period_ms', 'phydm_inits', 'phydm_ticked',
              'phydm_fa_fresh')
# the rows the module's false-alarm ability gates - the counts and the EDCCA flag, whose dbg-port read
# runs only inside the gated function: with phydm_fa_fresh 0 they hold their values from the last tick
# that refreshed them, so the answer nulls them and says so while every other row stays fresh
_TELE_FA = tuple(n for n in TELE_ORDER if n.startswith(('fa_', 'cca_', 'crc_')) or n == 'edcca_on')


def _tele_derived(raw, period_ms):
    """derived from raw alone: per-second rates over the period the answer uses, CRC shares, load and noise
    percentages, the offset the driver averaged. A part whose rows are not in raw is None, not guessed."""
    def g(name):
        return raw.get(name)

    per_s = None if period_ms is None else period_ms / 1000.0

    def rate(name):
        v = g(name)
        return None if v is None or per_s is None else round(v / per_s, 1)

    fa = None if per_s is None or (g('fa_cck') is None and g('fa_ofdm') is None) else {'cck': rate('fa_cck'),
                                                                                        'ofdm': rate('fa_ofdm')}
    cca = None if per_s is None or (g('cca_cck') is None and g('cca_ofdm') is None) else {'cck': rate('cca_cck'),
                                                                                          'ofdm': rate('cca_ofdm')}
    crc = {}
    for t in _TELE_CRC:
        ok, err = g('crc_ok_' + t), g('crc_err_' + t)
        if ok is None or err is None:
            crc[t] = None
        else:
            total = ok + err
            crc[t] = {'total_ppdus': total, 'err_pct': None if not total else round(100.0 * err / total, 2)}
    crc = None if all(crc[t] is None for t in _TELE_CRC) else crc
    clm = None
    if any(g(n) is not None for n in ('clm_ratio', 'clm_result', 'clm_period')):
        clm = {'busy_pct': g('clm_ratio'),
               'busy_ms': None if g('clm_result') is None else g('clm_result') * 4 / 1000.0,
               'period_ms': None if g('clm_period') is None else g('clm_period') * 4 / 1000.0}
    nhm = None
    if any(g(n) is not None for n in ('nhm_ratio', 'nhm_bin_00', 'nhm_period', 'nhm_igi')):
        bins = [g('nhm_bin_%02d' % k) for k in range(12)]
        nhm = {'noise_pct': g('nhm_ratio'),
               'bins_pct': None if any(b is None for b in bins) else [round(b * 100.0 / 255, 2) for b in bins],
               'period_ms': None if g('nhm_period') is None else g('nhm_period') * 4 / 1000.0,
               'igi': g('nhm_igi')}
    cfo = None
    if any(g(n) is not None for n in ('cfo_khz', 'cfo_crystal_cap', 'cfo_adjusted')):
        adj = g('cfo_adjusted')
        cfo = {'khz': g('cfo_khz'), 'crystal_cap': g('cfo_crystal_cap'),
               'adjusted': None if adj is None else bool(adj)}
    edcca = g('edcca_on')
    return {'fa_per_s': fa, 'cca_per_s': cca, 'crc': crc, 'clm': clm, 'nhm': nhm, 'cfo': cfo,
            'edcca_on': None if edcca is None else bool(edcca)}


@op('counters.telemetry')
def counters_telemetry(ctx, ifname, previous=None):
    live = ctx.live
    i = live.iface(ifname)
    if previous is not None:
        if (not isinstance(previous, dict) or not isinstance(previous.get('raw'), dict)
                or not isinstance(previous.get('epoch'), dict)
                or not (previous.get('tick') is None or isinstance(previous.get('tick'), int))
                or not (previous.get('tick_ns') is None or isinstance(previous.get('tick_ns'), int))):
            raise Rtl8814auError('invalid_argument', 'previous must be an earlier counters.telemetry answer',
                                 hint='pass its tick, tick_ns, raw and epoch, or no previous')
    src, have, values = _stats(ctx, i)
    got = dict(zip(have, values))
    labeled = live.match() not in ('absent', 'other_major')
    if live.match() == 'other_major':
        ctx.warnings.append('the module was built from API %s, another MAJOR than this SDK\'s %s: its telemetry is '
                            'not labeled and comes back empty' % (live.module()['rtw_api'], ctx.manifest.rtw_api))
    facts = dict((c['name'], c) for c in ctx.manifest.counters['counters'])
    raw, unsupported = {}, []
    for n in TELE_ORDER:
        if not labeled:
            unsupported.append(n)
        elif n in got:
            raw[n] = _tele_signed(facts, n, got[n])
        else:
            unsupported.append(n)
    phy = live.wiphys().get(i['wiphy'], {}).get('NL80211_ATTR_WIPHY_NAME')
    boot = ctx.transport.read('/proc/sys/kernel/random/boot_id')
    epoch = {'boot_id': boot.strip() if boot else None, 'ifindex': src['ifindex'],
             'srcversion': live.module()['srcversion'], 'rtw_api': live.module()['rtw_api'],
             'usb_devnum': _int(ctx.transport.read('/sys/class/ieee80211/%s/device/../devnum' % phy)) if phy else None}
    tick, tick_ns = raw.get('phydm_tick'), raw.get('phydm_tick_ns')
    # a period of 0 is no period: dividing a tick's counts by 0 is not a rate. Unknown stays unknown: the parts
    # that need a period answer null, never a guess, and staleness is not decided without one.
    nominal = raw.get('phydm_period_ms') or None
    period = {'nominal': nominal, 'observed': None, 'used': nominal}
    # phydm was re-initialized - it starts with the hardware, on an open, IPS leave or resume that runs
    # after the chip was powered down (not on an open that leaves the chip powered) - and the tick has not
    # run since: the value rows are the re-init's zeroes, not some tick's numbers. Null before anything
    # compares two reads, so a re-init's zeroes never read as values that "lowered"
    # (unavailable.values says why).
    no_tick = raw.get('phydm_ticked') == 0
    if no_tick:
        for n in TELE_ORDER:
            if n not in _TELE_META:
                raw[n] = None
    # the tick ran but the false-alarm ability is off, so the tick did not refresh the counts it gates
    # (phydm_fa_fresh 0): those rows hold numbers from the last fresh tick and answer null; the rest is current
    no_fa = not no_tick and raw.get('phydm_fa_fresh') == 0
    if no_fa:
        for n in _TELE_FA:
            raw[n] = None
    # the record's age, on the clock the tick stamps: CLOCK_BOOTTIME itself where the platform reads it,
    # /proc/uptime (the same clock, 10 ms granularity) where it does not
    age = None
    if tick_ns is not None:
        boot = ctx.transport.boottime_ns()
        if boot is not None:
            now_ms = boot // 1000000
        else:
            uptime = ctx.transport.read('/proc/uptime')
            try:
                now_ms = int(float(uptime.split()[0]) * 1000)
            except (TypeError, ValueError, AttributeError, IndexError):
                now_ms = None
        if now_ms is not None and now_ms >= tick_ns // 1000000:
            ms = now_ms - tick_ns // 1000000
            age = {'ms': ms, 'stale': None if nominal is None else ms > 3 * nominal}
    since = None
    if previous is not None:
        pe = previous['epoch']
        if any(pe.get(k) != epoch[k] for k in epoch):
            since = {'comparable': False, 'reason': 'the epoch changed: the module reloaded, the interface was '
                    'recreated, or the machine rebooted; the two reads do not count in the same record',
                     'tick_delta': None, 'ticks_between': None, 'ms_delta': None, 'reset': None, 'lowered': None}
        elif tick is None or tick_ns is None or previous.get('tick') is None or previous.get('tick_ns') is None:
            since = {'comparable': False, 'reason': 'this module answers no phydm_tick: there is nothing to compare',
                     'tick_delta': None, 'ticks_between': None, 'ms_delta': None, 'reset': None, 'lowered': None}
        else:
            td = tick - previous['tick']
            md = (tick_ns - previous['tick_ns']) // 1000000
            prev_raw = previous['raw']
            # a phydm re-init counts itself in phydm_inits and keeps the tick and the stamp, so it reads as the
            # inits going up; a tick that went backwards is a restart too (an older module's only sign of one)
            pi, ri = prev_raw.get('phydm_inits'), raw.get('phydm_inits')
            since = {'comparable': True, 'reason': None, 'tick_delta': td,
                     'ticks_between': td - 1 if td >= 1 else None, 'ms_delta': md,
                     'reset': td < 0 or (ri is not None and pi is not None and ri > pi),
                     'lowered': sorted(n for n in raw if isinstance(prev_raw.get(n), int) and isinstance(raw[n], int)
                                     and raw[n] < prev_raw[n])}
            if (td == 1 and md > 0 and not since['reset'] and nominal is not None
                    and 0.5 * nominal <= md <= 1.5 * nominal):
                # the two reads bracket exactly one tick, and one tick's span at most: that window is what the
                # last tick's counts count for
                period['observed'] = md
                period['used'] = md
            elif td != 0 and nominal is not None:
                # the gauges hold one tick's counts only: dividing them by anything but that tick's window - a
                # gap of ticks, a re-init's idle span, a tick that stopped - spreads them over time they did not
                # count; the nominal period is used and the answer says why
                if td != 1:
                    why = ('the previous read is %d ticks from this one' % td)
                elif since['reset']:
                    why = ('phydm was re-initialized between the two reads: the %d ms between the stamps cover '
                           'the time phydm was not ticking, not only the window the last tick counted' % md)
                else:
                    why = ('the %d ms between the two stamps is not within half a period of the %d ms the tick '
                           'runs on: the tick paused, and the span covers time its counts did not' % (md, nominal))
                ctx.warnings.append('%s: the per-second rates divide the last tick\'s counts by the nominal '
                                    'period, not by the time between the reads' % why)
    attrs = i['attrs']
    link = ctx.transport.link(i['ifname'])
    # association as nl80211 answers it: the station dump of the interface IS its link (the one entry is the AP
    # it is connected to, none is not associated). The carrier this driver puts up at open, with or without a
    # link, is what operstate reports, so operstate cannot answer this question.
    associated = None
    if i['iftype'] == 'station':
        try:
            associated = bool(station_dump(ctx, i['ifindex']))
        except TransportError as e:
            if e.errno != errno.ENOENT:
                raise
            associated = None  # the interface went away under the read: unknown, not false
    mod = module_name(ctx.manifest)
    in_force = {'iftype': i['iftype'], 'up': None if link is None else bool(link['up']),
                'associated': associated,
                'freq_mhz': attrs.get('NL80211_ATTR_WIPHY_FREQ'),
                'width': _width(ctx, attrs.get('NL80211_ATTR_CHANNEL_WIDTH'), 'width of %s' % ifname),
                'adaptivity_en_requested': _int(ctx.transport.read('/sys/module/%s/parameters/rtw_adaptivity_en' % mod)),
                'phydm_hold_requested': _text(ctx.transport.read('/sys/module/%s/parameters/rtw_phydm_hold' % mod))}
    unavailable = {}
    if i['iftype'] != 'station':
        unavailable['cfo'] = ('the carrier frequency offset is tracked only while a station interface is associated; '
                              '%s is a %s interface' % (ifname, i['iftype'] or 'unknown-type'))
    elif associated is False:
        unavailable['cfo'] = ('%s is not associated: the offset is tracked only while a station interface is'
                              % ifname)
    if no_tick:
        unavailable['values'] = ('no_tick_since_init: phydm was re-initialized since its last tick (phydm_inits '
                                 'counts them, phydm_ticked 0 says none has run since); its value rows are its '
                                 'zeroes until the next tick fills them, so they answer null')
    if no_fa:
        unavailable['counts'] = ('fa_counter_disabled: ODM_BB_FA_CNT is off in the module\'s ability mask, so the '
                                 'tick copied the record without refreshing the fa_*, cca_* and crc_* counts or '
                                 'the edcca_on flag, whose dbg-port read runs only inside that masked function '
                                 '(phydm_fa_fresh 0 says so); the numbers they hold are from the last tick that '
                                 'refreshed them, so they answer null while every other row stays current')
    if nominal is None and raw.get('fa_cck') is not None:
        unavailable['rates'] = ('the record answers no phydm_period_ms: the per-second rates would divide the '
                                'tick\'s counts by an unknown period, so derived.fa_per_s and derived.cca_per_s '
                                'answer null')
    derived = _tele_derived(raw, period['used'])
    return {'read_from': src['ifname'], 'labeled': labeled, 'tick': tick, 'tick_ns': tick_ns, 'age': age,
            'period_ms': period, 'raw': raw, 'derived': derived,
            'unsupported': unsupported, 'unavailable': unavailable, 'since': since,
            'in_force': in_force, 'epoch': epoch}
