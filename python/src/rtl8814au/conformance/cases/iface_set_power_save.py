# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""iface.set_power_save: the state turned over reads back and iface.info agrees, the same request again changes
nothing, and the state found is put back; the monitor vif is refused with nothing sent and iface.info gives it no
power save. Power save only records a state (the driver applies it to a station linked to an AP), so nothing here
transmits."""
from ._setup import a_vif

OP = 'iface.set_power_save'


def _state(ctx, ifname):
    return ctx.result('iface.info', {'ifname': ifname}).get('power_save')


def case_turned_over_reads_back_and_is_put_back(ctx):
    ifname = ctx.need_iface()
    ctx.need_admin()
    before = _state(ctx, ifname)
    ctx.require(before is not None, 'the kernel reports no power save state for %s' % ifname)
    ctx.defer(lambda: ctx.ok(OP, {'ifname': ifname, 'enabled': before}))
    env = ctx.ok(OP, {'ifname': ifname, 'enabled': not before})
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
    env = ctx.error(OP, {'ifname': vif, 'enabled': True}, 'wrong_state')
    ctx.expect(ifname in (env['error'].get('hint') or ''), 'the hint %r names no %s'
               % (env['error'].get('hint'), ifname))
    ctx.expect(_state(ctx, vif) is None, 'iface.info gives the vif %s a power save state' % vif)
