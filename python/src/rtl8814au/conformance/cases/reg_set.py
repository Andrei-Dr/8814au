# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""reg.set: a hint is in force after the call, a repeat is sent again and changes nothing, and the domain found is
put back and read back; bad, unconsented and unprivileged requests are refused.

reg.set is system-wide (every adapter of the machine) and persistent until the next hint, so the round trip
runs only from a domain a user hint can restore: a country or 00. From 98 (an intersection) or 99 (a driver's
own domain) it does not run, because no hint puts those back. No country is typed here: from a country the round
trip goes to 00 (the world) and back; from 00 it goes to the country the module was loaded with (its
rtw_country_code parameter) and back, and does not run when the module names none.

A domain change reaches every adapter of the machine, the one that carries the machine's own network too, so the
round trip runs only when the run is told it may change the domain (the runner's --change-regulatory-domain, for a
machine whose network does not depend on it); without it only the repeat of the domain in force runs, which changes
nothing."""
from ..kernel import SYS_MOD

OP = 'reg.set'
ALLOW = ('persistent',)
WORLD = '00'


def _global(ctx):
    return ctx.result('reg.get')['global']['alpha2']


def _country(a2):
    return isinstance(a2, str) and len(a2) == 2 and a2.isalpha() and a2.isupper()


def _target(ctx, before):
    """Where the round trip goes from BEFORE, or n/a."""
    ctx.only_when(before == WORLD or _country(before),
                  'the global domain is %s, which no user hint restores' % before)
    if before != WORLD:
        return WORLD
    loaded = (ctx.read(SYS_MOD + '/parameters/rtw_country_code') or '').upper()
    ctx.only_when(_country(loaded), 'the domain is 00 and the module was loaded with no country (rtw_country_code '
                                    '%r)' % loaded)
    return loaded


def _same(ctx):
    """The domain in force, when a hint can name it (so the request itself is valid and harmless if sent)."""
    before = _global(ctx)
    ctx.only_when(before == WORLD or _country(before), 'the global domain is %s, which no hint names' % before)
    return before


def case_round_trip_and_back(ctx):
    ctx.only_when(getattr(ctx.args, 'change_regulatory_domain', False),
                  'changes the regulatory domain of every adapter of the machine: only with --change-regulatory-domain')
    ctx.need_admin()
    before = _global(ctx)
    other = _target(ctx, before)

    def restore():
        env = ctx.ok(OP, {'alpha2': before}, allow=ALLOW)
        back = _global(ctx)
        if back != before or env['result']['in_force'] is not True:
            raise AssertionError('the global domain was %s, is %s after putting it back (in_force %r)'
                                 % (before, back, env['result']['in_force']))
    ctx.defer(restore)
    env = ctx.ok(OP, {'alpha2': other}, allow=ALLOW)
    r = env['result']
    ctx.expect((r['requested'], r['in_force'], r['global']['alpha2']) == (other, True, other),
               'asked %s: requested %r in_force %r global %r' % (other, r['requested'], r['in_force'],
                                                                 r['global']['alpha2']))
    ctx.expect(env['changed'] is True and env['previous'] == {'alpha2': before},
               'changed %r previous %r, from %s' % (env['changed'], env['previous'], before))
    ctx.expect(_global(ctx) == other, 'reg.get reads %s after %s was set' % (_global(ctx), other))


def case_a_repeat_is_sent_and_changes_nothing(ctx):
    """The hint is always sent (the kernel records a user's country, which no read shows); reading back the same
    domain, the op reports changed null with a warning, never false."""
    ctx.need_admin()
    before = _same(ctx)
    env = ctx.ok(OP, {'alpha2': before}, allow=ALLOW)
    r = env['result']
    ctx.expect((r['in_force'], r['global']['alpha2'], env['changed']) == (True, before, None) and env['warnings'],
               'a repeat of %s: in_force %r global %r changed %r warnings %r'
               % (before, r['in_force'], r['global']['alpha2'], env['changed'], env['warnings']))
    ctx.expect(_global(ctx) == before, 'reg.get reads %s after a repeat of %s' % (_global(ctx), before))


def case_not_a_country_code_is_refused(ctx):
    ctx.error(OP, {'alpha2': 'u1'}, 'invalid_argument', allow=ALLOW)


def case_without_consent_is_refused(ctx):
    """x-safety persistent: without allow the call is refused and nothing is sent."""
    before = _same(ctx)
    ctx.error(OP, {'alpha2': before}, 'invalid_argument', allow=())


def case_unprivileged_is_refused(ctx):
    ctx.only_when(not ctx.cap_net_admin, 'runs without CAP_NET_ADMIN only')
    ctx.error(OP, {'alpha2': _same(ctx)}, 'permission', allow=ALLOW)
