# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Preconditions the write cases share; each one registers the cleanup that puts the adapter back."""
from ...manifest import load
from ..kernel import ARPHRD_IEEE80211_RADIOTAP, net_iface, our_ifaces

VIF = 'rtwconf0'


def fcsfail_honored(ctx):
    """Whether the SDK must accept fcsfail: its manifest reads the flag and the loaded module proves it was built
    from a manifest of the same MAJOR (rtw_api). A module without rtw_api (stock, or older than the id) cannot
    prove it, so the SDK refuses fcsfail there before sending anything."""
    m = load()
    mod = ctx.read('sys/module/8814au/parameters/rtw_api')
    return 'FCSFAIL' in m.nl80211.get('monitor_flags_read', []) and mod is not None \
        and mod.split('.')[0] == m.rtw_api.split('.')[0]


def mode(ctx, iftype):
    """Put the adapter's interface in IFTYPE with its link up; the type, link and (for a monitor) the channel
    found are restored afterwards. Returns that state (iface.info's result)."""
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
        if orig['iftype'] == 'monitor' and orig.get('freq') and orig.get('width') in (20, 40, 80, 160) \
                and ctx.result('iface.info', {'ifname': ifname}).get('freq') != orig['freq']:
            args = {'ifname': ifname, 'freq': orig['freq'], 'width': orig['width']}
            if orig.get('center_freq1'):
                args['center_freq1'] = orig['center_freq1']
            ctx.ok('iface.set_channel', args)

    ctx.defer(restore)
    if orig['iftype'] != iftype:
        if orig['up']:
            ctx.ok('link.set_state', {'ifname': ifname, 'up': False})
        ctx.ok('iface.set_type', {'ifname': ifname, 'iftype': iftype})
    ctx.ok('link.set_state', {'ifname': ifname, 'up': True})
    return orig


def monitor(ctx):
    return mode(ctx, 'monitor')


def station(ctx):
    return mode(ctx, 'station')


def alone_in_monitor(ctx):
    """Skip unless every interface of the adapter that is up is a monitor (no station or scan beside it)."""
    me = our_ifaces(ctx).get(ctx.ifname)
    others = [n for n, i in our_ifaces(ctx).items()
              if i['phy'] == (me or {}).get('phy') and i['up'] and i['type'] != ARPHRD_IEEE80211_RADIOTAP]
    ctx.require(not others, 'not alone in monitor mode: %s up beside it' % others)


def a_vif(ctx, flags=None):
    """(the adapter's interface, its phy, its monitor vif): the vif the adapter has, else VIF added now (with
    FLAGS) and deleted afterwards."""
    ifname = ctx.need_iface()
    ctx.need_admin()
    phy = net_iface(ctx, ifname)['phy']
    vifs = sorted(n for n, i in our_ifaces(ctx).items() if i['phy'] == phy and n != ifname)
    if vifs:
        return ifname, phy, vifs[0]
    ctx.defer(lambda: ctx.ok('iface.del', {'ifname': VIF}))
    ctx.ok('iface.add_monitor', dict({'adapter': phy, 'name': VIF}, **({'flags': flags} if flags else {})))
    return ifname, phy, VIF


def rtaps(ctx, frames):
    """The parsed radiotap of every frame. A frame whose header the SDK could not read (rtap null, rtap_error set)
    fails the case: the driver delivered a header the reader refuses, and leaving the frame out would hide it."""
    bad = [f.get('rtap_error') for f in frames if f.get('rtap') is None]
    ctx.expect(not bad, '%d of %d frames have no readable radiotap (first: %s)' % (len(bad), len(frames),
                                                                                  bad[0] if bad else None))
    return [f['rtap'] for f in frames]


def gauges(ctx, ifname):
    """{name: value} of the mon_fcsfail gauges on IFNAME, or Skip when the module has none."""
    r = ctx.result('counters.read', {'ifname': ifname})
    g = dict((c['name'], c['value']) for c in r['counters'] if c['name'] in ('mon_fcsfail_if', 'mon_fcsfail_vif'))
    ctx.require(len(g) == 2, 'the module has no mon_fcsfail gauges')
    return g
