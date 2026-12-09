# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""adapter.capabilities: the live wiphy of each adapter, by wiphy name or by any of its interfaces."""
import re

from ..kernel import bound_phys, net_iface, other_phys
from ._words import expect_uapi_words

OP = 'adapter.capabilities'


def case_each_adapter_by_wiphy_name(ctx):
    phys = bound_phys(ctx)
    ctx.require(phys, 'no 8814au adapter')
    for phy, idx in sorted(phys.items()):
        r = ctx.result(OP, {'adapter': phy})
        ctx.expect((r['phy'], r['wiphy']) == (phy, idx), 'asked %s (wiphy %s), got %s %s'
                   % (phy, idx, r['phy'], r['wiphy']))
        ctx.expect('monitor' in r['iftypes'] + r['software_iftypes'], '%s offers no monitor iftype' % phy)
        # a command a newer kernel advertises that the vendored names lack reads unknown:<N>
        ctx.expect(r['commands'] and all(c.startswith('NL80211_CMD_') or re.fullmatch(r'unknown:[0-9]+', c)
                                         for c in r['commands']),
                   '%s commands %s' % (phy, r['commands'][:5]))


def case_by_interface_name(ctx):
    ifname = ctx.need_iface()
    i = net_iface(ctx, ifname)
    r = ctx.result(OP, {'adapter': ifname})
    ctx.expect(r['wiphy'] == i['wiphy'], '%s is on wiphy %s (sysfs), the op answered %s'
               % (ifname, i['wiphy'], r['wiphy']))


def case_missing_adapter(ctx):
    ctx.error(OP, {'adapter': 'nosuchphy99'}, 'not_found')


def case_other_driver_is_refused(ctx):
    others = other_phys(ctx)
    ctx.only_when(others, 'no wiphy of another driver on this machine')
    ctx.error(OP, {'adapter': others[0]}, 'not_our_driver')


def case_interface_types_are_uapi_words(ctx):
    """iftypes and software_iftypes are words of nl80211_iftype, or unknown:<N> (a newer kernel's type) that a
    warning names: none dropped."""
    phys = bound_phys(ctx)
    ctx.require(phys, 'no 8814au adapter')
    for phy in sorted(phys):
        expect_uapi_words(ctx, OP, ctx.ok(OP, {'adapter': phy}))
