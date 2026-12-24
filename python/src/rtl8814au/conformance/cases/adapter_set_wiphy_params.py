# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""adapter.set_wiphy_params: retry limits and an RTS threshold set read back and the values found are put back;
the driver's refusals (a retry limit past its range, a fragmentation threshold under its maximum, a coverage class)
arrive typed and change nothing. A retry limit set stays in force until the module reloads (the driver has no way
back to its own default), so the case puts back the values it found. Nothing here transmits."""
from ._api import has_api

OP = 'adapter.set_wiphy_params'
READ = 'adapter.wiphy_params'
KEYS = ('retry_short', 'retry_long', 'rts_threshold', 'frag_threshold', 'coverage_class')
NEED = (1, 5)  # x-requires api >=1.5: the driver applies what it takes from this API on


def _found(ctx, ifname):
    r = ctx.result(READ, {'adapter': ifname})
    return r, dict((k, r[k]) for k in KEYS)


def case_set_reads_back_and_is_put_back(ctx):
    ifname = ctx.need_iface()
    ctx.need_admin()
    ctx.only_when(has_api(ctx, NEED), 'the module is older than rtw_api 1.5 (x-requires)')
    r, before = _found(ctx, ifname)
    ctx.require(before['retry_short'] is not None and before['retry_long'] is not None,
                'the kernel reports no retry limits for %s' % ifname)
    back = {'adapter': ifname, 'retry_short': before['retry_short'], 'retry_long': before['retry_long'],
            'rts_threshold': 'off' if before['rts_threshold'] is None else before['rts_threshold']}
    ctx.defer(lambda: ctx.ok(OP, back))
    short = 20 if before['retry_short'] != 20 else 21
    env = ctx.ok(OP, {'adapter': ifname, 'retry_short': short, 'retry_long': short, 'rts_threshold': 500})
    got = env['result']
    ctx.expect((got['retry_short'], got['retry_long'], got['rts_threshold']) == (short, short, 500),
               'asked %d/%d and RTS 500, read back %r' % (short, short, got))
    ctx.expect(env['changed'] is True and env['previous'] == before,
               'changed %r previous %r, the values before %r' % (env['changed'], env['previous'], before))
    again = ctx.ok(OP, {'adapter': ifname, 'retry_short': short, 'retry_long': short, 'rts_threshold': 500})
    ctx.expect(again['changed'] is False, 'the same request again: changed %r' % again['changed'])


def case_the_drivers_refusals_are_typed_and_change_nothing(ctx):
    ifname = ctx.need_iface()
    ctx.need_admin()
    ctx.only_when(has_api(ctx, NEED), 'the module is older than rtw_api 1.5 (x-requires)')
    _, before = _found(ctx, ifname)
    for args, code in (({'retry_short': 64}, 'invalid_argument'), ({'rts_threshold': 70000}, 'invalid_argument'),
                       ({'frag_threshold': 1000}, 'unsupported'), ({'coverage_class': 1}, 'unsupported')):
        ctx.error(OP, dict({'adapter': ifname}, **args), code)
        _, now = _found(ctx, ifname)
        ctx.expect(now == before, 'refused %r, yet the values moved: %r -> %r' % (args, before, now))


def case_an_older_module_is_refused_with_nothing_sent(ctx):
    ctx.only_when(not has_api(ctx, NEED), 'the module has rtw_api 1.5 or later')
    ctx.need_admin()
    ctx.error(OP, {'adapter': ctx.need_iface(), 'retry_short': 20}, 'unsupported')
