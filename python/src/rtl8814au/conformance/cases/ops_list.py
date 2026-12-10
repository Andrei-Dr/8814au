# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""ops.list: every catalog op once, and availability that follows this process's privileges."""
from ...manifest import load
from ...ops import REGISTRY

OP = 'ops.list'


def case_every_catalog_op_once(ctx):
    names = [o['name'] for o in ctx.result(OP)['ops']]
    ctx.expect(len(names) == len(set(names)), 'an op is listed twice: %s' % names)
    want = sorted(load().methods)
    ctx.expect(sorted(names) == want, 'listed %s, the catalog has %s' % (sorted(names), want))


def case_privilege_decides_availability(ctx):
    """An op this process lacks the privilege for is unavailable and says which privilege; an op this SDK build
    does not implement (the catalog lists it ahead of its code) is unavailable whatever the privileges."""
    for o in ctx.result(OP)['ops']:
        if o['name'] not in REGISTRY.ops:
            ctx.expect(o['available'] is False and o['reason'],
                       '%s is not implemented in this SDK, yet: available=%s reason=%r'
                       % (o['name'], o['available'], o['reason']))
        elif o['privilege'] == 'CAP_NET_ADMIN' and not ctx.cap_net_admin or \
                o['privilege'] == 'CAP_NET_RAW' and not ctx.cap_net_raw:
            ctx.expect(o['available'] is False and o['privilege'] in (o['reason'] or ''),
                       '%s needs %s, which this process lacks, yet: available=%s reason=%r'
                       % (o['name'], o['privilege'], o['available'], o['reason']))
        if o['available']:
            ctx.expect(o['reason'] is None, '%s is available with a reason %r' % (o['name'], o['reason']))


def case_available_only_filters(ctx):
    every = ctx.result(OP)['ops']
    some = ctx.result(OP, {'available_only': True})['ops']
    ctx.expect(sorted(o['name'] for o in some) == sorted(o['name'] for o in every if o['available']),
               'available_only listed %s' % [o['name'] for o in some])


def case_safety_filters(ctx):
    some = ctx.result(OP, {'safety': 'read'})['ops']
    ctx.expect(some and all(o['safety'] == 'read' for o in some), 'safety=read listed %s' % some)


def case_bad_argument_is_refused(ctx):
    ctx.error(OP, {'safety': 'loud'}, 'invalid_argument')
