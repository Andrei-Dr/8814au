# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""scan.results: the GET_SCAN dump of an interface, cfg80211's cache of the BSSes its wiphy has seen. A field the
kernel did not put is null, never 0. The information elements come as the bytes arrived and as elements, each with
the length its header declares beside the bytes actually there, so an element cut short stays visible. An entry
is fresh when it was seen within max_age_ms: a scan the driver declined completes later with its cached results,
which are then older than the scan."""
from .op_station import _chains
from .ops import op

B = 'NL80211_BSS_'
DEFAULT_MAX_AGE_MS = 30000


def elements(raw):
    """The information elements of RAW in order: id, the length its header declares, the bytes there (len, hex).
    A last element cut short keeps its declared length with the bytes left; a stray last byte is an element with
    no declared length."""
    if raw is None:
        return None
    out, i = [], 0
    while i < len(raw):
        if i + 1 >= len(raw):
            out.append({'id': raw[i], 'declared_len': None, 'len': 0, 'hex': ''})
            break
        body = raw[i + 2:i + 2 + raw[i + 1]]
        out.append({'id': raw[i], 'declared_len': raw[i + 1], 'len': len(body), 'hex': body.hex()})
        i += 2 + raw[i + 1]
    return out


def _ssid(els):
    """The SSID element's bytes as text ('' for a hidden SSID), null without one or when it is not UTF-8."""
    for e in els or ():
        if e['id'] == 0:
            try:
                return bytes.fromhex(e['hex']).decode('utf-8')
            except UnicodeDecodeError:
                return None
    return None


def _hex(b):
    return b.hex() if b is not None else None


def bss(m, b, max_age_ms, warnings):
    """One nested nl80211_bss as the result's Bss; fresh compares seen_ms_ago with MAX_AGE_MS (scan.run passes
    the time since its trigger)."""
    ies = b.get(B + 'INFORMATION_ELEMENTS')
    els = elements(ies)
    seen = b.get(B + 'SEEN_MS_AGO')
    status = b.get(B + 'STATUS')
    return {'bssid': b.get(B + 'BSSID'), 'freq_mhz': b.get(B + 'FREQUENCY'),
            'signal_mbm': b.get(B + 'SIGNAL_MBM'), 'chain_signal_dbm': _chains(b.get(B + 'CHAIN_SIGNAL')),
            'seen_ms_ago': seen, 'last_seen_boottime_ns': b.get(B + 'LAST_SEEN_BOOTTIME'),
            'fresh': seen <= max_age_ms if seen is not None else None,
            'tsf': b.get(B + 'TSF'), 'beacon_tsf': b.get(B + 'BEACON_TSF'),
            'beacon_interval_tu': b.get(B + 'BEACON_INTERVAL'), 'capability': b.get(B + 'CAPABILITY'),
            'status': m.uapi_word('nl80211_bss_status', status, warnings, 'status') if status is not None else None,
            'ssid': _ssid(els), 'probe_response_seen': bool(b.get(B + 'PRESP_DATA')),
            'ies': _hex(ies), 'beacon_ies': _hex(b.get(B + 'BEACON_IES')), 'elements': els}


def stale_warning(ifname, bsses, max_age_ms):
    """The warning a result carries when no entry was seen within MAX_AGE_MS, else None."""
    if not bsses:
        return ('the scan results of %s are empty: no scan has run since the cache was flushed, or none found a BSS'
                % ifname)
    if not any(b['fresh'] for b in bsses):
        return ('none of the %d BSSes in the scan results of %s was seen in the last %d ms: they are the cache of '
                'an earlier scan (a scan the driver declines completes later with its cached results)'
                % (len(bsses), ifname, max_age_ms))
    return None


@op('scan.results')
def scan_results(ctx, ifname, max_age_ms=DEFAULT_MAX_AGE_MS):
    i =ctx.live.iface(ifname)
    msgs = ctx.transport.nl80211('NL80211_CMD_GET_SCAN', {'NL80211_ATTR_IFINDEX': i['ifindex']}, dump=True)
    bsses = [bss(ctx.manifest, x['attrs'].get('NL80211_ATTR_BSS') or {}, max_age_ms, ctx.warnings) for x in msgs
             if x['attrs'].get('NL80211_ATTR_IFINDEX', i['ifindex']) == i['ifindex']]
    w = stale_warning(ifname, bsses, max_age_ms)
    if w:
        ctx.warnings.append(w)
    return {'ifname': ifname, 'max_age_ms': max_age_ms, 'bsses': bsses}
