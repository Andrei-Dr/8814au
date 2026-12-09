# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""adapter.list: the wiphys sysfs binds to the driver's module, their interfaces, and a count of the others."""
from ..kernel import MODULE, bound_phys, other_phys, our_ifaces

OP = 'adapter.list'


def case_adapters_are_the_bound_wiphys(ctx):
    got = dict((a['phy'], a['wiphy']) for a in ctx.result(OP)['adapters'])
    want = bound_phys(ctx)
    ctx.expect(got == want, 'adapters %s, sysfs binds %s to %s' % (got, want, MODULE))


def case_interfaces_are_the_sysfs_interfaces(ctx):
    ifs = our_ifaces(ctx)
    for a in ctx.result(OP)['adapters']:
        want = sorted(n for n, i in ifs.items() if i['phy'] == a['phy'])
        ctx.expect(sorted(a['interfaces']) == want, '%s lists %s, sysfs has %s' % (a['phy'], a['interfaces'], want))


def case_other_drivers_are_counted(ctx):
    n = ctx.result(OP)['other_drivers']
    want = len(other_phys(ctx))
    ctx.expect(n == want, 'other_drivers %d, sysfs has %d wiphys of other drivers' % (n, want))
