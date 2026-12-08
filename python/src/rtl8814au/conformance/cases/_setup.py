# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Preconditions the write cases share; each one registers the cleanup that puts the adapter back."""
from ...manifest import load
from ..kernel import ARPHRD_IEEE80211_RADIOTAP, our_ifaces

VIF = 'rtwconf0'


def fcsfail_honored(ctx):
    """Whether the SDK must accept fcsfail: its manifest reads the flag and the loaded module proves it was built
    from a manifest of the same MAJOR (rtw_api). A module without rtw_api (stock, or older than the id) cannot
    prove it, so the SDK refuses fcsfail there before sending anything."""
    m = load()
    mod = ctx.read('sys/module/8814au/parameters/rtw_api')
    return 'FCSFAIL' in m.nl80211.get('monitor_flags_read', []) and mod is not None \
        and mod.split('.')[0] == m.rtw_api.split('.')[0]


def monitor(ctx):
    """Put the adapter's interface in monitor mode with its link up; the state found is restored afterwards.

    Returns that state (iface.info's result)."""
    ifname = ctx.need_iface()
    ctx.need_admin()
    orig = ctx.result('iface.info', {'ifname': ifname})

    def restore():
        cur = ctx.result('iface.info', {'ifname': ifname})
        if cur['iftype'] != orig['iftype']:
            if cur['up']:
                ctx.ok('link.set_state', {'ifname': ifname, 'up': False})
            ctx.ok('iface.set_type', {'ifname': ifname, 'iftype': orig['iftype']})
        ctx.ok('link.set_state', {'ifname': ifname, 'up': orig['up']})

    ctx.defer(restore)
    if orig['iftype'] != 'monitor':
        if orig['up']:
            ctx.ok('link.set_state', {'ifname': ifname, 'up': False})
        ctx.ok('iface.set_type', {'ifname': ifname, 'iftype': 'monitor'})
    ctx.ok('link.set_state', {'ifname': ifname, 'up': True})
    return orig


def alone_in_monitor(ctx):
    """Skip unless every interface of the adapter that is up is a monitor (no station or scan beside it)."""
    me = our_ifaces(ctx).get(ctx.ifname)
    others = [n for n, i in our_ifaces(ctx).items()
              if i['phy'] == (me or {}).get('phy') and i['up'] and i['type'] != ARPHRD_IEEE80211_RADIOTAP]
    ctx.require(not others, 'not alone in monitor mode: %s up beside it' % others)


def gauges(ctx, ifname):
    """{name: value} of the mon_fcsfail gauges on IFNAME, or Skip when the module has none."""
    r = ctx.result('counters.read', {'ifname': ifname})
    g = dict((c['name'], c['value']) for c in r['counters'] if c['name'] in ('mon_fcsfail_if', 'mon_fcsfail_vif'))
    ctx.require(len(g) == 2, 'the module has no mon_fcsfail gauges')
    return g
