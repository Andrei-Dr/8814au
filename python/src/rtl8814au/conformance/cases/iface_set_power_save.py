# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""iface.set_power_save: the state turned over reads back and iface.info agrees, the same request again changes
nothing, and the state found is put back (on the adapter's interface made a station; its type and link are put
back too); a build without power save (no LPS, the default) refuses "on" as unsupported with EOPNOTSUPP, and the
state still reads off; the adapter's interface in monitor mode is refused (wrong_state, iface.set_type fixes it),
the monitor vif too (invalid_argument: no op gives it power save), both with nothing sent, and iface.info gives the
vif no power save. Power save only changes a state (a build with LPS enters it as a station linked to an AP), so
nothing here transmits."""
import errno

from ._setup import a_vif, monitor, station

OP = 'iface.set_power_save'


def _state(ctx, ifname):
    return ctx.result('iface.info', {'ifname': ifname}).get('power_save')


def case_turned_over_reads_back_and_is_put_back(ctx):
    ifname = ctx.need_iface()
    ctx.need_admin()
    station(ctx)
    before = _state(ctx, ifname)
    ctx.require(before is not None, 'the kernel reports no power save state for %s' % ifname)
    ctx.defer(lambda: ctx.ok(OP, {'ifname': ifname, 'enabled': before}))
    env = ctx.call(OP, {'ifname': ifname, 'enabled': not before})
    if not before and env.get('ok') is False and (env.get('error') or {}).get('code') == 'unsupported':
        # a build without power save: "on" refused before the driver stores it, so cfg80211 keeps "off"
        ctx.expect(env['error'].get('errno') == errno.EOPNOTSUPP, 'the refusal carries errno %r, not EOPNOTSUPP'
                   % env['error'].get('errno'))
        after = _state(ctx, ifname)
        ctx.expect(after is False, 'iface.info reports %r after power save on was refused' % after)
        again = ctx.ok(OP, {'ifname': ifname, 'enabled': False})
        ctx.expect(again['changed'] is False and again['previous'] == {'enabled': False},
                   'off after the refusal: changed %r previous %r' % (again['changed'], again['previous']))
        return
    ctx.expect(env.get('ok') is True, '%s %r failed: %r' % (OP, not before, env.get('error')))
    ctx.expect(env['result'] == {'ifname': ifname, 'enabled': not before}, 'result %r, asked %r'
               % (env['result'], not before))
    ctx.expect(env['changed'] is True and env['previous'] == {'enabled': before},
               'changed %r previous %r, the state before %r' % (env['changed'], env['previous'], before))
    after = _state(ctx, ifname)
    ctx.expect(after is (not before), 'iface.info reports %r after asking %r' % (after, not before))
    again = ctx.ok(OP, {'ifname': ifname, 'enabled': not before})
    ctx.expect(again['changed'] is False and again['previous'] == {'enabled': not before},
               'the same request again: changed %r previous %r' % (again['changed'], again['previous']))


def case_the_monitor_vif_is_refused(ctx):
    ifname, _, vif = a_vif(ctx)
    env = ctx.error(OP, {'ifname': vif, 'enabled': True}, 'invalid_argument')
    ctx.expect(ifname in (env['error'].get('hint') or ''), 'the hint %r names no %s'
               % (env['error'].get('hint'), ifname))
    ctx.expect(_state(ctx, vif) is None, 'iface.info gives the vif %s a power save state' % vif)


def case_the_adapters_interface_in_monitor_mode_is_refused(ctx):
    ifname = ctx.need_iface()
    ctx.need_admin()
    monitor(ctx)
    env = ctx.error(OP, {'ifname': ifname, 'enabled': True}, 'wrong_state')
    ctx.expect('iface.set_type' in (env['error'].get('hint') or ''), 'the hint %r names no iface.set_type'
               % env['error'].get('hint'))
