# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""scan.run: a passive scan of one channel on the adapter's interface made a station (its type and link are put
back) ends and answers the scan results, each entry judged fresh exactly when this scan heard it (its seen time
against the scan window the op measured); the monitor vif is refused (invalid_argument) and so is the adapter's
interface in monitor mode (wrong_state, iface.set_type fixes it), both with nothing sent. A dwell per channel is
taken where the wiphy advertises SET_SCAN_DWELL and refused (unsupported, nothing sent) where it does not.
The scan is passive, so it sends no probe request: the case allows transmit for it alone."""
from ._setup import a_vif, monitor, station

OP = 'scan.run'
TRANSMIT = ('disruptive', 'transmit')


def _a_channel(ctx, ifname):
    bands = ctx.result('adapter.capabilities', {'adapter': ifname})['bands']
    usable = [f for b in sorted(bands) for f in bands[b]['freqs'] if f not in bands[b]['disabled']]
    ctx.require(usable, 'the adapter lists no usable channel')
    return usable[0]


def case_a_passive_scan_of_one_channel_ends_with_the_results(ctx):
    ifname = ctx.need_iface()
    ctx.need_admin()
    station(ctx)
    freq = _a_channel(ctx, ifname)
    env = ctx.ok(OP, {'ifname': ifname, 'passive': True, 'freqs': [freq]}, allow=TRANSMIT)
    r = env['result']
    ctx.expect(r['ifname'] == ifname and r['passive'] is True, 'result %r' % ({k: r[k] for k in r if k != 'bsses'},))
    ctx.expect(isinstance(r['elapsed_ms'], int) and r['elapsed_ms'] >= 0, 'elapsed_ms %r' % r['elapsed_ms'])
    # the driver reports only the entries heard since its previous report when a scan ends, so fresh must agree
    # with each entry's own age against the scan window (the linked BSS carries NL80211_BSS_STATUS, is reported at
    # every scan end and reads fresh even when the driver declined this scan: the nothing-new warning judges only
    # the entries the kernel gave no status for)
    wrong = [(b['bssid'], b['seen_ms_ago'], b['fresh']) for b in r['bsses']
             if b['fresh'] != (b['seen_ms_ago'] <= r['elapsed_ms'] if b['seen_ms_ago'] is not None else None)]
    ctx.expect(not wrong, 'fresh disagrees with seen_ms_ago and elapsed_ms %d: %r' % (r['elapsed_ms'], wrong))
    if r['bsses'] and not any(b['fresh'] for b in r['bsses'] if b['status'] is None):
        ctx.expect(any('heard nothing new' in w for w in env['warnings']),
                   'no entry but the link fresh and no warning: %r' % env['warnings'])
    if not r['bsses']:
        ctx.expect(env['warnings'], 'no BSS and no warning')


def case_a_dwell_is_taken_where_the_wiphy_advertises_it(ctx):
    """A passive scan of one channel with a dwell of 50 TU ends with the results where the wiphy advertises
    SET_SCAN_DWELL; elsewhere the dwell is refused as unsupported with nothing sent."""
    ifname = ctx.need_iface()
    ctx.need_admin()
    station(ctx)
    freq = _a_channel(ctx, ifname)
    ext = ctx.result('adapter.capabilities', {'adapter': ifname})['ext_features']
    args = {'ifname': ifname, 'passive': True, 'freqs': [freq], 'dwell_tu': 50}
    if 'SET_SCAN_DWELL' not in ext:
        env = ctx.error(OP, args, 'unsupported', allow=TRANSMIT)
        ctx.expect('nothing was sent' in env['error']['message'], 'the refusal %r says nothing of what was sent'
                   % env['error']['message'])
        return
    r = ctx.ok(OP, args, allow=TRANSMIT)['result']
    ctx.expect(r['ifname'] == ifname and r['passive'] is True, 'result %r' % ({k: r[k] for k in r if k != 'bsses'},))


def case_the_monitor_vif_is_refused(ctx):
    ifname, _, vif = a_vif(ctx)
    env = ctx.error(OP, {'ifname': vif, 'passive': True}, 'invalid_argument', allow=TRANSMIT)
    ctx.expect(ifname in (env['error'].get('hint') or ''), 'the hint %r names no %s'
               % (env['error'].get('hint'), ifname))


def case_the_adapters_interface_in_monitor_mode_is_refused(ctx):
    ifname = ctx.need_iface()
    ctx.need_admin()
    monitor(ctx)
    env = ctx.error(OP, {'ifname': ifname, 'passive': True}, 'wrong_state', allow=TRANSMIT)
    ctx.expect('iface.set_type' in (env['error'].get('hint') or ''), 'the hint %r names no iface.set_type'
               % env['error'].get('hint'))
