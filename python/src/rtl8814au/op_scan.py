# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""scan.results: the GET_SCAN dump of an interface, cfg80211's cache of the BSSes its wiphy has seen. A field the
kernel did not put is null, never 0. The information elements come as the bytes arrived and as elements, each with
the length its header declares beside the bytes actually there, so an element cut short stays visible. An entry's
seen time is when the adapter last heard that BSS (the BSS the interface is linked to: the last scan end), since
the driver reports cfg80211 only the entries heard since its previous report when a scan ends
(_rtw_cfg80211_surveydone_event_callback); an entry is fresh when the adapter heard it within max_age_ms.

scan.run: TRIGGER_SCAN as `iw dev IF scan` sends it, the wait for its end on nl80211's scan multicast group, then
the dump. fresh marks an entry heard during this scan: seen_ms_ago at most elapsed_ms, the milliseconds from the
moment the trigger was sent to the scan's end event (measuring to the dump's end would let the dump's own time
credit a frame heard before the trigger went out); the linked BSS is reported at every scan end, so it reads
fresh even when the scan was declined, and the nothing-new warning therefore judges only the entries other than
the linked BSS: a scan that ends with no fresh entry among those carries a warning that the driver heard nothing
new. The driver refuses the
monitor vif's scan (cfg80211_rtw_scan answers EOPNOTSUPP), and nl80211 needs the interface up; the op refuses both,
and a monitor interface, before anything is sent."""
import errno
import math
import time

from .errors import Rtl8814auError
from .op_power_save import not_a_station, own_interface
from .op_station import _chains
from .ops import Result, allow_clause, op
from .transport import TransportError

B = 'NL80211_BSS_'
DEFAULT_MAX_AGE_MS = 30000
SSID_MAX_LEN = 32  # IEEE80211_MAX_SSID_LEN: nl80211_trigger_scan refuses a longer one (EINVAL)
LINK = 'link.set_state'
DWELL_FEATURE = 'NL80211_EXT_FEATURE_SET_SCAN_DWELL'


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
    """One nested nl80211_bss as the result's Bss; fresh compares seen_ms_ago with MAX_AGE_MS: the op's freshness
    window, scan.results' max_age_ms or scan.run's elapsed_ms (the milliseconds from the trigger sent to the
    scan's end event). Null seen time or window gives null fresh."""
    ies = b.get(B + 'INFORMATION_ELEMENTS')
    els = elements(ies)
    seen = b.get(B + 'SEEN_MS_AGO')
    status = b.get(B + 'STATUS')
    return {'bssid': b.get(B + 'BSSID'), 'freq_mhz': b.get(B + 'FREQUENCY'),
            'signal_mbm': b.get(B + 'SIGNAL_MBM'), 'chain_signal_dbm': _chains(b.get(B + 'CHAIN_SIGNAL')),
            'seen_ms_ago': seen, 'last_seen_boottime_ns': b.get(B + 'LAST_SEEN_BOOTTIME'),
            'fresh': seen <= max_age_ms if seen is not None and max_age_ms is not None else None,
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
        return ('none of the %d BSSes in the scan results of %s was heard in the last %d ms: the adapter has heard '
                'no frame from any of them for that long'
                % (len(bsses), ifname, max_age_ms))
    return None


def _invalid(msg, hint):
    return Rtl8814auError('invalid_argument', msg + '; nothing was sent', hint=hint)


def _dwell_attrs(ctx, i, dwell_tu, dwell_mandatory):
    """The dwell per channel's attributes, checked against the live wiphy: nl80211 hands a dwell to any driver,
    so only one that advertises NL80211_EXT_FEATURE_SET_SCAN_DWELL is sent one."""
    if dwell_tu is None:
        if dwell_mandatory:
            raise _invalid('dwell_mandatory names no dwell', 'give dwell_tu with it, or omit both')
        return {}
    have = ctx.live.ext_features(i['wiphy']) or []
    if ctx.manifest.value('nl80211_ext_feature_index', DWELL_FEATURE) not in have:
        raise Rtl8814auError('unsupported', 'this adapter\'s wiphy does not advertise %s, so its driver would drop '
                             'the dwell; nothing was sent' % DWELL_FEATURE,
                             hint='adapter.capabilities lists the extended features (ext_features); omit dwell_tu '
                             'for the driver\'s own dwell')
    attrs = {'NL80211_ATTR_MEASUREMENT_DURATION': dwell_tu}
    if dwell_mandatory:
        attrs['NL80211_ATTR_MEASUREMENT_DURATION_MANDATORY'] = True
    return attrs


def _scan_attrs(ctx, i, ssids, passive, freqs, dwell_tu=None, dwell_mandatory=False):
    """The TRIGGER_SCAN attributes, the arguments checked against the live wiphy first."""
    live = ctx.live
    if passive and ssids:
        raise _invalid('a passive scan probes for no SSID, and ssids names %d' % len(ssids),
                       'give ssids for an active scan, or passive alone')
    ssids = [] if passive else ([''] if ssids is None else list(ssids))
    long = [s for s in ssids if len(s.encode('utf-8')) > SSID_MAX_LEN]
    if long:
        raise _invalid('the SSID %r is %d bytes, and an SSID is at most %d' % (long[0], len(long[0].encode('utf-8')),
                                                                              SSID_MAX_LEN),
                       'give each SSID as at most 32 bytes of UTF-8')
    most = live.wiphys().get(i['wiphy'], {}).get('NL80211_ATTR_MAX_NUM_SCAN_SSIDS')
    if most is not None and len(ssids) > most:
        raise _invalid('%d SSIDs, and this adapter probes for at most %d in one scan' % (len(ssids), most),
                       'split them over several scans (adapter.capabilities: the wiphy\'s MAX_NUM_SCAN_SSIDS)')
    attrs = {'NL80211_ATTR_IFINDEX': i['ifindex']}
    attrs.update(_dwell_attrs(ctx, i, dwell_tu, dwell_mandatory))
    if freqs is not None:
        bands = live.channels(i['wiphy'])
        chans = dict((f, c) for b in bands.values() for f, c in b['freqs'].items())
        usable = sorted(f for f, c in chans.items() if not c['disabled'])
        hint = 'omit freqs to scan every channel; its usable channels now (adapter.capabilities): %s' % (
            ', '.join(str(f) for f in usable))
        if not freqs:
            raise _invalid('freqs is empty', hint)
        gone = [f for f in freqs if f not in chans]
        if gone:
            raise _invalid('%s MHz %s no channel of this adapter' % (', '.join(str(f) for f in gone),
                                                                   'is' if len(gone) == 1 else 'are'), hint)
        off = [f for f in freqs if chans[f]['disabled']]
        if off:
            raise _invalid('%s MHz %s disabled under the regulatory domain in force (the kernel skips it)'
                           % (', '.join(str(f) for f in off), 'is' if len(off) == 1 else 'are'), hint)
        attrs['NL80211_ATTR_SCAN_FREQUENCIES'] = list(freqs)
    if ssids:
        attrs['NL80211_ATTR_SCAN_SSIDS'] = ssids
    return attrs


def _refuse_state(ctx, ifname, i):
    """The interface states that cannot scan, in this order: the monitor vif (no op gives it a scan), the adapter's
    own interface in monitor mode, a down interface."""
    live = ctx.live
    if live.role(ifname) == 'vif':
        raise Rtl8814auError('invalid_argument', '%s is the adapter\'s monitor vif, which does not scan (the driver '
                             'refuses it); nothing was sent' % ifname,
                             hint='scan with the adapter\'s own interface: {"ifname": "%s"}'
                             % own_interface(live, i))
    now = live.refresh_iface(ifname) or i
    if now['iftype'] == 'monitor':
        raise not_a_station(ctx.manifest, ifname, 'a scan is a station\'s')
    if not (ctx.transport.link(ifname) or {}).get('up'):
        raise Rtl8814auError('wrong_state', '%s is down, and a scan needs it up; nothing was sent' % ifname,
                             hint='bring it up first with %s {"ifname": "%s", "up": true}%s'
                             % (LINK, ifname, allow_clause(ctx.manifest, LINK)))


def _trigger(ctx, attrs):
    try:
        ctx.nl80211('NL80211_CMD_TRIGGER_SCAN', attrs)
    except TransportError as e:
        if e.errno == errno.EBUSY:
            e.hint = ('a scan is running on this adapter, or the interface is joining a network: retry when it ends '
                      '(scan.results reads the results the kernel holds now)')
        elif e.errno == errno.EPERM:
            e.hint = 'the driver could not queue the scan (its log says why): retry'
        elif e.errno == errno.EINVAL and 'NL80211_ATTR_MEASUREMENT_DURATION' in attrs:
            e.hint = ('the driver refuses a dwell per channel its survey cannot hold (EINVAL); give a shorter dwell_tu')
        raise


@op('scan.run')
def scan_run(ctx, ifname, ssids=None, passive=False, freqs=None, dwell_tu=None, dwell_mandatory=False):
    i = ctx.live.iface(ifname)
    _refuse_state(ctx, ifname, i)
    attrs = _scan_attrs(ctx, i, ssids, passive, freqs, dwell_tu, dwell_mandatory)
    result = {'ifname': ifname, 'passive': 'NL80211_ATTR_SCAN_SSIDS' not in attrs}
    if ctx.dry_run:
        _trigger(ctx, attrs)
        return Result(result, changed=True, previous=None)
    # joined before the trigger: the end event can arrive before the trigger's ACK
    sub = ctx.transport.scan_events(i['ifindex'])
    try:
        _trigger(ctx, attrs)
        # the window fresh judges is the scan itself: the trigger sent to its end event. What was heard before
        # the trigger left the stack is not this scan's, and the dump's own time must not widen the window back
        # over the trigger (the kernel computes seen_ms_ago at the dump)
        t_sent = time.monotonic()
        end = sub.wait(ctx.deadline)
        t_end = time.monotonic()
    finally:
        sub.close()
    if end is None:
        raise Rtl8814auError('timeout', 'the scan of %s did not end within the call\'s timeout; the trigger was sent, '
                             'so the scan may still run' % ifname, retryable=True,
                             hint='scan.results reads its results once it ends; or give the op more time '
                             '(timeout_ms, --timeout-ms)')
    if end == 'aborted':
        raise Rtl8814auError('busy', 'the scan of %s was aborted (the interface went down, or the driver ended it); '
                             'its results are incomplete' % ifname, retryable=True,
                             hint='retry with the interface up and idle; scan.results reads what the kernel holds')
    msgs = ctx.transport.nl80211('NL80211_CMD_GET_SCAN', {'NL80211_ATTR_IFINDEX': i['ifindex']}, dump=True)
    elapsed = int(math.ceil((t_end - t_sent) * 1000))
    warnings = []
    # fresh marks what this scan heard: the driver reports only the entries heard since its previous report when a
    # scan ends, so an entry at most as old as the scan's own window was heard during it
    bsses = [bss(ctx.manifest, x['attrs'].get('NL80211_ATTR_BSS') or {}, elapsed, warnings) for x in msgs
             if x['attrs'].get('NL80211_ATTR_IFINDEX', i['ifindex']) == i['ifindex']]
    if not bsses:
        warnings.append('the scan of %s ended with no BSS in the results' % ifname)
    # the nothing-new warning judges only the entries other than the linked BSS: the driver re-reports the link
    # with a now-stamp at every scan end (its surveydone report), so the link always reads fresh and says nothing
    # about what this scan heard; NL80211_BSS_STATUS is put on that one entry and on no other
    elif not any(b['fresh'] for b in bsses if b['status'] is None):
        warnings.append('the scan of %s heard nothing new: the driver may have declined it (traffic, a link in '
                        'progress, another scan) and completed it later; these %d entries are older results'
                        % (ifname, len(bsses)))
    result.update(elapsed_ms=elapsed, bsses=bsses)
    return Result(result, changed=True, previous=None, warnings=warnings)


@op('scan.results')
def scan_results(ctx, ifname, max_age_ms=DEFAULT_MAX_AGE_MS):
    i = ctx.live.iface(ifname)
    msgs = ctx.transport.nl80211('NL80211_CMD_GET_SCAN', {'NL80211_ATTR_IFINDEX': i['ifindex']}, dump=True)
    bsses = [bss(ctx.manifest, x['attrs'].get('NL80211_ATTR_BSS') or {}, max_age_ms, ctx.warnings) for x in msgs
             if x['attrs'].get('NL80211_ATTR_IFINDEX', i['ifindex']) == i['ifindex']]
    w = stale_warning(ifname, bsses, max_age_ms)
    if w:
        ctx.warnings.append(w)
    return {'ifname': ifname, 'max_age_ms': max_age_ms, 'bsses': bsses}
