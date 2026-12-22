# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""events.watch: a bounded watch of the adapter's interface delivers only that adapter's events of the kinds
asked for, each with the fields the kernel did not send null and named in absent, and ends with its window (or
at max_events); a kind that does not exist, no kind at all, or the same kind twice is refused before anything
is opened. Nothing to wait for here: the groups are quiet in a lab, so an empty list is a passing answer.

One case judges nothing and records what it saw: whether retuning a monitor interface (iface.set_channel)
sends any event at all, with a link down and up before it and another after it as the proof that the watch was
listening across the channel set. Another judges the polled channel kind: a channel set on a monitor interface
while a watch of channel runs is reported with the channel before it and the one set, as the SDK's poll."""
import threading

from ._setup import a_freq, monitor

OP = 'events.watch'
WATCH_MS = 8000   # the window of the retune case: the settle time, the retune, and the two link down and up
                  # (a link down and up reloads the firmware, so the case needs room for both flaps)
SETTLE_S = 0.5    # how long the retune case lets the watch join its groups (it cannot say when it has)
POLL_WATCH_MS, POLL_MS = 3000, 200   # the channel case: its window and its poll interval
# each kind and the multicast group that carries it (link: rtnetlink's, on its own socket)
GROUP = {'connect': 'mlme', 'roam': 'mlme', 'disconnect': 'mlme', 'station_new': 'mlme', 'station_del': 'mlme',
         'ch_switch': 'mlme', 'ch_switch_started': 'mlme', 'mic_failure': 'mlme', 'iface_new': 'config',
         'iface_del': 'config', 'iface_type': 'config', 'reg_change': 'regulatory', 'link': 'RTMGRP_LINK',
         'channel': 'config'}   # channel: no group carries it (the SDK polls); its watch joins config
KINDS = tuple(GROUP)
# what a watch with no kinds delivers: every kind but channel, which only a watch that names it polls for
DEFAULT = tuple(k for k in KINDS if k != 'channel')
# the kinds whose messages name the adapter only by an ifindex: a watch of any of them joins the config group
# too, to keep the interface set that tells those messages apart current, even when no interface kind is asked
TRACKED = {'ch_switch', 'ch_switch_started', 'station_new', 'station_del', 'link', 'channel'}


def _a_watch(ctx, args):
    """One watch of the adapter's interface; every event delivered is this adapter's, of the kinds asked for,
    with absent agreeing with the nulls of its data and of its old values (the op names those as old.<field>)."""
    ifname = ctx.need_iface()
    wiphy = ctx.result('iface.info', {'ifname': ifname})['wiphy']
    ours = set(i['ifindex'] for i in ctx.result('iface.list', {'adapter': ifname})['interfaces'])
    env = ctx.ok('events.watch', dict(args, adapter=ifname))
    r = env['result']
    ctx.expect(r['wiphy'] == wiphy, 'the watch is of wiphy %r, not %d' % (r['wiphy'], wiphy))
    ctx.expect(r['ended'] in ('duration', 'max_events'), 'ended %r' % r['ended'])
    ctx.expect(r['ended'] == 'max_events' or len(r['events']) <= args.get('max_events', 256),
               '%d events past max_events' % len(r['events']))
    ctx.expect(isinstance(r['elapsed_ms'], int) and 0 <= r['elapsed_ms'] <= 1500, 'elapsed_ms %r' % r['elapsed_ms'])
    ctx.expect(isinstance(r['lost'], bool) and (r['lost'] == (r['overruns'] > 0)),
               'lost %r with %r overruns' % (r['lost'], r['overruns']))
    if r['lost']:
        ctx.expect(any('lost' in w for w in env['warnings']), 'lost with no warning: %r' % env['warnings'])
    kinds = args.get('kinds', DEFAULT)
    asked = set(GROUP[k] for k in kinds)
    want = asked - {'RTMGRP_LINK'}
    if set(kinds) & TRACKED:
        want.add('config')
    ctx.expect('channel' in kinds or r['channel_polls'] == 0, '%d channel polls by a watch that did not name '
               'channel' % r['channel_polls'])
    ctx.expect(r['groups'] == sorted(want), 'groups %r for %r' % (r['groups'], sorted(asked)))
    ctx.expect(r['rtnetlink'] == sorted(asked & {'RTMGRP_LINK'}), 'rtnetlink %r for %r'
               % (r['rtnetlink'], sorted(asked)))
    for e in r['events']:
        ctx.expect(e['kind'] in kinds, 'kind %r was not asked for' % e['kind'])
        ctx.expect(e['emitted_by'] in (('sdk_poll',) if e['kind'] == 'channel' else ('driver', 'kernel')),
                   'emitted_by %r of a %s event' % (e['emitted_by'], e['kind']))
        ctx.expect(0 <= e['t_ms'] <= r['elapsed_ms'], 't_ms %r past elapsed_ms %r' % (e['t_ms'], r['elapsed_ms']))
        ctx.expect(e['wiphy'] is None or e['wiphy'] == wiphy, 'event of wiphy %r' % e['wiphy'])
        if e['kind'] == 'iface_new' and e['ifindex'] is not None:
            ours.add(e['ifindex'])  # an interface added while the watch ran is the adapter's from its event on
        # a named event is one of an interface the watch knows; an event of this wiphy of an interface it does
        # not (one created while the watch ran, of an iface kind the watch does not deliver) arrives unnamed
        ctx.expect(e['ifname'] is None or e['ifindex'] in ours, 'event of ifindex %r named %r'
                   % (e['ifindex'], e['ifname']))
        nulls = sorted([k for k, v in e['data'].items() if v is None]
                       + ['old.' + k for k, v in (e['old'] or {}).items() if v is None])
        ctx.expect(nulls == e['absent'], 'absent %r does not name the null fields %r' % (e['absent'], nulls))
    return env, r


def case_a_bounded_watch_ends_with_its_window(ctx):
    _, r = _a_watch(ctx, {'duration_ms': 1000})
    ctx.expect(r['ended'] == 'duration', 'ended %r before the window passed' % r['ended'])


def case_a_watch_of_one_kind_delivers_only_that_kind(ctx):
    _, r = _a_watch(ctx, {'duration_ms': 1000, 'kinds': ['disconnect']})
    ctx.expect(all(e['kind'] == 'disconnect' for e in r['events']), 'kinds %r'
               % sorted(set(e['kind'] for e in r['events'])))


def case_no_kind_at_all_is_refused(ctx):
    ctx.error('events.watch', {'adapter': ctx.need_iface(), 'duration_ms': 1000, 'kinds': []}, 'invalid_argument')


def case_a_kind_that_does_not_exist_is_refused(ctx):
    ctx.error('events.watch', {'adapter': ctx.need_iface(), 'duration_ms': 1000, 'kinds': ['auth']},
              'invalid_argument')


def case_the_same_kind_twice_is_refused(ctx):
    ctx.error('events.watch', {'adapter': ctx.need_iface(), 'duration_ms': 1000, 'kinds': ['roam', 'roam']},
              'invalid_argument')


def case_a_monitor_retune_is_recorded(ctx):
    """Recorded, not judged: the events a watch of the default kinds (every kind but channel) delivers when a monitor
    interface is retuned. The watch runs in a second thread; after SETTLE_S the case takes the link down and up (the
    pre-control: its two link events prove the watch was listening before the channel is set), sets another channel the
    adapter offers, then takes the link down and up again (the post-control). The recorded retune count covers only the
    events between the second link event of the pre-control and the first of the post-control - the window in which the
    watch was listening and nothing but the retune could have moved. Skip without both controls (the watch was not
    listening, or stopped before the post-control). It fails only on an error envelope."""
    orig = monitor(ctx)
    ifname = ctx.need_iface()
    here = ctx.result('iface.info', {'ifname': ifname}).get('freq')
    _, freq = a_freq(ctx, avoid=(here, orig.get('freq')))
    box, ended = {}, threading.Event()

    def watch():
        try:
            box['env'] = ctx.second_call(OP, {'adapter': ifname, 'duration_ms': WATCH_MS},
                                         timeout_ms=WATCH_MS + 10000)
        except Exception as e:  # noqa: BLE001 - reported by the case, in its own thread
            box['error'] = e
        finally:
            ended.set()

    thread = threading.Thread(target=watch, name='events.watch retune case', daemon=True)
    thread.start()
    ended.wait(SETTLE_S)  # a watch that already ended (a scripted one) needs no settling
    ctx.ok('link.set_state', {'ifname': ifname, 'up': False})
    ctx.ok('link.set_state', {'ifname': ifname, 'up': True})
    ctx.ok('iface.set_channel', {'ifname': ifname, 'freq': freq})
    ctx.ok('link.set_state', {'ifname': ifname, 'up': False})
    ctx.ok('link.set_state', {'ifname': ifname, 'up': True})
    ctx.expect(ended.wait(WATCH_MS / 1000.0 + 10), 'the watch did not end %d s after its %d ms window'
               % (10, WATCH_MS))
    if 'error' in box:
        raise box['error']
    env = box['env']
    ctx.expect(isinstance(env, dict) and env.get('ok') is True, 'events.watch failed: %r'
               % (env.get('error') if isinstance(env, dict) else env))
    events = env['result']['events']
    control = [k for k, e in enumerate(events) if e['kind'] == 'link' and e['ifname'] == ifname]
    ctx.require(len(control) >= 4, 'the controls were not seen (%d link events of %s, for the two link down and '
                'up around the retune): the watch may not have been listening when the channel was set, or '
                'stopped before the retune'
                % (len(control), ifname))
    between = events[control[1] + 1:control[2]]
    return 'control: %d link events; retune: %d events (%s)' % (
        len(control), len(between), ', '.join(sorted(set(e['kind'] for e in between))))


def polled_change(events, ifname, before, after):
    """True when EVENTS hold the poll's report of IFNAME moving from BEFORE to AFTER MHz. Judged by the values, not
    by the list position: a polled event's t_ms is the poll's, later than the set."""
    return any(e['kind'] == 'channel' and e['ifname'] == ifname and e['emitted_by'] == 'sdk_poll'
               and e['cmd'] == 'NL80211_CMD_GET_INTERFACE' and (e['old'] or {}).get('freq') == before
               and e['data'].get('freq') == after for e in events)


def case_a_monitor_channel_set_during_a_watch_is_reported_with_old_and_new(ctx):
    """A watch of channel runs in a second thread (poll every POLL_MS); after SETTLE_S the case sets another
    channel the adapter offers on the monitor interface. The watch must report it: a channel event of that
    interface whose old freq is the channel before and whose data freq is the one set, emitted_by sdk_poll. Skip
    when the watch ended before the channel was set (it could not have seen it)."""
    monitor(ctx)
    ifname = ctx.need_iface()
    here = ctx.result('iface.info', {'ifname': ifname}).get('freq')
    _, freq = a_freq(ctx, avoid=(here,))
    box, ended = {}, threading.Event()

    def watch():
        try:
            box['env'] = ctx.second_call(OP, {'adapter': ifname, 'duration_ms': POLL_WATCH_MS, 'kinds': ['channel'],
                                              'channel_poll_ms': POLL_MS}, timeout_ms=POLL_WATCH_MS + 10000)
        except Exception as e:  # noqa: BLE001 - reported by the case, in its own thread
            box['error'] = e
        finally:
            ended.set()

    thread = threading.Thread(target=watch, name='events.watch channel case', daemon=True)
    thread.start()
    early = ended.wait(SETTLE_S)  # a watch that already ended (a scripted one) cannot see the set
    ctx.ok('iface.set_channel', {'ifname': ifname, 'freq': freq})
    ctx.expect(ended.wait(POLL_WATCH_MS / 1000.0 + 10), 'the watch did not end %d s after its %d ms window'
               % (10, POLL_WATCH_MS))
    if 'error' in box:
        raise box['error']
    env = box['env']
    ctx.expect(isinstance(env, dict) and env.get('ok') is True, 'events.watch failed: %r'
               % (env.get('error') if isinstance(env, dict) else env))
    ctx.require(not early, 'the watch ended before the channel was set: nothing to judge')
    r = env['result']
    ctx.expect(polled_change(r['events'], ifname, here, freq), 'no channel event of %s from %r to %r MHz in %d '
               'polls: %r' % (ifname, here, freq, r['channel_polls'],
                              [(e['kind'], e['old'], e['data']) for e in r['events']]))
    return 'channel %r -> %r MHz seen in %d polls' % (here, freq, r['channel_polls'])
