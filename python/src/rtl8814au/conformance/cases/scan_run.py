# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""scan.run: a passive scan of one channel on the adapter's interface made a station (its type and link are put
back) ends and answers the scan results, no entry judged fresh or stale; the monitor vif is refused (invalid_argument)
and so is the adapter's interface in monitor mode (wrong_state, iface.set_type fixes it), both with nothing sent.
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
    # the driver re-reports its whole cache when any scan ends, so no entry is judged by its last-seen time
    ctx.expect(all(b['fresh'] is None for b in r['bsses']), 'an entry judged fresh or stale: %r'
               % [(b['bssid'], b['fresh']) for b in r['bsses'] if b['fresh'] is not None])
    if not r['bsses']:
        ctx.expect(env['warnings'], 'no BSS and no warning')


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
