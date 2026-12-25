# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""station.list: the GET_STATION dump of an interface (a station's AP, an AP's clients). A field the driver did
not fill (its STATION_INFO bit unset, so nl80211 put no attribute) is null, never 0."""
import re
import struct

from .ops import op

STA = 'NL80211_STA_INFO_'
RATE = 'NL80211_RATE_INFO_'
_WIDTH = re.compile(r'NL80211_RATE_INFO_(\d+)(?:P(\d+))?_MHZ_WIDTH$')


def _widths(m):
    """{rate_info flag name: MHz} of every width flag the vendored names have (80P80 counts both segments)."""
    out = {}
    for n, _ in m.enums['nl80211_rate_info']:
        x = _WIDTH.match(n)
        if x:
            out[n] = int(x.group(1)) + int(x.group(2) or 0)
    return out


def _rate(m, r):
    """A nested nl80211_rate_info as kbit/s (BITRATE32 or the older 16-bit BITRATE, both in 100 kbit/s), the MCS
    fields and the width (20 MHz when no width flag is set, as nl80211_put_sta_rate puts none for 20)."""
    if r is None:
        return None
    rate = r.get(RATE + 'BITRATE32', r.get(RATE + 'BITRATE'))
    width = [mhz for n, mhz in _widths(m).items() if r.get(n)]
    return {'kbps': rate * 100 if rate is not None else None, 'mcs': r.get(RATE + 'MCS'),
            'vht_mcs': r.get(RATE + 'VHT_MCS'), 'vht_nss': r.get(RATE + 'VHT_NSS'),
            'width_mhz': max(width) if width else 20, 'short_gi': bool(r.get(RATE + 'SHORT_GI'))}


def _flags(m, raw):
    """struct nl80211_sta_flag_update {u32 mask; u32 set} as {flag: bool}, a flag outside the mask null (the driver
    did not say); flag names and bits from the vendored nl80211_sta_flags."""
    names = [(n[len('NL80211_STA_FLAG_'):].lower(), v) for n, v in m.enums['nl80211_sta_flags']
             if not n.startswith('__') and n != 'NL80211_STA_FLAG_MAX']
    mask, set_ = struct.unpack_from('=II', raw) if raw is not None and len(raw) >= 8 else (0, 0)
    return dict((n, bool(set_ >> v & 1) if mask >> v & 1 else None) for n, v in names)


def _chains(c):
    """{chain index: dBm} as a list indexed by chain, null for a chain the driver left out of its mask (it fills
    chain i only when mask & BIT(i)); the list ends at the highest chain reported."""
    if c is None:
        return None
    return [c.get(i) for i in range(max(c) + 1)] if c else []


def _bytes(s, way):
    return s.get(STA + way + '_BYTES64', s.get(STA + way + '_BYTES'))


def _bss_param(b):
    """NL80211_STA_INFO_BSS_PARAM: nl80211_send_station puts the DTIM period and the beacon interval always, each
    flag only when it is set (absent: false); null when the driver left the nest out."""
    if b is None:
        return None
    p = 'NL80211_STA_BSS_PARAM_'
    return {'dtim_period': b.get(p + 'DTIM_PERIOD'), 'beacon_interval_tu': b.get(p + 'BEACON_INTERVAL'),
            'cts_protection': bool(b.get(p + 'CTS_PROT')), 'short_preamble': bool(b.get(p + 'SHORT_PREAMBLE')),
            'short_slot_time': bool(b.get(p + 'SHORT_SLOT_TIME'))}


def _station(m, a):
    """One peer of the dump. rx_bytes and rx_bitrate are of the peer's frames as received, not as accepted: the
    driver counts the bytes as the data frames arrive (before reordering) and takes the rate from a frame's receive
    status before it checks the frame."""
    s = a.get('NL80211_ATTR_STA_INFO') or {}
    raw = s.get(STA + 'STA_FLAGS')
    return {'mac': a.get('NL80211_ATTR_MAC'),
            'signal_dbm': s.get(STA + 'SIGNAL'), 'signal_avg_dbm': s.get(STA + 'SIGNAL_AVG'),
            'chain_signal_dbm': _chains(s.get(STA + 'CHAIN_SIGNAL')),
            'inactive_ms': s.get(STA + 'INACTIVE_TIME'), 'connected_s': s.get(STA + 'CONNECTED_TIME'),
            'rx_bytes': _bytes(s, 'RX'), 'tx_bytes': _bytes(s, 'TX'),
            'rx_packets': s.get(STA + 'RX_PACKETS'), 'tx_packets': s.get(STA + 'TX_PACKETS'),
            'tx_retries': s.get(STA + 'TX_RETRIES'), 'tx_failed': s.get(STA + 'TX_FAILED'),
            'tx_bitrate': _rate(m, s.get(STA + 'TX_BITRATE')), 'rx_bitrate': _rate(m, s.get(STA + 'RX_BITRATE')),
            'bss_param': _bss_param(s.get(STA + 'BSS_PARAM')),
            'flags': _flags(m, raw) if raw is not None else None}


def station_dump(ctx, ifindex):
    """The nl80211 GET_STATION dump of the interface, entries of this ifindex only: for a station interface
    the one entry IS its AP, none means no link. The one call station.list and counters.telemetry share."""
    msgs = ctx.transport.nl80211('NL80211_CMD_GET_STATION', {'NL80211_ATTR_IFINDEX': ifindex}, dump=True)
    return [x for x in msgs if x['attrs'].get('NL80211_ATTR_IFINDEX', ifindex) == ifindex]


@op('station.list')
def station_list(ctx, ifname):
    i = ctx.live.iface(ifname)
    return {'ifname': ifname, 'stations': [_station(ctx.manifest, x['attrs']) for x in station_dump(ctx, i['ifindex'])]}
