# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""events.watch: a bounded stream of one adapter's events, read from nl80211's mlme multicast group.

The transport's nl80211_events (transport_linux.py, _nl80211.Events) owns the socket; this module decides which
messages belong to the adapter (the message's WIPHY, or its IFINDEX when it carries none and the ifindex is one
of the interfaces the adapter had when the watch opened), turns each command into one Event of the catalog, and
marks every field the kernel did not send null with its name in absent. The clock is the subscription's."""
from . import _nl80211
from .errors import Rtl8814auError
from .op_iface import _width
from .ops import op

# the commands of the catalog's EventKind names: an nl80211 mapping, not an adapter fact
KIND_OF_CMD = {'NL80211_CMD_CONNECT': 'connect', 'NL80211_CMD_ROAM': 'roam',
               'NL80211_CMD_DISCONNECT': 'disconnect', 'NL80211_CMD_NEW_STATION': 'station_new',
               'NL80211_CMD_DEL_STATION': 'station_del', 'NL80211_CMD_CH_SWITCH_NOTIFY': 'ch_switch',
               'NL80211_CMD_CH_SWITCH_STARTED_NOTIFY': 'ch_switch_started',
               'NL80211_CMD_MICHAEL_MIC_FAILURE': 'mic_failure'}

# the cfg80211 senders of each kind (net/wireless/nl80211.c): a kind whose sender the loaded module calls (the
# provenance in api/nl80211.json) is emitted_by driver, one it never calls can only come from the kernel itself
EMITTERS = {'connect': ('cfg80211_connect_result', 'cfg80211_connect_timeout'),
            'roam': ('cfg80211_roamed',),
            'disconnect': ('cfg80211_disconnected',),
            'station_new': ('cfg80211_new_sta',),
            'station_del': ('cfg80211_del_sta',),
            'ch_switch': ('cfg80211_ch_switch_notify',),
            'ch_switch_started': ('cfg80211_ch_switch_started_notify',),
            'mic_failure': ('cfg80211_michael_mic_failure',)}


def _emitted_by(m, kind):
    senders = dict((e['function'], e.get('sites', 0)) for e in m.nl80211.get('events', []))
    return 'driver' if any(senders.get(f, 0) >= 1 for f in EMITTERS[kind]) else 'kernel'


def _hex(value):
    """An IE or key sequence as hex text (JSON cannot carry raw bytes), or None when the kernel sent none."""
    return None if value is None else bytes(value).hex()


def _chan(a):
    return {'freq': a.get('NL80211_ATTR_WIPHY_FREQ'), 'center_freq1': a.get('NL80211_ATTR_CENTER_FREQ1'),
            'center_freq2': a.get('NL80211_ATTR_CENTER_FREQ2')}


def _data(ctx, kind, a):
    """The event's data for its kind: every field the kernel did not send is None (its name goes to absent), a
    flag attribute reads false when absent and is never absent (nl80211 puts a flag attribute only when set)."""
    g = a.get
    if kind == 'connect':
        return {'bssid': g('NL80211_ATTR_MAC', None), 'status_code': g('NL80211_ATTR_STATUS_CODE', None),
                'timed_out': 'NL80211_ATTR_TIMED_OUT' in a, 'timeout_reason': g('NL80211_ATTR_TIMEOUT_REASON', None),
                'req_ie': _hex(g('NL80211_ATTR_REQ_IE', None)), 'resp_ie': _hex(g('NL80211_ATTR_RESP_IE', None))}
    if kind == 'roam':
        return {'bssid': g('NL80211_ATTR_MAC', None), 'req_ie': _hex(g('NL80211_ATTR_REQ_IE', None)),
                'resp_ie': _hex(g('NL80211_ATTR_RESP_IE', None))}
    if kind == 'disconnect':
        return {'reason_code': g('NL80211_ATTR_REASON_CODE', None),
                'by_ap': 'NL80211_ATTR_DISCONNECTED_BY_AP' in a}
    if kind in ('station_new', 'station_del'):
        return {'mac': g('NL80211_ATTR_MAC', None)}
    if kind == 'ch_switch':
        return dict(_chan(a), width=_width(ctx, g('NL80211_ATTR_CHANNEL_WIDTH', None), 'channel switch width'))
    if kind == 'ch_switch_started':
        return dict(_chan(a), width=_width(ctx, g('NL80211_ATTR_CHANNEL_WIDTH', None), 'channel switch width'),
                    count=g('NL80211_ATTR_CH_SWITCH_COUNT', None),
                    block_tx='NL80211_ATTR_CH_SWITCH_BLOCK_TX' in a)
    if kind == 'mic_failure':
        kt = g('NL80211_ATTR_KEY_TYPE', None)
        return {'ta': g('NL80211_ATTR_MAC', None),
                'key_type': None if kt is None else ctx.manifest.uapi_word('nl80211_key_type', kt, ctx.warnings,
                                                                           'key_type of a MIC failure'),
                'key_idx': g('NL80211_ATTR_KEY_IDX', None), 'key_seq': _hex(g('NL80211_ATTR_KEY_SEQ', None))}
    raise AssertionError('no data builder for kind %s' % kind)


@op('events.watch')
def events_watch(ctx, adapter, duration_ms, max_events=256, kinds=None):
    live = ctx.live
    idx = live.adapter(adapter)
    if kinds is not None:
        if len(set(kinds)) != len(kinds):
            twice = sorted(set(k for k in kinds if kinds.count(k) > 1))
            raise Rtl8814auError('invalid_argument', 'kinds names %s twice; name each kind once'
                                 % ', '.join(twice), hint='events.watch takes a set of kind names')
        want = set(kinds)
    else:
        want = set(KIND_OF_CMD.values())
    # the interface set is read once, when the watch opens: it names the interfaces whose ifindex an event of
    # this wiphy may carry (channel switch and station events send no WIPHY)
    names = dict((i['ifindex'], i['ifname']) for i in live.ifaces().values() if i['wiphy'] == idx)
    sub = ctx.transport.nl80211_events(['mlme'])
    try:
        start = sub.clock()
        # the call's timeout_ms bounds the whole op: the watch waits no longer than the time the call has left
        left_ms = max(1, int((ctx.deadline * 10 ** 9 - start) // 10 ** 6))
        if left_ms < duration_ms:
            ctx.warnings.append('duration_ms %d is cut to %d ms, the time left of the call\'s timeout_ms; give a '
                                'larger timeout_ms to watch longer' % (duration_ms, left_ms))
            duration_ms = left_ms
        events, overruns = [], 0
        while len(events) < max_events:
            part = sub.next(start + duration_ms * 10 ** 6)
            if part is None:
                break
            if part == 'overrun':
                overruns += 1  # an unknown number of events lost; the list may be incomplete, the warning says so
                continue
            t_ms = (sub.clock() - start) // 10 ** 6
            for raw in part:
                if len(events) >= max_events:
                    break  # the rest of this batch is not delivered: the watch ended at max_events
                msg = _nl80211.event_of(sub.codec, sub.family, raw)
                if msg is None:
                    continue
                kind = KIND_OF_CMD.get(msg['cmd'])
                if kind is None or kind not in want:
                    continue
                a = msg['attrs']
                wiphy, ifindex = a.get('NL80211_ATTR_WIPHY'), a.get('NL80211_ATTR_IFINDEX')
                if wiphy != idx and not (wiphy is None and ifindex in names):
                    continue  # another adapter's event: dropped without a trace
                data = _data(ctx, kind, a)
                events.append({'kind': kind, 't_ms': t_ms, 'wiphy': wiphy, 'ifindex': ifindex,
                               'ifname': names.get(ifindex), 'cmd': msg['cmd'], 'emitted_by': _emitted_by(
                                   ctx.manifest, kind), 'data': data,
                               'absent': sorted(k for k, v in data.items() if v is None)})
        elapsed_ms = (sub.clock() - start) // 10 ** 6
    finally:
        sub.close()
    if overruns:
        ctx.warnings.append('the mlme multicast socket reported %d overrun%s: an unknown number of events was '
                            'lost, this list of events is incomplete' % (overruns, 's' if overruns > 1 else ''))
    return {'wiphy': idx, 'events': events, 'ended': 'max_events' if len(events) >= max_events else 'duration',
            'elapsed_ms': elapsed_ms, 'lost': overruns > 0, 'overruns': overruns, 'groups': ['mlme']}
