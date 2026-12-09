# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""driver.doctor: the capabilities it reports are this process's CapEff, and it tells which ops may run."""
from ...manifest import load
from ...ops import REGISTRY

OP = 'driver.doctor'


def case_capabilities_are_capeff(ctx):
    caps = ctx.result(OP)['capabilities']
    got = (caps.get('CAP_NET_ADMIN'), caps.get('CAP_NET_RAW'))
    ctx.expect(got == (ctx.cap_net_admin, ctx.cap_net_raw), 'capabilities %s, CapEff says %s'
               % (got, (ctx.cap_net_admin, ctx.cap_net_raw)))


def case_every_op_says_whether_it_may_run(ctx):
    ops = ctx.result(OP)['ops']
    methods = load().methods
    ctx.expect(sorted(ops) == sorted(methods), 'doctor covers %s' % sorted(ops))
    have = {'none': True, 'CAP_NET_ADMIN': ctx.cap_net_admin, 'CAP_NET_RAW': ctx.cap_net_raw}
    for name, m in methods.items():
        need = m['x-privilege']
        if name not in REGISTRY.ops:
            # the catalog lists it ahead of its code: it may not run, whatever the privileges
            ctx.expect(ops[name]['may_run'] is False and ops[name]['reason'], '%s is not implemented: %r'
                       % (name, ops[name]))
        elif need in have and not have[need]:
            ctx.expect(ops[name]['may_run'] is False and need in (ops[name]['reason'] or ''),
                       '%s needs %s: %r' % (name, need, ops[name]))
