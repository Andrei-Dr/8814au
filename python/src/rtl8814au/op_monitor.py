# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""monitor.profile: what this build declares about monitor mode (the capture engine, rtl8814au._capture, owns the
ring and the radiotap reader); monitor.sample: the engine's sample(), reached through the transport's packet socket
(Transport.sample), so a test transport answers it like the other kernel calls."""
import time

from . import _capture
from .op_write import _gauges
from .ops import op

def _flag_names(m):
    """nl80211's monitor flags (the vendored nl80211_mntr_flags), as the catalog's MonitorFlag writes them."""
    return m.schemas['MonitorFlag']['enum']


def _flags(ctx, wiphy):
    m = ctx.manifest
    match = ctx.live.match()
    read = set(m.nl80211.get('monitor_flags_read', []))
    feats = ctx.live.wiphys().get(wiphy, {}).get('NL80211_ATTR_FEATURE_FLAGS') or 0
    out = {}
    for f in _flag_names(m):
        if f == 'active':
            # cfg80211 refuses ACTIVE unless the wiphy has the feature bit
            has = feats & m.value('nl80211_feature_flags', 'NL80211_FEATURE_ACTIVE_MONITOR')
            out[f] = ('honored' if f.upper() in read else 'accepted_ignored') if has else 'refused'
        elif match in ('absent', 'not_loaded', 'other_major'):
            # no manifest of this module's API to read it from (another MAJOR describes another surface)
            out[f] = 'unknown'
        else:
            out[f] = 'honored' if f.upper() in read else 'accepted_ignored'
    return out


def _radiotap_rx(m):
    """The Rtap keys this build always, conditionally or never fills, from api/radiotap.json through x-rtap."""
    common = dict((x['field'], x['when']) for x in m.radiotap['rx']['fields'] if x['word'] == 'common')
    per_chain = any(x['word'] == 'per_chain' for x in m.radiotap['rx']['fields'])
    always, conditional, never = [], [], []
    for key, field in m.catalog['x-rtap'].items():
        if field == 'header':
            always.append(key)
        elif field == 'per_chain':
            (conditional.append({'field': key, 'condition': 'per-chain words present'}) if per_chain
             else never.append(key))
        elif field not in common:
            never.append(key)
        elif common[field] == 'always':
            always.append(key)
        else:
            conditional.append({'field': key, 'condition': common[field]})
    return {'always': always, 'conditional': conditional, 'never': never}


@op('monitor.profile')
def monitor_profile(ctx, ifname):
    i = ctx.live.iface(ifname)
    m = ctx.manifest
    _, active = _gauges(ctx, i)
    match = ctx.live.match()
    if match in ('absent', 'not_loaded', 'other_major'):
        # this SDK's api/radiotap.json describes a build of its own MAJOR: never another module's fields as facts
        ctx.warnings.append('the module %s: its radiotap fields, TX status reports and TSFT are unknown to this SDK '
                            '(radiotap_rx and radiotap_tx null, tx_status and tsft unknown)'
                            % ('reports no rtw_api' if match != 'other_major' else
                               'was built from API %s, another MAJOR than this SDK\'s %s'
                               % (ctx.live.module()['rtw_api'], m.rtw_api)))
        return {'flags': _flags(ctx, i['wiphy']), 'active': active, 'radiotap_rx': None, 'radiotap_tx': None,
                'tx_status': 'unknown', 'tsft': 'unknown', 'capture_engine': _capture.engine_info()}
    return {'flags': _flags(ctx, i['wiphy']), 'active': active, 'radiotap_rx': _radiotap_rx(m),
            'radiotap_tx': {'fields': list(m.radiotap['tx']['fields'])},
            # both from the generated api/radiotap.json: a TX status when the driver completes a frame's status
            # (skb_complete_wifi_ack), TSFT when the driver's radiotap builder writes it
            'tx_status': 'present' if m.radiotap['tx']['status_reports'] else 'absent',
            'tsft': 'present' if any(x['field'] == 'tsft' for x in m.radiotap['rx']['fields']) else 'absent',
            'capture_engine': _capture.engine_info()}



@op('monitor.sample')
def monitor_sample(ctx, ifname, max_frames=16, wait_ms=2000, payload=False):
    ctx.live.iface(ifname)
    # the call's timeout_ms bounds the whole op: the capture waits no longer than the time the call has left
    left_ms = max(1, int((ctx.deadline - time.monotonic()) * 1000))
    if left_ms < wait_ms:
        ctx.warnings.append('wait_ms %d is cut to %d ms, the time left of the call''s timeout_ms; give a larger '
                            'timeout_ms to wait longer' % (wait_ms, left_ms))
    return ctx.transport.sample(ifname, max_frames, min(wait_ms, left_ms), payload=payload).to_json()
