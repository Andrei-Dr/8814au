# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""iface.set_bitrates: a mask of the band's own rates is taken and cleared, also one of VHT rates alone; a rate the
band lacks is refused with nothing sent, a forced short GI is the driver's unsupported, and the monitor vif is
refused first. The mask only limits what rate adaptation picks for frames the adapter sends anyway; nothing here
transmits."""
from ._api import has_api
from ._setup import a_vif

OP = 'iface.set_bitrates'
NEED = (1, 5)  # x-requires api >=1.5: the driver applies a mask from this API on


def _ready(ctx):
    ctx.need_admin()
    ctx.only_when(has_api(ctx, NEED), 'the module is older than rtw_api 1.5 (x-requires)')


def _bands(ctx, ifname):
    return ctx.result('adapter.capabilities', {'adapter': ifname})['bands']


def case_a_mask_is_taken_and_cleared(ctx):
    ifname = ctx.need_iface()
    _ready(ctx)
    band = sorted(_bands(ctx, ifname))[0]
    ctx.defer(lambda: ctx.ok(OP, {'ifname': ifname}))
    env = ctx.ok(OP, {'ifname': ifname, 'bands': {band: {'gi': 'lgi'}}})
    ctx.expect(env['result']['standing'] == 'requested' and env['previous'] == {'bands': None},
               'result %r previous %r' % (env['result'], env['previous']))
    clear = ctx.ok(OP, {'ifname': ifname})
    ctx.expect(clear['result']['cleared'] is True, 'a clear answered %r' % clear['result'])


def case_a_vht_only_mask_is_taken(ctx):
    """A band's mask of VHT rates alone (no legacy rate, no HT MCS) is taken: a peer it holds no rate for keeps its
    own rates, and the driver refuses only a band that names no rate at all."""
    ifname = ctx.need_iface()
    _ready(ctx)
    vht = sorted(w for w, b in _bands(ctx, ifname).items() if 80 in b['widths'])
    ctx.only_when(vht, 'no band of this adapter offers VHT (an 80 MHz width)')
    ctx.defer(lambda: ctx.ok(OP, {'ifname': ifname}))
    spec = {'legacy': [], 'ht_mcs': [], 'vht_mcs': [list(range(8))]}
    env = ctx.ok(OP, {'ifname': ifname, 'bands': {vht[0]: spec}})
    got = env['result']['bands'][vht[0]]
    ctx.expect(got['vht_mcs'] == [list(range(8))] and got['ht_mcs'] == [] and got['legacy_mbps'] == [],
               'the %s band was taken as %r' % (vht[0], got))


def case_the_refusals_are_typed(ctx):
    ifname = ctx.need_iface()
    _ready(ctx)
    band = sorted(_bands(ctx, ifname))[0]
    ctx.error(OP, {'ifname': ifname, 'bands': {band: {'ht_mcs': [76]}}}, 'invalid_argument')
    ctx.error(OP, {'ifname': ifname, 'bands': {band: {'gi': 'sgi'}}}, 'unsupported')


def case_the_monitor_vif_is_refused(ctx):
    _ready(ctx)
    ifname, _, vif = a_vif(ctx)
    env = ctx.error(OP, {'ifname': vif, 'bands': {}}, 'wrong_state')
    ctx.expect(ifname in (env['error'].get('hint') or ''), 'the hint %r names no %s'
               % (env['error'].get('hint'), ifname))


def case_an_older_module_is_refused_with_nothing_sent(ctx):
    ctx.only_when(not has_api(ctx, NEED), 'the module has rtw_api 1.5 or later')
    ctx.need_admin()
    ctx.error(OP, {'ifname': ctx.need_iface()}, 'unsupported')
