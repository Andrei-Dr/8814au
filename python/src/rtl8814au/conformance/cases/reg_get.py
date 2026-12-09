# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""reg.get: the global domain has the kernel's shape, and the adapters listed are exactly this driver's wiphys
(from sysfs, not from the SDK); each adapter's channels are the ones adapter.capabilities lists; one adapter can be
asked for alone."""
from ..kernel import MODULE, bound_phys
from ._words import expect_uapi_words

OP = 'reg.get'


def _is_code(a2):
    """A country in capitals, 00 (the world), 99 (a domain a driver built) or 98 (an intersection): the codes
    RegDomain.alpha2 documents."""
    return isinstance(a2, str) and len(a2) == 2 and (a2.isalpha() and a2.isupper() or a2 in ('00', '98', '99'))


def case_adapters_are_this_drivers_wiphys(ctx):
    r = ctx.result(OP)
    mine = sorted(i for i in bound_phys(ctx).values() if i is not None)
    got = sorted(a['wiphy'] for a in r['adapters'])
    ctx.expect(got == mine, 'reg.get lists wiphys %s; sysfs binds %s to %s' % (got, mine, MODULE))
    names = dict((idx, phy) for phy, idx in bound_phys(ctx).items())
    bad = [(a['wiphy'], a['phy']) for a in r['adapters'] if a['phy'] != names.get(a['wiphy'])]
    ctx.expect(not bad, 'phy names %s differ from sysfs %s' % (bad, names))


def case_global_domain_has_the_kernels_shape(ctx):
    g = ctx.result(OP)['global']
    ctx.expect(_is_code(g['alpha2']), 'alpha2 %r' % g['alpha2'])
    bad = [r for r in g['rules'] if not r['start_khz'] < r['end_khz']]
    ctx.expect(g['rules'] and not bad, 'rules %r' % (bad or g['rules']))


def case_each_channel_once_and_the_ones_the_adapter_lists(ctx):
    """adapter.capabilities lists the enabled channels by band; reg.get lists every channel with its flags, so its
    channels without 'disabled' are exactly those."""
    for a in ctx.result(OP)['adapters']:
        f = [c['freq'] for c in a['channels']]
        ctx.expect(f and len(f) == len(set(f)), 'wiphy %s channels %s' % (a['wiphy'], f))
        on = sorted(c['freq'] for c in a['channels'] if 'disabled' not in c['flags'])
        caps = ctx.result('adapter.capabilities', {'adapter': a['phy']})['bands']
        listed = sorted(x for b in caps.values() for x in b['freqs'])
        ctx.expect(on == listed, 'wiphy %s: reg.get enables %s, adapter.capabilities lists %s'
                   % (a['wiphy'], on, listed))


def case_one_adapter(ctx):
    phys = bound_phys(ctx)
    ctx.require(phys, 'no wiphy bound to %s' % MODULE)
    phy, idx = sorted(phys.items())[0]
    r = ctx.result(OP, {'adapter': phy})
    ctx.expect([a['wiphy'] for a in r['adapters']] == [idx], 'adapter %s gave %s' % (phy, r['adapters']))


def case_missing_adapter(ctx):
    ctx.error(OP, {'adapter': 'phy999'}, 'not_found')


def case_dfs_region_and_state_are_uapi_words(ctx):
    """Each DFS region and channel DFS state is a word of its uAPI enum, or unknown:<N> (a newer kernel's value)
    that a warning names."""
    expect_uapi_words(ctx, OP, ctx.ok(OP))
