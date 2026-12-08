# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""driver.identity: the module's identity is the one in /sys/module/8814au, and the match rule follows rtw_api."""
from ...manifest import load
from ..kernel import bound_phys

OP = 'driver.identity'
MOD = 'sys/module/8814au'


def case_module_is_the_sysfs_module(ctx):
    r = ctx.result(OP)
    got = dict((k, r['module'].get(k)) for k in ('loaded', 'version', 'srcversion', 'rtw_api'))
    want = {'loaded': True, 'version': ctx.read(MOD + '/version'), 'srcversion': ctx.read(MOD + '/srcversion'),
            'rtw_api': ctx.read(MOD + '/parameters/rtw_api')}
    ctx.expect(got == want, 'module %s, sysfs %s' % (got, want))
    ctx.expect(r['kernel'] == ctx.read('proc/sys/kernel/osrelease'), 'kernel %r' % r['kernel'])


def case_match_follows_rtw_api(ctx):
    r = ctx.result(OP)
    mod = ctx.read(MOD + '/parameters/rtw_api')
    sdk = load().rtw_api
    if mod is None:
        want = ('absent',)
    elif mod == sdk:
        want = ('exact',)
    elif mod.split('.')[0] == sdk.split('.')[0]:
        want = ('same_major',)
    else:
        want = ('other_major',)
    ctx.expect(r['match'] in want, 'match %r; module rtw_api %r, SDK %r' % (r['match'], mod, sdk))


def case_adapters_are_the_bound_wiphys(ctx):
    got = sorted(a.get('phy') for a in ctx.result(OP)['adapters'])
    want = sorted(bound_phys(ctx))
    ctx.expect(got == want, 'adapters %s, sysfs binds %s' % (got, want))
