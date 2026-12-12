# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""iface.set_mac: the monitor vif, down, takes a new address that reads back and iface.info agrees, the same
request again changes nothing, and the address and the vif's link state found are put back; an up interface and
an address the driver refuses are refused with the address unchanged. The new address differs from the one found
in its last bit only (a unicast address of the same vendor), so nothing outside the host sees it: the vif is down
while it holds it."""
from ..kernel import net_iface
from ._setup import a_vif

OP = 'iface.set_mac'


def _mac(ctx, ifname):
    return ctx.result('iface.info', {'ifname': ifname}).get('mac')


def _other(mac):
    return mac[:-2] + '%02x' % (int(mac[-2:], 16) ^ 1)


def case_a_down_vif_takes_an_address_and_gives_it_back(ctx):
    _, _, vif = a_vif(ctx)
    before = _mac(ctx, vif)
    ctx.require(before, 'GET_INTERFACE reports no address for %s' % vif)
    up = net_iface(ctx, vif)['up']
    # cleanups run last first: the address goes back while the vif is down, then its link state
    ctx.defer(lambda: ctx.ok('link.set_state', {'ifname': vif, 'up': up}))
    if any(int(x, 16) for x in before.split(':')):
        ctx.defer(lambda: ctx.ok(OP, {'ifname': vif, 'mac': before}))
    # else the vif never had an address (all zero): the op refuses that one, so it cannot be put back; the case's
    # own vif is deleted afterwards, and a vif of the adapter's keeps the address the case gave it
    ctx.ok('link.set_state', {'ifname': vif, 'up': False})
    new = _other(before)
    env = ctx.ok(OP, {'ifname': vif, 'mac': new})
    ctx.expect(env['result'] == {'ifname': vif, 'mac': new}, 'result %r, asked %s' % (env['result'], new))
    ctx.expect(env['changed'] is True and env['previous'] == {'mac': before},
               'changed %r previous %r, the address before %s' % (env['changed'], env['previous'], before))
    ctx.expect(_mac(ctx, vif) == new, 'iface.info reports %s after asking %s' % (_mac(ctx, vif), new))
    again = ctx.ok(OP, {'ifname': vif, 'mac': new.upper()})
    ctx.expect(again['changed'] is False, 'the same address again: changed %r' % again['changed'])


def case_an_up_interface_is_refused(ctx):
    ifname = ctx.need_iface()
    ctx.need_admin()
    ctx.require(net_iface(ctx, ifname)['up'], '%s is down' % ifname)
    before = _mac(ctx, ifname)
    ctx.require(before, 'GET_INTERFACE reports no address for %s' % ifname)
    env = ctx.error(OP, {'ifname': ifname, 'mac': _other(before)}, 'wrong_state')
    ctx.expect('link.set_state' in (env['error'].get('hint') or ''), 'the hint %r names no link.set_state'
               % env['error'].get('hint'))
    ctx.expect(_mac(ctx, ifname) == before, 'a refused request changed the address of %s' % ifname)


def case_an_address_the_driver_refuses_is_refused(ctx):
    ifname = ctx.need_iface()
    ctx.need_admin()
    before = _mac(ctx, ifname)
    for mac in ('00:00:00:00:00:00', 'ff:ff:ff:ff:ff:ff', '01:00:5e:00:00:01'):
        ctx.error(OP, {'ifname': ifname, 'mac': mac}, 'invalid_argument')
    ctx.expect(_mac(ctx, ifname) == before, 'a refused request changed the address of %s' % ifname)
