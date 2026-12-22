# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""station.link: the link is the scan entry that carries a status, its station is the AP's own entry, the
monitor vif is not connected, and not connected is an answer, not an error."""
from ..kernel import other_phys, net_iface, our_ifaces
from ._setup import VIF

OP = 'station.link'
NOT_LINKED = ('status', 'bssid', 'ssid', 'freq_mhz', 'beacon_interval_tu', 'station')


def case_the_link_is_the_scan_entry_with_a_status(ctx):
    ifname = ctx.need_iface()
    r = ctx.result(OP, {'ifname': ifname})
    linked = [b for b in ctx.result('scan.results', {'ifname': ifname})['bsses'] if b['status'] is not None]
    ctx.expect(r['connected'] == bool(linked), 'connected %s, scan entries with a status: %d'
               % (r['connected'], len(linked)))
    if not linked:
        ctx.expect(all(r[k] is None for k in NOT_LINKED), 'not connected, yet %s'
                   % dict((k, r[k]) for k in NOT_LINKED if r[k] is not None))
        return
    b = linked[0]
    got = dict((k, r[k]) for k in ('status', 'bssid', 'ssid', 'freq_mhz'))
    want = dict((k, b[k]) for k in ('status', 'bssid', 'ssid', 'freq_mhz'))
    ctx.expect(got == want, 'the link %s is not its scan entry %s' % (got, want))


def case_the_station_is_the_aps_entry(ctx):
    ifname = ctx.need_iface()
    r = ctx.result(OP, {'ifname': ifname})
    ctx.only_when(r['connected'] and r['station'] is not None, '%s is linked to no AP (join one)' % ifname)
    ctx.expect(r['station']['mac'] == r['bssid'], 'the station entry is %s, the BSSID %s'
               % (r['station']['mac'], r['bssid']))
    ctx.expect(r['station']['signal_dbm'] is not None, 'the AP\'s entry carries no signal')


def case_the_monitor_vif_is_not_connected(ctx):
    ifname = ctx.need_iface()
    me = our_ifaces(ctx)
    vifs = [n for n, i in me.items() if i['phy'] == me[ifname]['phy'] and n != ifname]
    if not vifs:
        ctx.need_admin()
        ctx.defer(lambda: ctx.ok('iface.del', {'ifname': VIF}))
        ctx.ok('iface.add_monitor', {'adapter': me[ifname]['phy'], 'name': VIF})
        vifs = [VIF]
    r = ctx.result(OP, {'ifname': vifs[0]})
    ctx.expect(r['connected'] is False and r['station'] is None, 'the vif %s reads connected' % vifs[0])


def case_missing_interface(ctx):
    ctx.error(OP, {'ifname': 'nosuchif99'}, 'not_found')


def case_other_driver_interface(ctx):
    others = set(other_phys(ctx))
    names = [n for n in ctx.listdir('sys/class/net') if (net_iface(ctx, n) or {}).get('phy') in others]
    ctx.only_when(names, 'no interface of another driver on this machine')
    ctx.error(OP, {'ifname': names[0]}, 'not_our_driver')
