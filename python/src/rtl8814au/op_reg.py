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
import time

from .discovery import Live
from .errors import Rtl8814auError
from .ops import Result, op

# how often reg.set reads the global domain back while the kernel's work applies a hint
POLL_S = 0.05
# how long it waits for a hint whose country is in force already (the kernel may change nothing visible)
SETTLE_S = 1.0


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


def domain(m, a):
    """A GET_REG reply's attributes as a RegDomain."""
    region = a.get('NL80211_ATTR_DFS_REGION')
    name = m.name('nl80211_dfs_regions', region) if region is not None else None
    return {'alpha2': a.get('NL80211_ATTR_REG_ALPHA2'),
            'dfs_region': name[len('NL80211_DFS_'):].lower() if name else 'unset',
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


def read(ctx, wiphys, live=None):
    """{'global': RegDomain, 'adapters': [RegAdapter]} for WIPHYS (indexes of this driver's wiphys), from one
    GET_REG dump and the split wiphy dump. LIVE: the Live to read the wiphys from (default ctx.live)."""
    live = live if live is not None else ctx.live
    m = ctx.manifest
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
    for idx in wiphys:
        w = live.wiphys().get(idx)
        if w is None:
            ctx.warnings.append('wiphy %d went away while the op ran; it is not in the result' % idx)
            continue
        mine = own.get(idx)
        adapters.append({'wiphy': idx, 'phy': w.get('NL80211_ATTR_WIPHY_NAME'),
                         'regdomain': domain(m, mine) if mine is not None else None,
                         'self_managed': bool(mine and mine.get('NL80211_ATTR_WIPHY_SELF_MANAGED_REG')),
                         'channels': channels(live.channels(idx))})
    return {'global': domain(m, glob), 'adapters': adapters}


def ours(live):
    return [i for i in sorted(live.wiphys()) if live.ours(i)]


@op('reg.get')
def reg_get(ctx, adapter=None):
    wiphys = [ctx.live.adapter(adapter)] if adapter is not None else ours(ctx.live)
    return read(ctx, wiphys)


def _global(ctx):
    """The global domain in force now (one GET_REG), as a RegDomain."""
    msgs = ctx.transport.nl80211('NL80211_CMD_GET_REG', {})
    return domain(ctx.manifest, msgs[0]['attrs']) if msgs else None


def _flags(adapter):
    return [(c['freq'], c['flags']) for c in adapter['channels']]


@op('reg.set')
def reg_set(ctx, alpha2):
    """A user regulatory hint (REQ_SET_REG), sent always: the kernel queues it and answers at once
    (regulatory_hint_user), and its regulatory work applies it later, intersects it with a country an AP announced,
    or drops it (__reg_process_hint_user, reg_query_database); a hint whose country is in force already is dropped
    as already set unless an AP's country was intersected (98). So the op reads the global domain back until it
    differs from the one before or its wait ends, and reports what is in force."""
    live = ctx.live
    t0 = time.monotonic()
    wiphys = ours(live)
    before = read(ctx, wiphys)
    cost = time.monotonic() - t0  # what one read-back takes here (the split wiphy dump is the slow part)
    was = before['global']
    previous = {'alpha2': was['alpha2']}
    ctx.nl80211('NL80211_CMD_REQ_SET_REG', {'NL80211_ATTR_REG_ALPHA2': alpha2})
    if ctx.dry_run:
        return Result(dict(before, requested=alpha2, in_force=was['alpha2'] == alpha2), changed=None,
                      previous=previous)
    start = time.monotonic()
    # the wait ends where the time left still covers the read-back twice over (one read-back took `cost`), and no
    # sleep runs past that point; a hint whose country is in force may change nothing visible, so its wait is short
    until = ctx.deadline - 2 * cost
    if was['alpha2'] == alpha2:
        until = min(until, start + SETTLE_S)
    seen = was
    try:
        while True:
            seen = _global(ctx) or seen
            now = time.monotonic()
            if seen != was or now >= until:
                break
            time.sleep(min(POLL_S, until - now))
        # a fresh Live: the wiphys as the kernel's work left them, not the ones read before the hint
        after = read(ctx, wiphys, Live(ctx.transport, ctx.manifest))
    except Rtl8814auError as e:
        if e.code != 'timeout':
            raise
        # the hint is sent: never lose what was read and `previous` to an error envelope
        return Result({'requested': alpha2, 'in_force': seen['alpha2'] == alpha2, 'global': seen, 'adapters': []},
                      changed=True if seen != was else None, previous=previous,
                      warnings=['the op\'s time ran out before the domain and the adapters\' channels were read '
                                'back: global is the last domain read (%s), adapters were not read; reg.get shows '
                                'both, and a larger timeout_ms gives the read-back room' % seen['alpha2']])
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
    if moved:
        old = dict((a['wiphy'], a) for a in before['adapters'])
        for a in after['adapters']:
            if a['wiphy'] in old and _flags(a) == _flags(old[a['wiphy']]):
                warnings.append('the channel flags of %s did not change (only the kernel\'s power limits follow '
                                'the domain): this driver applies the channel plan of its module parameters '
                                'rtw_country_code and rtw_channel_plan, which it reads at load (set them with '
                                'modprobe and reload the module to change them)' % a['phy'])
    return Result(dict(after, requested=alpha2, in_force=in_force), changed=True if moved else None,
                  previous=previous, warnings=warnings)
