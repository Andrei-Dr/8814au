# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""iface.set_txpower: a request below the power in force reads back where it was asked, iface.info agrees, and
the adapter goes back to automatic power with the power it had; requests the op or the kernel must refuse are
refused with the power in force unchanged.

Every power a case asks for keeps the radio's output where it is or lowers it: limited and fixed 3 and 6 dB
below the power in force, a limit above the channel's maximum (a limit caps the power and never raises it),
and, for the kernel's own refusal, the smallest power NL80211_ATTR_WIPHY_TX_POWER_LEVEL carries (a signed
32-bit mBm, far below anything a chip sets). The cleanup sets automatic and reads the power back: a run that
started from a limited or fixed power cannot be put back by the SDK (GET_INTERFACE reports the power, not the
setting), and the cleanup says so instead of passing."""
from ..kernel import SYS_MOD

OP = 'iface.set_txpower'
# the smallest value of the signed 32-bit mBm the attribute carries (include/uapi/linux/nl80211.h, s32 in
# api/nl80211.map.json): a request no TX power path can take
S32_MIN = -2 ** 31


def _rtw_api(ctx):
    return ctx.read(SYS_MOD + '/parameters/rtw_api')


def _in_force(ctx, ifname):
    return ctx.result('iface.info', {'ifname': ifname}).get('tx_power_mbm')


def _ready(ctx):
    """The adapter's interface, with CAP_NET_ADMIN and a module that has rtw_api (x-requires api)."""
    ifname = ctx.need_iface()
    ctx.need_admin()
    ctx.only_when(_rtw_api(ctx) is not None, 'the module has no rtw_api')
    return ifname


def _guarded(ctx):
    """(ifname, the power in force); registers the cleanup that puts automatic power back and checks the power is
    the one found."""
    ifname = _ready(ctx)
    before = _in_force(ctx, ifname)
    ctx.require(before is not None, 'the driver reports no power in force on %s (chip down?)' % ifname)

    def restore():
        ctx.ok(OP, {'ifname': ifname, 'mode': 'automatic'})
        back = _in_force(ctx, ifname)
        if back != before:
            raise AssertionError('automatic gives %r mBm, the run started at %r mBm (it was not on automatic power)'
                                 % (back, before))
    ctx.defer(restore)
    return ifname, before


def _check(ctx, env, ifname, mode, mbm, before):
    r = env['result']
    info = _in_force(ctx, ifname)
    ctx.expect((r['mode'], r['mbm']) == (mode, mbm), 'result mode %r mbm %r, asked %s %r'
               % (r['mode'], r['mbm'], mode, mbm))
    ctx.expect(r['tx_power_mbm'] == info, 'result %r mBm, iface.info %r mBm' % (r['tx_power_mbm'], info))
    ctx.expect(ifname in r['interfaces'] and r['scope'] in ('adapter', 'interface'),
               'interfaces %r scope %r' % (r['interfaces'], r['scope']))
    ctx.expect(env['previous'] == {'tx_power_mbm': before}, 'previous %r, in force before %r'
               % (env['previous'], before))
    ctx.expect(env['changed'] is (True if info != before else None),
               'changed %r with the power %r mBm before and %r after' % (env['changed'], before, info))
    if mode == 'fixed':
        ctx.expect(info == mbm or env['warnings'], 'fixed %d: in force %r and no warning' % (mbm, info))
    else:
        ctx.expect(info is not None and (info <= mbm or env['warnings']), 'limited %d: in force %r and no warning'
                   % (mbm, info))


def case_limited_below_the_power_in_force(ctx):
    ifname, before = _guarded(ctx)
    env = ctx.ok(OP, {'ifname': ifname, 'mode': 'limited', 'mbm': before - 300})
    _check(ctx, env, ifname, 'limited', before - 300, before)


def case_fixed_below_the_power_in_force(ctx):
    ifname, before = _guarded(ctx)
    env = ctx.ok(OP, {'ifname': ifname, 'mode': 'fixed', 'mbm': before - 600})
    _check(ctx, env, ifname, 'fixed', before - 600, before)


def case_a_limit_above_the_channel_maximum_warns(ctx):
    """The channel's maximum is the live one (reg.get, the channel iface.info reports); a limit above it is sent
    (the driver bounds it) and the result says so."""
    ifname, before = _guarded(ctx)
    freq = ctx.result('iface.info', {'ifname': ifname}).get('freq')
    ctx.require(freq, '%s is on no channel' % ifname)
    chans = [c for a in ctx.result('reg.get', {'adapter': ifname})['adapters'] for c in a['channels']
             if c['freq'] == freq]
    ctx.require(chans and chans[0]['max_tx_power_mbm'] is not None, 'no maximum power for %d MHz' % freq)
    top = chans[0]['max_tx_power_mbm']
    env = ctx.ok(OP, {'ifname': ifname, 'mode': 'limited', 'mbm': top + 100})
    _check(ctx, env, ifname, 'limited', top + 100, before)
    ctx.expect(any(str(top) in w for w in env['warnings']),
               'a limit of %d mBm above the channel maximum %d mBm: warnings %r' % (top + 100, top, env['warnings']))


def case_a_power_the_driver_cannot_take_is_the_kernels_refusal(ctx):
    ifname, before = _guarded(ctx)
    env = ctx.error(OP, {'ifname': ifname, 'mode': 'fixed', 'mbm': S32_MIN}, 'invalid_argument')
    ctx.expect(env['error'].get('errno_name') == 'EINVAL', 'the refusal is not the kernel\'s EINVAL: %r'
               % env['error'])
    ctx.expect(_in_force(ctx, ifname) == before, 'the power moved after a refused request')


def case_a_power_without_a_mode_that_takes_it_is_refused(ctx):
    ifname, before = _guarded(ctx)
    for args in ({'mode': 'fixed'}, {'mode': 'limited'}, {'mode': 'automatic', 'mbm': before - 300}):
        env = ctx.error(OP, dict(args, ifname=ifname), 'invalid_argument')
        ctx.expect(env['error'].get('errno_name') is None, '%r reached the kernel: %r' % (args, env['error']))
    ctx.expect(_in_force(ctx, ifname) == before, 'the power moved after a refused request')


def case_module_without_rtw_api_is_refused(ctx):
    ctx.only_when(_rtw_api(ctx) is None, 'the module has rtw_api')
    ctx.need_admin()
    ctx.error(OP, {'ifname': ctx.need_iface(), 'mode': 'automatic'}, 'unsupported')


def case_unprivileged_is_refused(ctx):
    ctx.only_when(not ctx.cap_net_admin, 'runs without CAP_NET_ADMIN only')
    ctx.error(OP, {'ifname': ctx.need_iface(), 'mode': 'automatic'}, 'permission')


def case_missing_interface(ctx):
    _ready(ctx)
    ctx.error(OP, {'ifname': 'nosuchif99', 'mode': 'automatic'}, 'not_found')
