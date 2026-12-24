# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""iface.set_bitrates: the TX rate mask of `iw dev IF set bitrates`, per band, checked against the live wiphy.

nl80211 carries it as NL80211_CMD_SET_TX_BITRATE_MASK with NL80211_ATTR_TX_RATES
nested by band number (enum nl80211_band), each band the attributes of enum
nl80211_tx_rate_attributes: legacy rates in 500 kbps units, HT MCS indexes,
struct nl80211_txrate_vht (one MCS bitmap per stream) and the guard interval.
A band not given, or a field of it not given, keeps every rate the band has;
no bands at all clears the mask. The kernel checks each rate against the band
(nl80211_parse_tx_bitrate_mask): HT against its RX MCS mask, VHT against its TX
MCS map; this op checks the same against the live dump first, so nothing is
sent that the kernel would refuse for a rate. There is no read path for the
mask in nl80211, so the result is the request as the driver took it.
"""
import errno
import struct

from .errors import Rtl8814auError
from .op_power_save import own_interface
from .ops import Result, op
from .transport import TransportError

GI = {'default': 'NL80211_TXRATE_DEFAULT_GI', 'sgi': 'NL80211_TXRATE_FORCE_SGI', 'lgi': 'NL80211_TXRATE_FORCE_LGI'}
VHT_NSS_MAX = 8  # NL80211_VHT_NSS_MAX: struct nl80211_txrate_vht holds one bitmap per stream


def _mbps(units):
    """A rate in 100 kbps (NL80211_BITRATE_ATTR_RATE) as Mbps: 55 -> 5.5, 60 -> 6."""
    return units // 10 if units % 10 == 0 else units / 10.0


def _band_caps(m, live, idx):
    """{band word: {'num', 'rates' (100 kbps) or None, 'ht' (MCS set) or None, 'vht' (bitmap per stream) or None}}
    of wiphy IDX as the dump reports it now; None where the dump carries nothing to check against."""
    out = {}
    for band, b in sorted((live.wiphys().get(idx, {}).get('NL80211_ATTR_WIPHY_BANDS') or {}).items()):
        name = m.name('nl80211_band', band)
        word = name[len('NL80211_BAND_'):].lower() if name else str(band)
        rates = [r['NL80211_BITRATE_ATTR_RATE'] for r in b.get('NL80211_BAND_ATTR_RATES') or []
                 if 'NL80211_BITRATE_ATTR_RATE' in r] or None
        ht = b.get('NL80211_BAND_ATTR_HT_MCS_SET')
        ht = set(n for n in range(77) if bytes(ht)[n // 8] & (1 << (n % 8))) if ht and len(ht) >= 10 else None
        vht = b.get('NL80211_BAND_ATTR_VHT_MCS_SET')
        if vht and len(vht) >= 6:
            tx_map = struct.unpack_from('<H', bytes(vht), 4)[0]  # struct ieee80211_vht_mcs_info: tx_mcs_map
            vht = [{0: 0xff, 1: 0x1ff, 2: 0x3ff}.get((tx_map >> (2 * n)) & 3, 0) for n in range(VHT_NSS_MAX)]
        else:
            vht = None
        out[word] = {'num': band, 'rates': rates, 'ht': ht, 'vht': vht}
    return out


def _refuse(what, band, takes):
    raise Rtl8814auError('invalid_argument', '%s: the %s band of this adapter lacks it; nothing was sent' % (what, band),
                         hint='the %s band takes %s (adapter.capabilities and the split wiphy dump list them)'
                         % (band, takes))


def _one_band(word, spec, caps, warnings):
    """(nl80211 attributes, result entry) of one band's request, checked against CAPS (None: not checkable)."""
    attrs, entry = {}, {'legacy_mbps': None, 'legacy_raw': None, 'ht_mcs': None, 'vht_mcs': None, 'vht_raw': None,
                        'gi': spec.get('gi', 'default')}
    if 'legacy' in spec:
        units = [int(round(r * 10)) for r in spec['legacy']]  # 100 kbps, as the band lists its rates
        if caps['rates'] is not None:
            bad = [r for r, u in zip(spec['legacy'], units) if u not in caps['rates']]
            if bad:
                _refuse('legacy %s Mbps' % ', '.join('%g' % r for r in bad), word,
                        'legacy %s Mbps' % ', '.join('%g' % _mbps(u) for u in caps['rates']))
        if any(u % 5 for u in units):
            raise Rtl8814auError('invalid_argument', 'legacy rates go out in 500 kbps units; %s is none; nothing was '
                                 'sent' % spec['legacy'])
        attrs['NL80211_TXRATE_LEGACY'] = [u // 5 for u in units]
        entry['legacy_mbps'], entry['legacy_raw'] = list(spec['legacy']), attrs['NL80211_TXRATE_LEGACY']
    if 'ht_mcs' in spec:
        if caps['ht'] is not None and set(spec['ht_mcs']) - caps['ht']:
            _refuse('ht_mcs %s' % sorted(set(spec['ht_mcs']) - caps['ht']), word,
                    'HT MCS %s' % (sorted(caps['ht']) or 'none'))
        attrs['NL80211_TXRATE_HT'] = list(spec['ht_mcs'])
        entry['ht_mcs'] = list(spec['ht_mcs'])
    if 'vht_mcs' in spec:
        per = spec['vht_mcs']
        if len(per) > VHT_NSS_MAX:
            raise Rtl8814auError('invalid_argument', 'vht_mcs names %d streams; nl80211 carries %d; nothing was sent'
                                 % (len(per), VHT_NSS_MAX))
        maps = [sum(1 << x for x in mcs) for mcs in per] + [0] * (VHT_NSS_MAX - len(per))
        if caps['vht'] is not None and any(v & ~w for v, w in zip(maps, caps['vht'])):
            _refuse('vht_mcs %s' % per, word, 'VHT MCS per stream %s' % [[x for x in range(10) if w & (1 << x)]
                                                                       for w in caps['vht'] if w])
        if caps['vht'] is None and caps['rates'] is not None:
            _refuse('vht_mcs %s' % per, word, 'no VHT')
        attrs['NL80211_TXRATE_VHT'] = list(struct.pack('=8H', *maps))
        entry['vht_mcs'], entry['vht_raw'] = [list(x) for x in per], attrs['NL80211_TXRATE_VHT']
    if 'gi' in spec:
        attrs['NL80211_TXRATE_GI'] = GI[spec['gi']]
    return attrs, entry


@op('iface.set_bitrates')
def iface_set_bitrates(ctx, ifname, bands=None):
    m = ctx.manifest
    live = ctx.live
    i = live.iface(ifname)
    if live.role(ifname) == 'vif':
        raise Rtl8814auError('wrong_state', '%s is the adapter\'s monitor vif, which transmits at the rate each '
                             'injected frame names (the driver refuses a mask there); nothing was sent' % ifname,
                             hint='a rate mask is an interface\'s own: {"ifname": "%s", ...}'
                             % own_interface(live, i))
    caps = _band_caps(m, live, i['wiphy'])
    warnings = []
    sent, result = {}, {}
    for word, spec in sorted((bands or {}).items()):
        if word not in caps:
            raise Rtl8814auError('invalid_argument', 'this adapter has no %s band; nothing was sent' % word,
                                 hint='its bands: %s' % ', '.join(sorted(caps)))
        c = caps[word]
        if c['rates'] is None:
            warnings.append('the wiphy reports no rates for the %s band, so the request was not checked against '
                            'them; the kernel checks it' % word)
        attrs, entry = _one_band(word, spec, c, warnings)
        if 'gi' in spec:
            attrs['NL80211_TXRATE_GI'] = m.value('nl80211_txrate_gi', attrs['NL80211_TXRATE_GI'])
        sent[c['num']], result[word] = attrs, entry
    # nl80211_parse_tx_bitrate_mask stops at the first band with no legacy rate but an MCS (goto out): that band
    # goes out last, and a second such band would be dropped unread, so it is refused
    no_legacy = [n for n, a in sent.items() if a.get('NL80211_TXRATE_LEGACY') == []]
    if len(no_legacy) > 1:
        raise Rtl8814auError('invalid_argument', 'two bands without legacy rates: the kernel reads no band after the '
                             'first of them, so the second would be dropped unread; nothing was sent',
                             hint='send one band without legacy rates per request; the others keep legacy rates')
    order = sorted(sent, key=lambda n: (n in no_legacy, n))
    attrs = {'NL80211_ATTR_IFINDEX': i['ifindex']}
    if sent:
        attrs['NL80211_ATTR_TX_RATES'] = dict((n, sent[n]) for n in order)
    try:
        ctx.nl80211('NL80211_CMD_SET_TX_BITRATE_MASK', attrs)
    except TransportError as e:
        if e.errno != errno.EOPNOTSUPP:
            raise
        why = ['gi: the driver forces no short guard interval (sgi)'] if any(
            s.get('gi') == 'sgi' for s in (bands or {}).values()) else []
        raise Rtl8814auError('unsupported', 'the driver refused the mask (EOPNOTSUPP), nothing changed: %s'
                             % ('; '.join(why) or 'a request it does not take'), errno=e.errno, extack=e.extack,
                             hint='the catalog entry of iface.set_bitrates names what the driver takes')
    warnings.append('nl80211 has no read path for a TX rate mask: the result is the request as the driver took it '
                    '(standing requested); station.list shows the rate each peer is sent at')
    out = {'ifname': ifname, 'scope': 'interface', 'cleared': not sent, 'bands': result, 'standing': 'requested'}
    return Result(out, changed=None, previous={'bands': None}, warnings=warnings)
