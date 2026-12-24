# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""adapter.wiphy_params: the values of each adapter, by wiphy name and by an interface on it, agree, the derived
values follow the raw ones, and a module of this tree reports the retry limits it programs (never cfg80211's 0)."""
from ..kernel import bound_phys

OP = 'adapter.wiphy_params'
OFF = 0xffffffff


def case_each_adapter_reports_its_values(ctx):
    phys = bound_phys(ctx)
    ctx.require(phys, 'no 8814au adapter')
    for phy, idx in sorted(phys.items()):
        r = ctx.result(OP, {'adapter': phy})
        ctx.expect((r['phy'], r['wiphy']) == (phy, idx), 'asked %s (wiphy %s), got %s %s'
                   % (phy, idx, r['phy'], r['wiphy']))
        raw = r['raw']
        for k in ('rts_threshold', 'frag_threshold'):
            want = None if raw[k] in (None, OFF) else raw[k]
            ctx.expect(r[k] == want, '%s: %s %r from raw %r' % (phy, k, r[k], raw[k]))
        for k in ('retry_short', 'retry_long'):
            ctx.expect(r[k] is not None and r[k] >= 1, '%s reports %s %r' % (phy, k, r[k]))


def case_by_interface_name(ctx):
    ifname = ctx.need_iface()
    by_if = ctx.result(OP, {'adapter': ifname})
    by_phy = ctx.result(OP, {'adapter': by_if['phy']})
    ctx.expect(by_if == by_phy, '%s and %s answer differently: %r / %r' % (ifname, by_if['phy'], by_if, by_phy))
