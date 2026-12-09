# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""counters.read: counters never go backwards inside an epoch, not even across a link down and up; the epoch
is the kernel's; a vif is read on its parent; filters filter."""
from ..kernel import SYS_MOD, net_iface, our_ifaces
from ._setup import VIF

OP = 'counters.read'


def _values(ctx, r, kind='counter'):
    """{name: value} of the entries of KIND; Skip when there are none (the manifest has no stat table yet, so no
    entry says which names are counters, and a check over nothing would pass on nothing)."""
    v = dict((c['name'], c['value']) for c in r['counters'] if c.get('kind') == kind)
    ctx.require(v, 'no entry has kind %r: the manifest labels no counter yet' % kind)
    return v


def case_counters_do_not_go_backwards(ctx):
    ifname = ctx.need_iface()
    a = ctx.result(OP, {'ifname': ifname})
    ctx.only_when(a['labeled'], 'unlabeled counters: no kind tells a counter from a gauge')
    b = ctx.result(OP, {'ifname': ifname})
    before, after = _values(ctx, a), _values(ctx, b)
    back = sorted(n for n in before if after.get(n, 0) < before[n])
    ctx.expect(a['epoch'] == b['epoch'] and not back, 'went backwards: %s' % back)


def case_epoch_is_the_kernels(ctx):
    ifname = ctx.need_iface()
    e = ctx.result(OP, {'ifname': ifname})['epoch']
    want = {'boot_id': ctx.read('proc/sys/kernel/random/boot_id'),
            'ifindex': net_iface(ctx, ifname)['ifindex'],
            'srcversion': ctx.read(SYS_MOD + '/srcversion'),
            'rtw_api': ctx.read(SYS_MOD + '/parameters/rtw_api')}
    got = dict((k, e.get(k)) for k in want)
    ctx.expect(got == want, 'epoch %s, kernel %s' % (got, want))


def case_link_down_up_does_not_restart_them(ctx):
    ifname = ctx.need_iface()
    ctx.need_admin()
    a = ctx.result(OP, {'ifname': ifname})
    ctx.only_when(a['labeled'], 'unlabeled counters')
    _values(ctx, a)
    up = net_iface(ctx, ifname)['up']
    ctx.defer(lambda: ctx.ok('link.set_state', {'ifname': ifname, 'up': up}))
    ctx.ok('link.set_state', {'ifname': ifname, 'up': not up})
    ctx.ok('link.set_state', {'ifname': ifname, 'up': up})
    b = ctx.result(OP, {'ifname': ifname})
    before, after = _values(ctx, a), _values(ctx, b)
    back = sorted(n for n in before if after.get(n, 0) < before[n])
    ctx.expect(not back, 'restarted by a link down and up: %s' % back)
    ctx.expect(a['epoch'] == b['epoch'], 'the epoch moved: %s -> %s' % (a['epoch'], b['epoch']))


def case_a_vif_is_read_on_its_parent(ctx):
    ifname = ctx.need_iface()
    me = our_ifaces(ctx)
    vifs = [n for n, i in me.items() if i['phy'] == me[ifname]['phy'] and n != ifname]
    if not vifs:
        ctx.need_admin()
        ctx.defer(lambda: ctx.ok('iface.del', {'ifname': VIF}))
        ctx.ok('iface.add_monitor', {'adapter': me[ifname]['phy'], 'name': VIF})
        vifs = [VIF]
    r = ctx.result(OP, {'ifname': vifs[0]})
    ctx.expect(r['read_from'] == ifname, '%s read from %r, its parent is %s' % (vifs[0], r['read_from'], ifname))


def case_filters(ctx):
    ifname = ctx.need_iface()
    every = ctx.result(OP, {'ifname': ifname})
    ctx.require(every['counters'], 'no counters')
    name = every['counters'][0]['name']
    one = ctx.result(OP, {'ifname': ifname, 'names': [name]})['counters']
    ctx.expect([c['name'] for c in one] == [name], 'names=[%s] gave %s' % (name, [c['name'] for c in one]))
    if not every['labeled']:
        return
    if any(c.get('domain') for c in every['counters']):
        usb = ctx.result(OP, {'ifname': ifname, 'domain': 'usb'})['counters']
        want = sorted(c['name'] for c in every['counters'] if c.get('domain') == 'usb')
        ctx.expect(sorted(c['name'] for c in usb) == want,
                   'domain=usb gave %s, the usb counters are %s' % ([c['name'] for c in usb], want))
    else:
        # no counter carries a domain (this SDK's manifest has no stat table yet): the SDK cannot filter, so the
        # filter is refused as unavailable, never empty
        ctx.error(OP, {'ifname': ifname, 'domain': 'usb'}, 'unavailable')


def case_missing_interface(ctx):
    ctx.error(OP, {'ifname': 'nosuchif99'}, 'not_found')
