# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""events.watch: a bounded stream of one adapter's events, read from nl80211's mlme, config and regulatory
multicast groups and from rtnetlink's link group.

The transport's nl80211_events (transport_linux.py, _nl80211.Events) and link_events (_rtnl.LinkEvents) own the
sockets, only those the asked kinds need - except that a watch of a kind whose messages name no wiphy joins the
config group for the tracking too, whether or not an interface kind was asked for, and delivers only the asked
kinds; this module decides which messages belong to the adapter (the message's
WIPHY, or its IFINDEX when it carries none and the ifindex is one of the adapter's interfaces: the set read when
the watch opens, plus each interface a NEW_INTERFACE of this wiphy adds, minus each a DEL_INTERFACE removes; a
regulatory change that names no wiphy changes every adapter's rules and is this adapter's too), turns each
message into one Event of the catalog, with the old value of what it changed from the snapshot read after the
groups were joined, and marks every field the kernel did not send null with its name in absent. The clock is the
subscriptions'. A channel set on a monitor interface, or a move by the driver, sends no message: a watch of
channel polls the interfaces' channels (one GET_INTERFACE dump each channel_poll_ms and one when the window
ends) and reports each change it observed as an event emitted_by sdk_poll."""
from . import _nl80211, _rtnl
from .discovery import Live
from .errors import Rtl8814auError
from .op_iface import _width
from .op_link import linked_bss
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
# the one kind no message carries: a channel change the SDK observed by polling the interfaces' channels (one
# GET_INTERFACE dump per interval), since a channel set on a monitor interface or a move by the driver raises no
# nl80211 event
CHANNEL, CHANNEL_CMD, CHANNEL_BY = 'channel', 'NL80211_CMD_GET_INTERFACE', 'sdk_poll'
LAST_POLL_MS = 500  # what a watch of channel leaves of the call for the poll when the window ends
# the kinds whose messages name no wiphy: only the watch's interface set tells which adapter they belong to, so
# a watch of any of them reads the config group's interface messages (joining the group) to keep that set
# current, whether or not an interface kind was asked for; delivery still answers only the kinds asked for. The
# polled channel kind joins it too: the interface set its polls compare stays current, and the watch waits on it
TRACKED_KINDS = frozenset(('ch_switch', 'ch_switch_started', 'station_new', 'station_del', LINK, CHANNEL))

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
    if kind == CHANNEL:
        return CHANNEL_BY  # observed by the SDK's poll: no message, neither the driver's nor the kernel's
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


CHAN = ('freq', 'width', 'center_freq1', 'center_freq2')


def _chan_state(ctx, i):
    """The channel of interface view I (discovery.Live) as the snapshot and the channel poll keep it: every field
    None when GET_INTERFACE carried no channel."""
    a = i['attrs']
    return {'freq': a.get('NL80211_ATTR_WIPHY_FREQ'),
            'width': _width(ctx, a.get('NL80211_ATTR_CHANNEL_WIDTH'), 'width of %s' % i['ifname'])
            if 'NL80211_ATTR_WIPHY_FREQ' in a else None,
            'center_freq1': a.get('NL80211_ATTR_CENTER_FREQ1'), 'center_freq2': a.get('NL80211_ATTR_CENTER_FREQ2')}


# the kinds that change what the watch remembers (the snapshot): read also when not asked for, so the old value of
# a later event that was asked for is the one before it
STATE_KINDS = ('iface_new', 'iface_del', 'iface_type', 'ch_switch', 'reg_change')
# the kinds that move the BSS a station interface is linked to: remembered only by a watch of roam, whose old is
# that BSS
LINK_KINDS = ('connect', 'disconnect', 'roam')
# the interface types that link to a BSS (cfg80211 keeps their link as the GET_SCAN entry with a status)
STATION_TYPES = ('station', 'p2p_client')


class _Watch(object):
    """One watch of adapter IDX: the interface set (ifindex -> name) its messages are told by, the kinds asked
    for, and the snapshot the old values come from. nl80211() and link() answer the Event of one raw message, or
    None for one that is not this adapter's, not asked for, or no event at all.

    The snapshot is read once, after the groups are joined (so no change between the two is lost; a message that
    arrived meanwhile is applied after it), and only as far as the asked kinds need: per interface of the adapter
    its type and channel (one GET_INTERFACE dump, which is also the interface set) and, for link, whether it is
    up; for reg_change the alpha2 of the kernel's domain and of the adapter's own (one GET_REG dump); for roam the
    BSS each station interface is linked to (one GET_SCAN dump per station interface), which a successful connect,
    a failed one, a disconnect and a roam move. Each event that changes one of them moves it, so the next event's
    old is this one's new."""

    def __init__(self, ctx, idx, want):
        self.ctx, self.idx, self.want = ctx, idx, want
        self.names, self.ifaces, self.alpha2 = {}, {}, {}
        # per interface a poll moved since the last message that set its channel: (the channel before that poll,
        # the poll's event); and the poll events a switch message has reported since, which the op drops
        self.polled, self.superseded = {}, []
        live = Live(ctx.transport, ctx.manifest, ctx.warnings)  # not the call's: read now, after the join
        for i in live.ifaces().values():
            if i['wiphy'] != idx:
                continue
            state = dict(_chan_state(ctx, i), iftype=i['iftype'])
            if LINK in want:
                link = ctx.transport.link(i['ifname'])
                if link is not None:
                    state['up'] = link['up']
            if 'roam' in want and i['iftype'] in STATION_TYPES:
                b = linked_bss(ctx, i['ifindex'])
                state['bssid'] = b['bssid'] if b is not None else None
            self.names[i['ifindex']] = i['ifname']
            self.ifaces[i['ifindex']] = state
        if 'reg_change' in want:
            for msg in ctx.transport.nl80211('NL80211_CMD_GET_REG', {}, dump=True):
                a = msg['attrs']
                scope = 'global' if 'NL80211_ATTR_WIPHY' not in a else 'own' if a['NL80211_ATTR_WIPHY'] == idx else None
                if scope is not None and scope not in self.alpha2:
                    self.alpha2[scope] = a.get('NL80211_ATTR_REG_ALPHA2')

    def _event(self, kind, t_ms, wiphy, ifindex, cmd, data, old=None):
        absent = [k for k, v in data.items() if v is None] + ['old.' + k for k, v in (old or {}).items() if v is None]
        return {'kind': kind, 't_ms': t_ms, 'wiphy': wiphy, 'ifindex': ifindex, 'ifname': self.names.get(ifindex),
                'cmd': cmd, 'emitted_by': _emitted_by(self.ctx.manifest, kind), 'data': data, 'old': old,
                'absent': sorted(absent)}

    def _old(self, kind, wiphy, ifindex, data, a):
        """The old value of what an event of KIND changed (None for a kind that changes nothing the watch
        remembers), read from the snapshot, which then takes the new value. A is the message's attributes."""
        state = self.ifaces.get(ifindex, {})
        if kind in ('ch_switch', 'ch_switch_started'):
            old = dict((f, state.get(f)) for f in CHAN)
            if kind == 'ch_switch':  # the announced switch has not moved the interface yet: only the done one does
                polled = self.polled.pop(ifindex, None)
                if polled is not None and old == dict((f, data[f]) for f in CHAN):
                    # a poll saw this very switch before its message was read: the message is the one report of
                    # it, with the channel before the poll moved the snapshot; the poll's event goes
                    old = polled[0]
                    if kind in self.want:
                        self.superseded.append(polled[1])
                self.ifaces.setdefault(ifindex, state).update((f, data[f]) for f in CHAN)
            return old
        if kind == 'iface_type':
            old = {'iftype': state.get('iftype')}
            self.ifaces.setdefault(ifindex, state)['iftype'] = data['iftype']
            return old
        if kind in LINK_KINDS:
            # a connect links the station only when it succeeded; a roam moves the link and says where from
            old = {'bssid': state.get('bssid')} if kind == 'roam' else None
            ok = kind == 'roam' or (kind == 'connect' and data['status_code'] == 0 and not data['timed_out'])
            self.ifaces.setdefault(ifindex, state)['bssid'] = data['bssid'] if ok else None
            return old
        if kind == 'reg_change':
            scope = 'own' if wiphy == self.idx else 'global'
            old = {'alpha2': self.alpha2.get(scope)}
            self.alpha2[scope] = data['alpha2']
            return old
        if kind == 'iface_new' and ifindex is not None:
            # the message adds what the snapshot may not have had (the join can precede the snapshot read, so the
            # state may exist already): it replaces nothing the watch already knew
            state = self.ifaces.setdefault(ifindex, {})
            state['iftype'] = data['iftype']
            if 'NL80211_ATTR_WIPHY_FREQ' in a:
                self.polled.pop(ifindex, None)  # the message sets the channel: a poll's move before it is settled
                # the kernel sends the interface's chandef with it when it has one (nl80211_send_iface)
                state.update(_chan(a), width=_width(self.ctx, a.get('NL80211_ATTR_CHANNEL_WIDTH'),
                                                    'width of a new interface'))
        return None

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
        event = None
        if kind in self.want or kind in STATE_KINDS or (kind in LINK_KINDS and 'roam' in self.want):
            data = _data(self.ctx, kind, a)
            old = self._old(kind, wiphy, ifindex, data, a)
            if kind in self.want:
                event = self._event(kind, t_ms, wiphy, ifindex, msg['cmd'], data, old)
        if kind == 'iface_del':
            self.names.pop(ifindex, None)  # after its event, which still names it
            self.ifaces.pop(ifindex, None)
            self.polled.pop(ifindex, None)
        return event

    def drop_superseded(self, events):
        """EVENTS without the poll events a switch message has since reported (the message's event replaces
        each one: one change, one event)."""
        gone, self.superseded = self.superseded, []
        return [e for e in events if not any(e is g for g in gone)] if gone else events

    def poll(self, t_ms):
        """The channel events one poll observed: one fresh GET_INTERFACE dump (never the call's cached view), each
        interface of the adapter whose channel differs from the snapshot's, in the dump's order, with the channel
        before it; the snapshot takes the new channel. An interface the watch did not know joins the set with no
        event (its first channel is no change)."""
        out = []
        for i in Live(self.ctx.transport, self.ctx.manifest, self.ctx.warnings).ifaces().values():
            if i['wiphy'] != self.idx:
                continue
            new = _chan_state(self.ctx, i)
            state = self.ifaces.get(i['ifindex'])
            if state is None:
                self.names.setdefault(i['ifindex'], i['ifname'])
                self.ifaces[i['ifindex']] = dict(new, iftype=i['iftype'])
                continue
            if all(state.get(f) == new[f] for f in CHAN):
                continue
            old = dict((f, state.get(f)) for f in CHAN)
            state.update(new)
            event = self._event(CHANNEL, t_ms, self.idx, i['ifindex'], CHANNEL_CMD, new, old)
            # until a message sets this interface's channel: the channel before this poll's move, and its event
            self.polled[i['ifindex']] = (old, event)
            out.append(event)
        return out

    def link(self, raw, t_ms):
        ev = _rtnl.link_event(raw)
        if ev is None or ev['ifindex'] not in self.names:
            return None
        state = self.ifaces.setdefault(ev['ifindex'], {})
        if state.get('up') == ev['up']:
            return None  # a link message that leaves the link as it was (another flag changed): no event
        old = {'up': state.get('up')}
        state['up'] = ev['up']
        return self._event(LINK, t_ms, None, ev['ifindex'], LINK_CMD, {'up': ev['up']}, old)


@op('events.watch')
def events_watch(ctx, adapter, duration_ms, max_events=256, kinds=None, channel_poll_ms=1000):
    live = ctx.live
    idx = live.adapter(adapter)
    if kinds is not None:
        if len(set(kinds)) != len(kinds):
            twice = sorted(set(k for k in kinds if kinds.count(k) > 1))
            raise Rtl8814auError('invalid_argument', 'kinds names %s twice; name each kind once'
                                 % ', '.join(twice), hint='events.watch takes a set of kind names')
        want = set(kinds)
    else:
        # the default watch is the watch of catalog 2.0: every message kind, and no channel poll (a cost on the
        # radio host and a kind a 2.0 client does not know) unless the caller names channel
        want = set(GROUP_OF_KIND) | {LINK}
    groups = set(GROUP_OF_KIND[k] for k in want if k in GROUP_OF_KIND)
    if want & TRACKED_KINDS:
        groups.add('config')  # the per-adapter filter needs the interface set kept current by this group
    groups = sorted(groups)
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
        # the groups first, then the interface set and the snapshot: no change between the two is lost
        watch = _Watch(ctx, idx, want)
        # the call's timeout_ms bounds the whole op: the watch waits no longer than the time the call has
        # left, and a call with less than a millisecond of it left watches nothing (a 0 ms window answers empty).
        # A watch of channel keeps back the time its last poll needs (a dump after the window), or that dump would
        # run past the deadline and the whole watch would answer timeout
        reserve_ms = LAST_POLL_MS if CHANNEL in want else 0
        left_ms = max(0, int((ctx.deadline * 10 ** 9 - start) // 10 ** 6) - reserve_ms)
        if left_ms < duration_ms:
            ctx.warnings.append('duration_ms %d is cut to %d ms, the time left of the call\'s timeout_ms%s; give a '
                                'larger timeout_ms to watch longer'
                                % (duration_ms, left_ms, ' less what the last channel poll needs' if reserve_ms else ''))
            duration_ms = left_ms
        end = start + duration_ms * 10 ** 6
        events, overruns = [], 0
        # the channel poll: one GET_INTERFACE dump each channel_poll_ms from the opening while the window lasts,
        # and one more when it ends (below)
        poll_ns = channel_poll_ms * 10 ** 6 if CHANNEL in want else None
        next_poll, polls = (start + poll_ns if poll_ns is not None else None), 0
        while len(events) < max_events:
            due = next_poll if next_poll is not None and next_poll < end else end
            if len(subs) == 1:
                sub, part = subs[0], subs[0].next(due)
            else:
                sub = ctx.transport.wait_events(subs, due)
                part = sub.next(due) if sub is not None else None
                if sub is not None and part is None:
                    continue  # nothing to read after all: wait again, the deadline ends the watch
            if part is None:
                now = clock()
                if now >= end:
                    break
                if next_poll is not None and now >= next_poll:
                    polls += 1
                    events.extend(watch.poll((now - start) // 10 ** 6)[:max_events - len(events)])
                    while next_poll <= now:
                        next_poll += poll_ns  # a poll that ran late skips the intervals it missed
                continue
            if part == 'overrun':
                overruns += 1  # an unknown number of events lost; the list may be incomplete, the warning says so
                continue
            t_ms = (clock() - start) // 10 ** 6
            for raw in part:
                if len(events) >= max_events:
                    break  # the rest of this batch is not delivered: the watch ended at max_events
                event = watch.link(raw, t_ms) if sub is link else watch.nl80211(sub, raw, t_ms)
                events = watch.drop_superseded(events)
                if event is not None:
                    events.append(event)
        if poll_ns is not None and len(events) < max_events:
            # the window's end: one last poll, so a change after the last full interval, or in a window shorter
            # than one interval, is read too
            polls += 1
            events.extend(watch.poll((clock() - start) // 10 ** 6)[:max_events - len(events)])
        elapsed_ms = (clock() - start) // 10 ** 6
    finally:
        for sub in subs:
            sub.close()
    if overruns:
        ctx.warnings.append('the multicast sockets of the watch reported %d overrun%s: an unknown number of events '
                            'was lost, this list of events is incomplete' % (overruns, 's' if overruns > 1 else ''))
    return {'wiphy': idx, 'events': events, 'ended': 'max_events' if len(events) >= max_events else 'duration',
            'elapsed_ms': elapsed_ms, 'lost': overruns > 0, 'overruns': overruns, 'groups': groups,
            'rtnetlink': [LINK_GROUP] if link is not None else [], 'channel_polls': polls}
