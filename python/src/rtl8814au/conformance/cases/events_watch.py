# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""events.watch: a bounded watch of the adapter's interface delivers only that adapter's events of the kinds
asked for, each with the fields the kernel did not send null and named in absent, and ends with its window (or
at max_events); a kind that does not exist, no kind at all, or the same kind twice is refused before anything
is opened. Nothing to wait for here: the groups are quiet in a lab, so an empty list is a passing answer."""
OP = 'events.watch'
# each kind and the multicast group that carries it (link: rtnetlink's, on its own socket)
GROUP = {'connect': 'mlme', 'roam': 'mlme', 'disconnect': 'mlme', 'station_new': 'mlme', 'station_del': 'mlme',
         'ch_switch': 'mlme', 'ch_switch_started': 'mlme', 'mic_failure': 'mlme', 'iface_new': 'config',
         'iface_del': 'config', 'iface_type': 'config', 'reg_change': 'regulatory', 'link': 'RTMGRP_LINK'}
KINDS = tuple(GROUP)


def _a_watch(ctx, args):
    """One watch of the adapter's interface; every event delivered is this adapter's, of the kinds asked for,
    with absent agreeing with the nulls of its data."""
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
    asked = set(GROUP[k] for k in args.get('kinds', KINDS))
    ctx.expect(r['groups'] == sorted(asked - {'RTMGRP_LINK'}), 'groups %r for %r' % (r['groups'], sorted(asked)))
    ctx.expect(r['rtnetlink'] == sorted(asked & {'RTMGRP_LINK'}), 'rtnetlink %r for %r'
               % (r['rtnetlink'], sorted(asked)))
    for e in r['events']:
        ctx.expect(e['kind'] in args.get('kinds', KINDS), 'kind %r was not asked for' % e['kind'])
        ctx.expect(e['emitted_by'] in ('driver', 'kernel'), 'emitted_by %r' % e['emitted_by'])
        ctx.expect(0 <= e['t_ms'] <= r['elapsed_ms'], 't_ms %r past elapsed_ms %r' % (e['t_ms'], r['elapsed_ms']))
        ctx.expect(e['wiphy'] is None or e['wiphy'] == wiphy, 'event of wiphy %r' % e['wiphy'])
        if e['kind'] == 'iface_new' and e['ifindex'] is not None:
            ours.add(e['ifindex'])  # an interface added while the watch ran is the adapter's from its event on
        ctx.expect(e['ifindex'] is None or e['ifindex'] in ours, 'event of ifindex %r' % e['ifindex'])
        nulls = sorted(k for k, v in e['data'].items() if v is None)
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
