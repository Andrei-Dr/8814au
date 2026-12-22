# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Preconditions the write cases share; each one registers the cleanup that puts the adapter back."""
from ...manifest import load
from ..kernel import ARPHRD_IEEE80211_RADIOTAP, SYS_MOD, net_iface, our_ifaces

VIF = 'rtwconf0'
# IEEE Std 802.11-2020 Annex E, 5 GHz: the center channel numbers of the 80 MHz channels (a protocol table, kept
# here as the cases' own oracle for the center the SDK computes; whether the adapter offers 80 MHz is the wiphy's)
CENTERS_80 = (42, 58, 106, 122, 138, 155, 171)


def bands(ctx, ifname=None):
    """adapter.capabilities' bands for the adapter behind IFNAME, read live: {band: {freqs, disabled, widths,
    flags}} (flags: {"MHz": [flag, ...]}). Every channel a case tunes comes from here, never typed in."""
    return ctx.result('adapter.capabilities', {'adapter': ifname or ctx.need_iface()})['bands']  # an AdapterRef


def quiet(b, f):
    """FREQ of band B carries neither radar nor no_ir (tuned without a warning)."""
    return not set(b.get('flags', {}).get(str(f), [])) & {'radar', 'no_ir'}


def a_freq(ctx, band=None, avoid=()):
    """(band, MHz): the first enabled frequency (of BAND, else of any band), not in AVOID, a quiet one first; n/a
    when there is none."""
    bs = bands(ctx)
    found = [(k, f) for k, b in sorted(bs.items()) if band in (None, k) for f in b['freqs'] if f not in avoid]
    ctx.only_when(found, 'the adapter lists no enabled channel%s' % (' on %s' % band if band else ''))
    calm = [(k, f) for k, f in found if quiet(bs[k], f)]
    return (calm or found)[0]


def listen_freq(ctx, orig):
    """Where a receive case listens (at 20 MHz): the monitor's own primary channel when the interface was a monitor
    on one (the lab chose it, and its traffic; iface.info says '20_noht' for iw's default), else the first enabled
    quiet one."""
    on = set(f for b in bands(ctx).values() for f in b['freqs'])
    if orig.get('iftype') == 'monitor' and orig.get('freq') in on:
        return orig['freq']
    return a_freq(ctx)[1]


def block_80(ctx):
    """(primary MHz, center MHz) of an 80 MHz channel the adapter can tune now: 5 GHz offers 80, and its four
    channels are enabled and none is flagged no_80mhz; a quiet block first. n/a otherwise."""
    b = bands(ctx).get('5ghz')
    ctx.only_when(b and 80 in b['widths'], 'the adapter offers no 80 MHz channels on 5 GHz')
    on = set(b['freqs'])
    found = []
    for c in CENTERS_80:
        span = [5000 + 5 * (c + d) for d in (-6, -2, 2, 6)]
        if all(f in on and 'no_80mhz' not in b.get('flags', {}).get(str(f), []) for f in span):
            found.append((span[0], 5000 + 5 * c, all(quiet(b, f) for f in span)))
    ctx.only_when(found, 'no 80 MHz block of enabled channels on 5 GHz under the domain in force')
    best = [x for x in found if x[2]] or found
    return best[0][0], best[0][1]


def fcsfail_honored(ctx):
    """Whether the SDK must accept fcsfail: its manifest reads the flag and the loaded module proves it was built
    from a manifest of the same MAJOR (rtw_api). A module without rtw_api (stock, or older than the id) cannot
    prove it, so the SDK refuses fcsfail there before sending anything."""
    m = load()
    mod = ctx.read(SYS_MOD + '/parameters/rtw_api')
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
        if orig['iftype'] == 'monitor' and orig.get('freq') and orig.get('width'):
            cur = ctx.result('iface.info', {'ifname': ifname})
            # a round trip can leave the monitor on its own frequency at the width and center the way back
            # picked (a station holds no channel): the channel goes back when any of the three is not as found
            if (cur.get('freq') != orig['freq'] or cur.get('width') != orig['width']
                    or cur.get('center_freq1') != orig.get('center_freq1')):
                ctx.ok('link.set_state', {'ifname': ifname, 'up': True})  # a monitor takes a channel only while up
                # iface.set_channel takes what iface.info reports, MHz or a width word ('20_noht'), so the
                # channel comes back as it was
                args = {'ifname': ifname, 'freq': orig['freq'], 'width': orig['width']}
                if orig.get('center_freq1'):
                    args['center_freq1'] = orig['center_freq1']
                ctx.ok('iface.set_channel', args)
        ctx.ok('link.set_state', {'ifname': ifname, 'up': orig['up']})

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


def gauge_names():
    """{fcsfail_if: counter name, fcsfail_vif: ...}: the catalog's x-gauges, pinned to the driver's stat table
    by the generated facts (never typed here)."""
    return dict(load().catalog['x-gauges'])


def gauges(ctx, ifname):
    """{fcsfail_if: value, fcsfail_vif: value} of the fcsfail gauges on IFNAME (names from x-gauges), or Skip
    when the module has none."""
    names = gauge_names()
    r = ctx.result('counters.read', {'ifname': ifname})
    by = dict((c['name'], c['value']) for c in r['counters'])
    g = dict((k, by[n]) for k, n in names.items() if n in by)
    ctx.require(len(g) == len(names), 'the module has no %s gauges' % ', '.join(sorted(names.values())))
    return g
