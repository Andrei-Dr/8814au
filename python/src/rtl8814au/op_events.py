# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""events.watch: a bounded stream of one adapter's events, read from nl80211's mlme, config and regulatory
multicast groups and from rtnetlink's link group.

The transport's nl80211_events (transport_linux.py, _nl80211.Events) and link_events (_rtnl.LinkEvents) own the
sockets, only those the asked kinds need; this module decides which messages belong to the adapter (the message's
WIPHY, or its IFINDEX when it carries none and the ifindex is one of the adapter's interfaces: the set read when
the watch opens, plus each interface a NEW_INTERFACE of this wiphy adds, minus each a DEL_INTERFACE removes; a
regulatory change that names no wiphy changes every adapter's rules and is this adapter's too), turns each
message into one Event of the catalog, and marks every field the kernel did not send null with its name in
absent. The clock is the subscriptions'."""
from . import _nl80211, _rtnl
from .errors import Rtl8814auError
from .op_iface import _width
from .ops import op

# the commands of the catalog's EventKind names: an nl80211 mapping, not an adapter fact
KIND_OF_CMD = {'NL80211_CMD_CONNECT': 'connect', 'NL80211_CMD_ROAM': 'roam',
               'NL80211_CMD_DISCONNECT': 'disconnect', 'NL80211_CMD_NEW_STATION': 'station_new',
               'NL80211_CMD_DEL_STATION': 'station_del', 'NL80211_CMD_CH_SWITCH_NOTIFY': 'ch_switch',
               'NL80211_CMD_CH_SWITCH_STARTED_NOTIFY': 'ch_switch_started',
               'NL80211_CMD_MICHAEL_MIC_FAILURE': 'mic_failure',
               'NL80211_CMD_NEW_INTERFACE': 'iface_new', 'NL80211_CMD_DEL_INTERFACE': 'iface_del',
               'NL80211_CMD_SET_INTERFACE': 'iface_type',
               'NL80211_CMD_REG_CHANGE': 'reg_change', 'NL80211_CMD_WIPHY_REG_CHANGE': 'reg_change'}
# the nl80211 multicast group that carries each kind (net/wireless/nl80211.c): only the groups of the asked kinds
# are joined
GROUP_OF_KIND = {'iface_new': 'config', 'iface_del': 'config', 'iface_type': 'config', 'reg_change': 'regulatory'}
GROUP_OF_KIND.update((k, 'mlme') for k in KIND_OF_CMD.values() if k not in GROUP_OF_KIND)
# the one kind rtnetlink carries: a link going up or down (RTM_NEWLINK in the RTMGRP_LINK group)
LINK, LINK_CMD, LINK_GROUP = 'link', 'RTM_NEWLINK', 'RTMGRP_LINK'

# the cfg80211 senders of each kind (net/wireless/nl80211.c): a kind whose sender the loaded module calls (the
# provenance in api/nl80211.json) is emitted_by driver, one it never calls can only come from the kernel itself.
# The interface, link and regulatory kinds have no sender a driver calls: the kernel's own.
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
    return 'driver' if any(senders.get(f, 0) >= 1 for f in EMITTERS.get(kind, ())) else 'kernel'


def _hex(value):
    """An IE or key sequence as hex text (JSON cannot carry raw bytes), or None when the kernel sent none."""
    return None if value is None else bytes(value).hex()


def _chan(a):
    return {'freq': a.get('NL80211_ATTR_WIPHY_FREQ'), 'center_freq1': a.get('NL80211_ATTR_CENTER_FREQ1'),
            'center_freq2': a.get('NL80211_ATTR_CENTER_FREQ2')}


def _word(ctx, enum, value, field):
    """The catalog's word for VALUE of the uAPI enum ENUM, None when the kernel sent none."""
    return None if value is None else ctx.manifest.uapi_word(enum, value, ctx.warnings, field)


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
        return {'ta': g('NL80211_ATTR_MAC', None),
                'key_type': _word(ctx, 'nl80211_key_type', g('NL80211_ATTR_KEY_TYPE', None),
                                  'key_type of a MIC failure'),
                'key_idx': g('NL80211_ATTR_KEY_IDX', None), 'key_seq': _hex(g('NL80211_ATTR_KEY_SEQ', None))}
    iftype = _word(ctx, 'nl80211_iftype', g('NL80211_ATTR_IFTYPE', None), 'iftype of an interface event')
    if kind == 'iface_new':
        return {'ifname': g('NL80211_ATTR_IFNAME', None), 'iftype': iftype}
    if kind == 'iface_del':
        return {'ifname': g('NL80211_ATTR_IFNAME', None)}
    if kind == 'iface_type':
        return {'iftype': iftype}
    if kind == 'reg_change':
        return {'initiator': _word(ctx, 'nl80211_reg_initiator', g('NL80211_ATTR_REG_INITIATOR', None),
                                   'initiator of a regulatory change'),
                'type': _word(ctx, 'nl80211_reg_type', g('NL80211_ATTR_REG_TYPE', None),
                              'type of a regulatory change'),
                'alpha2': g('NL80211_ATTR_REG_ALPHA2', None),
                'self_managed': 'NL80211_ATTR_WIPHY_SELF_MANAGED_REG' in a}
    raise AssertionError('no data builder for kind %s' % kind)


class _Watch(object):
    """One watch of adapter IDX: the interface set (ifindex -> name) its messages are told by, and the kinds asked
    for. nl80211() and link() answer the Event of one raw message, or None for one that is not this adapter's, not
    asked for, or no event at all."""

    def __init__(self, ctx, idx, names, want):
        self.ctx, self.idx, self.names, self.want = ctx, idx, names, want

    def _event(self, kind, t_ms, wiphy, ifindex, cmd, data):
        return {'kind': kind, 't_ms': t_ms, 'wiphy': wiphy, 'ifindex': ifindex, 'ifname': self.names.get(ifindex),
                'cmd': cmd, 'emitted_by': _emitted_by(self.ctx.manifest, kind), 'data': data,
                'absent': sorted(k for k, v in data.items() if v is None)}

    def nl80211(self, sub, raw, t_ms):
        msg = _nl80211.event_of(sub.codec, sub.family, raw)
        kind = KIND_OF_CMD.get(msg['cmd']) if msg is not None else None
        if kind is None:
            return None
        a = msg['attrs']
        wiphy, ifindex = a.get('NL80211_ATTR_WIPHY'), a.get('NL80211_ATTR_IFINDEX')
        if kind == 'reg_change':
            # a change that names no wiphy is the kernel's own domain changing: every adapter's rules, this one's too
            mine = wiphy is None or wiphy == self.idx
        else:
            mine = wiphy == self.idx or (wiphy is None and ifindex in self.names)
        if not mine:
            return None  # another adapter's event: dropped without a trace
        if kind == 'iface_new' and ifindex is not None:
            # the new interface is the adapter's from here on, whether or not its own event was asked for
            self.names[ifindex] = a.get('NL80211_ATTR_IFNAME')
        event = self._event(kind, t_ms, wiphy, ifindex, msg['cmd'], _data(self.ctx, kind, a)) \
            if kind in self.want else None
        if kind == 'iface_del':
            self.names.pop(ifindex, None)  # after its event, which still names it
        return event

    def link(self, raw, t_ms):
        ev = _rtnl.link_event(raw)
        if ev is None or ev['ifindex'] not in self.names:
            return None
        return self._event(LINK, t_ms, None, ev['ifindex'], LINK_CMD, {'up': ev['up']})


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
        want = set(GROUP_OF_KIND) | {LINK}
    groups = sorted(set(GROUP_OF_KIND[k] for k in want if k in GROUP_OF_KIND))
    # the interface set is read when the watch opens: it names the interfaces whose ifindex an event of this
    # wiphy may carry (channel switch, station and link events send no WIPHY)
    names = dict((i['ifindex'], i['ifname']) for i in live.ifaces().values() if i['wiphy'] == idx)
    watch = _Watch(ctx, idx, names, want)
    subs, nl, link = [], None, None
    try:
        if groups:
            nl = ctx.transport.nl80211_events(groups)
            subs.append(nl)
        if LINK in want:
            link = ctx.transport.link_events()
            subs.append(link)
        clock = subs[0].clock  # one time line: the subscriptions of a watch share their clock
        start = clock()
        # the call's timeout_ms bounds the whole op: the watch waits no longer than the time the call has left
        left_ms = max(1, int((ctx.deadline * 10 ** 9 - start) // 10 ** 6))
        if left_ms < duration_ms:
            ctx.warnings.append('duration_ms %d is cut to %d ms, the time left of the call\'s timeout_ms; give a '
                                'larger timeout_ms to watch longer' % (duration_ms, left_ms))
            duration_ms = left_ms
        end = start + duration_ms * 10 ** 6
        events, overruns = [], 0
        while len(events) < max_events:
            if len(subs) == 1:
                sub, part = subs[0], subs[0].next(end)
                if part is None:
                    break
            else:
                sub = ctx.transport.wait_events(subs, end)
                if sub is None:
                    break
                part = sub.next(end)
                if part is None:
                    continue  # nothing to read after all: wait again, the deadline ends the watch
            if part == 'overrun':
                overruns += 1  # an unknown number of events lost; the list may be incomplete, the warning says so
                continue
            t_ms = (clock() - start) // 10 ** 6
            for raw in part:
                if len(events) >= max_events:
                    break  # the rest of this batch is not delivered: the watch ended at max_events
                event = watch.link(raw, t_ms) if sub is link else watch.nl80211(sub, raw, t_ms)
                if event is not None:
                    events.append(event)
        elapsed_ms = (clock() - start) // 10 ** 6
    finally:
        for sub in subs:
            sub.close()
    if overruns:
        ctx.warnings.append('the multicast sockets of the watch reported %d overrun%s: an unknown number of events '
                            'was lost, this list of events is incomplete' % (overruns, 's' if overruns > 1 else ''))
    return {'wiphy': idx, 'events': events, 'ended': 'max_events' if len(events) >= max_events else 'duration',
            'elapsed_ms': elapsed_ms, 'lost': overruns > 0, 'overruns': overruns, 'groups': groups,
            'rtnetlink': [LINK_GROUP] if link is not None else []}
