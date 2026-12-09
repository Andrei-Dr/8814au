# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""iface.list: the interfaces sysfs puts on this driver's wiphys, with their index, wiphy and type."""
from ..kernel import ARPHRD_IEEE80211_RADIOTAP, bound_phys, our_ifaces
from ._words import expect_uapi_words

OP = 'iface.list'


def _rows(ifaces):
    return sorted((i['ifname'], i['ifindex'], i['wiphy'], i['iftype'] == 'monitor') for i in ifaces)


def _want(ifs):
    return sorted((n, i['ifindex'], i['wiphy'], i['type'] == ARPHRD_IEEE80211_RADIOTAP) for n, i in ifs.items())


def case_interfaces_are_the_sysfs_interfaces(ctx):
    got = _rows(ctx.result(OP)['interfaces'])
    want = _want(our_ifaces(ctx))
    ctx.expect(got == want, '(name, ifindex, wiphy, monitor) %s, sysfs %s' % (got, want))


def case_filtered_by_adapter(ctx):
    phys = bound_phys(ctx)
    ctx.require(phys, 'no 8814au adapter')
    for phy in sorted(phys):
        got = _rows(ctx.result(OP, {'adapter': phy})['interfaces'])
        want = _want(dict((n, i) for n, i in our_ifaces(ctx).items() if i['phy'] == phy))
        ctx.expect(got == want, '%s: %s, sysfs %s' % (phy, got, want))


def case_missing_adapter(ctx):
    ctx.error(OP, {'adapter': 'nosuchphy99'}, 'not_found')


def case_interface_types_are_uapi_words(ctx):
    """Each interface type is a word of nl80211_iftype, or unknown:<N> (a newer kernel's type) that a warning names."""
    expect_uapi_words(ctx, OP, ctx.ok(OP))
