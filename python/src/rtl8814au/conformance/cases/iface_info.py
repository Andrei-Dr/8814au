# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""iface.info: index, wiphy, link state, address and monitor-ness agree with sysfs."""
from ..kernel import ARPHRD_IEEE80211_RADIOTAP, net_iface, other_phys

OP = 'iface.info'


def case_matches_sysfs(ctx):
    ifname = ctx.need_iface()
    r = ctx.result(OP, {'ifname': ifname})
    i = net_iface(ctx, ifname)
    got = (r['ifindex'], r['wiphy'], r['up'], (r.get('mac') or '').lower(), r['iftype'] == 'monitor')
    want = (i['ifindex'], i['wiphy'], i['up'], (i['address'] or '').lower(), i['type'] == ARPHRD_IEEE80211_RADIOTAP)
    ctx.expect(got == want, '(ifindex, wiphy, up, mac, monitor) %s, sysfs %s' % (got, want))


def case_channel_fields_are_null_or_plausible(ctx):
    r = ctx.result(OP, {'ifname': ctx.need_iface()})
    f = r.get('freq')
    ctx.expect(f is None or 2300 <= f <= 7200, 'freq %r' % f)
    ctx.expect(f != 0, 'freq 0: an unset channel is null, never 0')


def case_missing_interface(ctx):
    ctx.error(OP, {'ifname': 'nosuchif99'}, 'not_found')


def case_other_driver_interface(ctx):
    others = set(other_phys(ctx))
    names = [n for n in ctx.listdir('sys/class/net') if (net_iface(ctx, n) or {}).get('phy') in others]
    ctx.only_when(names, 'no interface of another driver on this machine')
    ctx.error(OP, {'ifname': names[0]}, 'not_our_driver')
