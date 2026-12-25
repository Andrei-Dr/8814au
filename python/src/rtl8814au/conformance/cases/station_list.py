# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""station.list: a station has at most its AP, the monitor vif has none, a peer's counts never go backwards,
and an unset value is null, never 0 standing in for it."""
from ..kernel import other_phys, net_iface, our_ifaces
from ._setup import VIF

OP = 'station.list'
COUNTS = ('rx_packets', 'tx_packets', 'rx_bytes', 'tx_bytes', 'tx_retries', 'tx_failed', 'connected_s')


def case_a_station_lists_at_most_its_ap(ctx):
    ifname = ctx.need_iface()
    r = ctx.result(OP, {'ifname': ifname})
    ctx.only_when(ctx.result('iface.info', {'ifname': ifname})['iftype'] == 'station', '%s is no station' % ifname)
    ctx.expect(len(r['stations']) <= 1, 'a station lists %d peers' % len(r['stations']))


def case_a_linked_station_reports_its_aps_beacon_parameters(ctx):
    ifname = ctx.need_iface()
    ctx.only_when(ctx.result('iface.info', {'ifname': ifname})['iftype'] == 'station', '%s is no station' % ifname)
    r = ctx.result(OP, {'ifname': ifname})
    ctx.only_when(r['stations'], '%s has no link (join an AP)' % ifname)
    b = r['stations'][0]['bss_param']
    ctx.expect(b is not None, 'a linked station reports no beacon parameters of its AP')
    if b is not None:
        ctx.expect(b['dtim_period'] and b['beacon_interval_tu'],
                   'DTIM period %r, beacon interval %r: a 0 stands in for a value not known'
                   % (b['dtim_period'], b['beacon_interval_tu']))


def case_counts_do_not_go_backwards(ctx):
    ifname = ctx.need_iface()
    a = dict((s['mac'], s) for s in ctx.result(OP, {'ifname': ifname})['stations'])
    ctx.only_when(a, '%s has no station (join an AP or start one with a client)' % ifname)
    b = dict((s['mac'], s) for s in ctx.result(OP, {'ifname': ifname})['stations'])
    back = sorted('%s %s' % (m, k) for m in set(a) & set(b) for k in COUNTS
                  if a[m][k] is not None and b[m][k] is not None and b[m][k] < a[m][k])
    ctx.expect(not back, 'went backwards: %s' % back)


def case_the_monitor_vif_has_no_stations(ctx):
    ifname = ctx.need_iface()
    me = our_ifaces(ctx)
    vifs = [n for n, i in me.items() if i['phy'] == me[ifname]['phy'] and n != ifname]
    if not vifs:
        ctx.need_admin()
        ctx.defer(lambda: ctx.ok('iface.del', {'ifname': VIF}))
        ctx.ok('iface.add_monitor', {'adapter': me[ifname]['phy'], 'name': VIF})
        vifs = [VIF]
    r = ctx.result(OP, {'ifname': vifs[0]})
    ctx.expect(r['stations'] == [], 'the vif %s lists %d stations' % (vifs[0], len(r['stations'])))


def case_missing_interface(ctx):
    ctx.error(OP, {'ifname': 'nosuchif99'}, 'not_found')


def case_other_driver_interface(ctx):
    others = set(other_phys(ctx))
    names = [n for n in ctx.listdir('sys/class/net') if (net_iface(ctx, n) or {}).get('phy') in others]
    ctx.only_when(names, 'no interface of another driver on this machine')
    ctx.error(OP, {'ifname': names[0]}, 'not_our_driver')
