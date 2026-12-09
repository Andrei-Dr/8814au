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
from .errors import Rtl8814auError
from .ops import op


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
            'max_eirp_mbm': r.get('NL80211_ATTR_POWER_RULE_MAX_EIRP'), 'cac_ms': r.get('NL80211_ATTR_DFS_CAC_TIME'),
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


def read(ctx, wiphys):
    """{'global': RegDomain, 'adapters': [RegAdapter]} for WIPHYS (indexes of this driver's wiphys), from one
    GET_REG dump and the split wiphy dump."""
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
        w = ctx.live.wiphys().get(idx)
        if w is None:
            ctx.warnings.append('wiphy %d went away while the op ran; it is not in the result' % idx)
            continue
        mine = own.get(idx)
        adapters.append({'wiphy': idx, 'phy': w.get('NL80211_ATTR_WIPHY_NAME'),
                         'regdomain': domain(m, mine) if mine is not None else None,
                         'self_managed': bool(mine and mine.get('NL80211_ATTR_WIPHY_SELF_MANAGED_REG')),
                         'channels': channels(ctx.live.channels(idx))})
    return {'global': domain(m, glob), 'adapters': adapters}


def ours(live):
    return [i for i in sorted(live.wiphys()) if live.ours(i)]


@op('reg.get')
def reg_get(ctx, adapter=None):
    wiphys = [ctx.live.adapter(adapter)] if adapter is not None else ours(ctx.live)
    return read(ctx, wiphys)
