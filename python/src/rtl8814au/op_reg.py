# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The regulatory domain: reg.get and reg.set.

The kernel holds a global domain (the country it was told, or 00, the world)
and, for a wiphy whose driver registered one, a domain of the wiphy's own;
GET_REG's dump answers both. What an adapter may use is in its channels as
the kernel has them now (the split wiphy dump): this driver re-applies its
own channel plan to its channels' flags whenever the domain changes, so the
channels, not the global domain, say what the adapter does.
"""
import errno
import time

from .discovery import Live, module_name, sys_module
from .errors import Rtl8814auError
from .ops import Result, op
from .transport import TransportError

# how often reg.set reads the global domain back while the kernel's work applies a hint
POLL_S = 0.05
# how long it waits for a hint whose country is in force already (the kernel may change nothing visible)
SETTLE_S = 1.0
# how long it waits, from the moment the global domain moved, for an adapter's plan rows to take the country: the
# driver's command thread applies it a moment after the hint (rows last); a 00 hint brings back the load-time plan,
# which the rows do not name ahead, so rows that do not move by then may be that plan already
ROWS_WAIT_S = 2.0


def plan_names(m):
    """(chplan row, country row, user-hint parameter) as the catalog's x-regplan names them, and the facts of
    those names this SDK's manifest lacks ('counter NAME', 'param NAME'). The rows are the ethtool -S rows of the
    channel plan in force and of its country (first letter * 256 + second, 0 for a plan chosen by id), device
    scope, which the driver writes last after a user's country was applied; the parameter lets a user's country
    select the plan. Rule C3 holds each name to api/counters.json, api/params.json or api/pending.json; a name the
    manifest lacks is one this SDK cannot vouch for, so no plan is read under it."""
    rp = m.catalog.get('x-regplan') or {}
    want = [(role, kind, (rp.get(role) or {}).get(kind)) for role, kind in
            (('chplan', 'counter'), ('country', 'counter'), ('user_hint', 'param'))]
    have = {'counter': set(c['name'] for c in m.counters['counters']),
            'param': set(p['name'] for p in m.params['params'])}
    missing = ['%s %s' % (kind, name) if name else 'x-regplan %s' % role
               for role, kind, name in want if name not in have[kind]]
    return tuple(name for _, _, name in want), missing


def _bits(manifest, enum, prefix, value):
    """The names of the single-bit members of ENUM set in VALUE, lowercase without PREFIX, in enum order; a bit
    no member names is bitN (never dropped)."""
    out = []
    seen = 0
    for name, v in manifest.enums[enum]:
        if name.startswith('__') or v <= 0 or v & (v - 1) or not value & v or seen & v:
            continue
        out.append(name[len(prefix):].lower())
        seen |= v
    rest = value & ~seen
    bit = 0
    while rest:
        if rest & 1:
            out.append('bit%d' % bit)
        rest >>= 1
        bit += 1
    return out


def _rule(m, r):
    return {'start_khz': r.get('NL80211_ATTR_FREQ_RANGE_START'), 'end_khz': r.get('NL80211_ATTR_FREQ_RANGE_END'),
            'max_bw_khz': r.get('NL80211_ATTR_FREQ_RANGE_MAX_BW'),
            'max_ant_gain_mbi': r.get('NL80211_ATTR_POWER_RULE_MAX_ANT_GAIN'),
            'max_eirp_mbm': r.get('NL80211_ATTR_POWER_RULE_MAX_EIRP'),
            'max_psd_dbm_mhz': r.get('NL80211_ATTR_POWER_RULE_PSD'), 'cac_ms': r.get('NL80211_ATTR_DFS_CAC_TIME'),
            'flags': _bits(m, 'nl80211_reg_rule_flags', 'NL80211_RRF_', r.get('NL80211_ATTR_REG_RULE_FLAGS') or 0)}


def domain(m, a, warnings, where):
    """A GET_REG reply's attributes as a RegDomain; WHERE names the domain in the warning of an unknown DFS region.
    nl80211_put_regdom puts NL80211_ATTR_DFS_REGION only when it is not 0, so an absent one is the kernel's 0."""
    return {'alpha2': a.get('NL80211_ATTR_REG_ALPHA2'),
            'dfs_region': m.uapi_word('nl80211_dfs_regions', a.get('NL80211_ATTR_DFS_REGION', 0), warnings,
                                      'dfs_region of %s' % where),
            'rules': [_rule(m, r) for r in a.get('NL80211_ATTR_REG_RULES') or []]}


def channels(bands):
    """RegChannels by frequency, from Live.channels() of a wiphy (the one channel decoder of the SDK): its flags
    with disabled first, as the uAPI orders the frequency attributes."""
    out = []
    for b in bands.values():
        for freq, c in b['freqs'].items():
            out.append({'freq': freq, 'flags': (['disabled'] if c['disabled'] else []) + c['flags'],
                        'max_tx_power_mbm': c['max_tx_power_mbm'], 'dfs_state': c['dfs_state'],
                        'dfs_cac_ms': c['dfs_cac_ms']})
    return sorted(out, key=lambda c: c['freq'])


def _plan_rows(ctx, live, wiphy, rows):
    """(RegPlan, the netdev read, why) of WIPHY's adapter from its ethtool -S ROWS (the chplan and country rows'
    names). The rows are device scope: any netdev of the adapter that answers. Without them RegPlan and the netdev
    are None and WHY says what was missing: no interface of the adapter answers ethtool -S (a monitor vif answers
    none), or the module reports no such rows (a build without the driver's channel plan rows)."""
    answered = None
    for x in sorted((x for x in live.ifaces().values() if x['wiphy'] == wiphy), key=lambda x: x['ifindex']):
        p = _plan_of(ctx, x['ifname'], rows)
        if p is _NO_ETHTOOL:
            continue
        if p is not None:
            return p, x['ifname'], None
        answered = x['ifname']
        break
    if answered is None:
        return None, None, 'no interface of it answers ethtool -S (a monitor interface answers none)'
    return None, None, 'the module reports no rows %s on %s' % (', '.join(rows), answered)


_NO_ETHTOOL = object()


def _plan_of(ctx, ifname, rows):
    """IFNAME's RegPlan from its ethtool -S ROWS (chplan, country), None without the rows, _NO_ETHTOOL when IFNAME
    answers no ethtool -S (a monitor vif)."""
    try:
        names, values = ctx.transport.ethtool_stats(ifname)
    except TransportError as e:
        if e.errno in (errno.EOPNOTSUPP, errno.ENODEV):
            return _NO_ETHTOOL
        raise
    got = dict(zip(names, values))
    if not all(r in got for r in rows):
        return None
    return {'chplan': got[rows[0]], 'country': _country(got[rows[1]])}


def _country(c):
    """The country row C (first letter * 256 + second, 0 for a plan chosen by id) as its two letters, None for 0;
    a value that spells no two ASCII uppercase letters is 'unknown:<C>' (the raw value, never a guess)."""
    if not c:
        return None
    hi, lo = c >> 8, c & 0xff
    if 0x41 <= hi <= 0x5a and 0x41 <= lo <= 0x5a:
        return chr(hi) + chr(lo)
    return 'unknown:%d' % c


def _warn_once(ctx, w):
    """read() runs before and after a hint: each warning once."""
    if w not in ctx.warnings:
        ctx.warnings.append(w)


def _unknown_country(ctx, phy, plan, row):
    """The warning for an adapter whose country ROW reads unknown."""
    if plan is None or not (plan['country'] or '').startswith('unknown:'):
        return
    _warn_once(ctx, 'the %s row of %s reads %s, which spells no two-letter country code: the plan\'s country is '
               'reported as %s' % (row, phy, plan['country'][len('unknown:'):], plan['country']))


def read(ctx, wiphys, live=None):
    """{'global': RegDomain, 'adapters': [RegAdapter]} for WIPHYS (indexes of this driver's wiphys), from one
    GET_REG dump, the split wiphy dump and each adapter's plan rows. LIVE: the Live to read the wiphys from
    (default ctx.live). Returns (that, {wiphy: the netdev its plan rows were read from, or None}). A plan that is
    not read is null with a warning that says why, never silently."""
    live = live if live is not None else ctx.live
    m = ctx.manifest
    names, missing = plan_names(m)
    glob = None
    own = {}
    for msg in ctx.transport.nl80211('NL80211_CMD_GET_REG', {}, dump=True):
        a = msg['attrs']
        if 'NL80211_ATTR_WIPHY' in a:
            own[a['NL80211_ATTR_WIPHY']] = a
        elif glob is None:
            glob = a
    if glob is None:
        raise Rtl8814auError('kernel', 'GET_REG answered no global regulatory domain',
                             hint='the kernel has not set up its regulatory domain yet; try again')
    adapters = []
    netdevs = {}
    for idx in wiphys:
        w = live.wiphys().get(idx)
        if w is None:
            ctx.warnings.append('wiphy %d went away while the op ran; it is not in the result' % idx)
            continue
        mine = own.get(idx)
        phy = w.get('NL80211_ATTR_WIPHY_NAME')
        if missing:
            plan, netdevs[idx] = None, None
            _warn_once(ctx, 'the plan of %s is not read: this SDK\'s manifest has no %s (api/counters.json, '
                       'api/params.json), so it cannot vouch for the names the driver reports its channel plan '
                       'under' % (phy, ', '.join(missing)))
        else:
            plan, netdevs[idx], why = _plan_rows(ctx, live, idx, names[:2])
            if why:
                _warn_once(ctx, 'the plan of %s is not read: %s' % (phy, why))
            _unknown_country(ctx, phy, plan, names[1])
        adapters.append({'wiphy': idx, 'phy': phy,
                         'regdomain': domain(m, mine, ctx.warnings, phy) if mine is not None else None,
                         'self_managed': bool(mine and mine.get('NL80211_ATTR_WIPHY_SELF_MANAGED_REG')),
                         'channels': channels(live.channels(idx)), 'plan': plan})
    return {'global': domain(m, glob, ctx.warnings, 'the global domain'), 'adapters': adapters}, netdevs


def ours(live):
    return [i for i in sorted(live.wiphys()) if live.ours(i)]


@op('reg.get')
def reg_get(ctx, adapter=None):
    wiphys = [ctx.live.adapter(adapter)] if adapter is not None else ours(ctx.live)
    return read(ctx, wiphys)[0]


def _global(ctx):
    """The global domain in force now (one GET_REG), as a RegDomain."""
    msgs = ctx.transport.nl80211('NL80211_CMD_GET_REG', {})
    return domain(ctx.manifest, msgs[0]['attrs'], ctx.warnings, 'the global domain') if msgs else None


def _flags(adapter):
    return [(c['freq'], c['flags']) for c in adapter['channels']]


def _followed(now, before, alpha2):
    """Whether an adapter's plan rows show the hint taken: the country asked; for 00 (the load-time plan, which
    the rows do not name ahead) rows that moved."""
    if now is None:
        return False
    return now != before if alpha2 == '00' else now['country'] == alpha2


def _rows(a):
    plan = a['plan']
    return 'its rows read plan %s, country %s' % (plan['chplan'], plan['country'] or 'none: a plan chosen by id')


def _again(alpha2):
    """How to have the kernel pass ALPHA2 on again: it drops a hint for the country in force (ALREADY_SET)."""
    if alpha2 == '00':
        return 'reg.set with another country, then reg.set 00'
    return 'reg.set 00, then reg.set %s' % alpha2


def _hint_off(ctx, a, alpha2):
    """The warning for adapter A whose module's rtw_regd_user_hint read 0 before the hint: the driver keeps its plan
    on a user's country. The fix sets the parameter (params.set only when this SDK's manifest has it as live) and
    sends the country again after another one."""
    hint = plan_names(ctx.manifest)[0][2]
    p = dict((x['name'], x) for x in ctx.manifest.params['params']).get(hint)
    module = module_name(ctx.manifest)
    if p is not None and p['live']:
        how = 'params.set %s 1' % hint
    else:
        how = ('as root, write 1 to %s/parameters/%s, or load the module with modprobe %s %s=1'
               % (sys_module(ctx.manifest), hint, module, hint))
    return ('%s keeps its channel plan (%s): %s is 0, so the driver does not take a user\'s country into its plan. '
            'To let it: set %s to 1 (%s), then send the country again after another one, since the kernel drops a '
            'hint for the country in force (%s)' % (a['phy'], _rows(a), hint, hint, how, _again(alpha2)))


def _not_followed(a, alpha2):
    """The warning for adapter A whose plan rows did not take ALPHA2 while its module lets a user's country select
    the plan. Nothing the SDK reads tells a suspended adapter (the change is owed until it resumes) from one that
    does not follow, so the warning names both."""
    return ('%s did not take %s into its channel plan before the op\'s wait ended (%s): its EEPROM enforces its '
            'channel plan, or the driver has no channel plan for %s; or the adapter is suspended, and the driver '
            'applies the country when it resumes (reg.get shows the plan in force)' % (a['phy'], alpha2, _rows(a),
                                                                                       alpha2))


@op('reg.set')
def reg_set(ctx, alpha2):
    """A user regulatory hint (REQ_SET_REG), sent always: the kernel queues it and answers at once
    (regulatory_hint_user), and its regulatory work applies it later, intersects it with a country an AP announced,
    or drops it (__reg_process_hint_user, reg_query_database); a hint whose country is in force already is dropped
    as already set unless an AP's country was intersected (98). So the op reads the global domain back until it
    differs from the one before or its wait ends. An adapter whose module reports its channel plan (the rows
    reg_chplan, reg_country, which the driver writes last, after the channels and the TX power followed a hint) is
    then read until its rows show the country, so the channels read after are the ones the driver applied."""
    live = ctx.live
    t0 = time.monotonic()
    wiphys = ours(live)
    before, netdevs = read(ctx, wiphys)
    cost = time.monotonic() - t0  # what one read-back takes here (the split wiphy dump is the slow part)
    was = before['global']
    previous = {'alpha2': was['alpha2']}
    plans = dict((a['wiphy'], a['plan']) for a in before['adapters'] if a['plan'] is not None)
    # read before the hint: at 0 the driver keeps its plan on a user's country, so there is nothing to wait for
    names = plan_names(ctx.manifest)[0]
    hint_off = bool(plans) and (ctx.transport.read(sys_module(ctx.manifest) + '/parameters/' + names[2])
                                or '').strip() == '0'
    waiting = {} if hint_off else dict(plans)
    # the wait ends where the time left still covers the read-back twice over (one read-back took `cost`); when it
    # is past already, the hint is not sent: a persistent change whose result could not be read back is not made
    until = ctx.deadline - 2 * cost
    if not ctx.dry_run and time.monotonic() >= until:
        raise Rtl8814auError('timeout', 'the op\'s time left (timeout_ms %d) cannot cover reading the domain back '
                             'after the hint (one read took %d ms); nothing was sent'
                             % (round((ctx.deadline - t0) * 1000), round(cost * 1000)), retryable=True,
                             hint='give the op more time (timeout_ms, --timeout-ms)')
    ctx.nl80211('NL80211_CMD_REQ_SET_REG', {'NL80211_ATTR_REG_ALPHA2': alpha2})
    if ctx.dry_run:
        return Result(dict(before, requested=alpha2, in_force=was['alpha2'] == alpha2), changed=None,
                      previous=previous)
    start = time.monotonic()
    # no sleep runs past the end of the wait; a hint whose country is in force may change nothing visible, so its
    # wait is short
    if was['alpha2'] == alpha2:
        until = min(until, start + SETTLE_S)
    seen = was
    moved_at = None
    try:
        while True:
            seen = _global(ctx) or seen
            now = time.monotonic()
            if seen != was and moved_at is None:
                moved_at = now
            if moved_at is not None:
                if seen['alpha2'] != alpha2:
                    break  # another domain (98, a hint from elsewhere): no plan takes it
                for w in list(waiting):
                    p = _plan_of(ctx, netdevs[w], names[:2])
                    if p is _NO_ETHTOOL or _followed(p, waiting[w], alpha2):
                        del waiting[w]  # followed, or its netdev went away (the read-back says which)
                now = time.monotonic()  # the rows reads took time
                if not waiting or now >= moved_at + ROWS_WAIT_S:
                    break
            if now >= until:
                break
            time.sleep(min(POLL_S, until - now))
        # a fresh Live: the wiphys as the kernel's work left them, not the ones read before the hint
        after = read(ctx, wiphys, Live(ctx.transport, ctx.manifest, ctx.warnings))[0]
    except (Rtl8814auError, TransportError) as e:
        # the hint is sent: never lose what was read and `previous` to an error envelope
        if isinstance(e, Rtl8814auError) and e.code == 'timeout':
            why = ('the op\'s time ran out before the domain and the adapters\' channels were read back: global is '
                   'the last domain read (%s), adapters were not read; reg.get shows both, and a larger timeout_ms '
                   'gives the read-back room' % seen['alpha2'])
        else:
            why = ('reading the domain and the adapters back after the hint failed (%s): global is the last domain '
                   'read (%s), adapters were not read; reg.get shows both' % (e.message, seen['alpha2']))
        return Result({'requested': alpha2, 'in_force': seen['alpha2'] == alpha2, 'global': seen, 'adapters': []},
                      changed=True if seen != was else None, previous=previous, warnings=[why])
    got = after['global']['alpha2']
    moved = after['global'] != was
    in_force = got == alpha2
    warnings = []
    if not moved and in_force:
        warnings.append('regulatory domain %s was in force already and reads back unchanged: the hint changed '
                        'nothing visible, and the kernel most likely dropped it as already set (it processes a hint '
                        'for the country in force only after an AP\'s country was intersected, which reads back '
                        'as 98)' % got)
    elif not moved:
        warnings.append('the kernel\'s regulatory domain did not change before the op\'s wait ended: it is still %s, '
                        'not the %s asked. The kernel drops a hint for a code its regulatory database does not '
                        'have, and one that comes while an earlier hint is not yet applied; reg.get shows the '
                        'domain in force, and reg.set again sends another hint' % (got, alpha2))
    elif not in_force:
        warnings.append('the kernel\'s regulatory domain changed to %s, not the %s asked%s; a hint from elsewhere '
                        'at the same time reads the same' % (got, alpha2, ' (98: the country asked intersected with '
                                                             'one an AP announced)' if got == '98' else ''))
    old = dict((a['wiphy'], a) for a in before['adapters'])
    replanned = False
    for a in after['adapters']:
        prev = old.get(a['wiphy'])
        if prev is None:
            continue
        if prev['plan'] is not None:
            replanned = replanned or a['plan'] != prev['plan']
            if a['plan'] is None:
                warnings.append('the channel plan rows of %s could not be read back after the hint (its netdev went '
                                'away or stopped answering ethtool -S); reg.get shows the plan once it answers'
                                % a['phy'])
            elif hint_off and (moved or (in_force and alpha2 != '00' and a['plan']['country'] != alpha2)):
                warnings.append(_hint_off(ctx, a, alpha2))
            elif not in_force or alpha2 == '00' or a['plan']['country'] == alpha2:
                pass
            elif moved:
                warnings.append(_not_followed(a, alpha2))
            else:
                warnings.append('%s\'s channel plan is not %s (%s) though %s is in force: the kernel dropped the hint '
                                'as already set, so the driver was not told; send another country first (%s)'
                                % (a['phy'], alpha2, _rows(a), alpha2, _again(alpha2)))
        elif moved and _flags(a) == _flags(prev):
            warnings.append('the channel flags of %s did not change (only the kernel\'s power limits follow '
                            'the domain): this driver applies the channel plan of its module parameters '
                            'rtw_country_code and rtw_channel_plan, which it reads at load (set them with '
                            'modprobe and reload the module to change them)' % a['phy'])
    return Result(dict(after, requested=alpha2, in_force=in_force), changed=True if moved or replanned else None,
                  previous=previous, warnings=warnings)
