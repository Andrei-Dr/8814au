# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""station.link: what `iw dev IF link` prints, read from nl80211 alone as iw reads it. cfg80211 puts a status
(authenticated, associated, ibss_joined) only on the GET_SCAN entry of the BSS the interface is linked to; that
entry gives the BSSID, the SSID, the frequency and the beacon interval, and GET_STATION of that BSSID (the doit:
the driver registers its station dump only with CONFIG_AP_MODE, get_station in every build) gives the AP's
signal, rates and counts. No entry with a status is not linked: a normal answer, never an error. No
wpa_supplicant is needed (sta.status reads its control socket)."""
import errno

from .op_scan import bss
from .op_station import _station
from .ops import op
from .transport import TransportError


def linked_bss(ctx, ifindex):
    """The Bss (op_scan.bss) of the GET_SCAN entry of IFINDEX that carries a status, or None: the BSS cfg80211
    holds as this interface's link."""
    msgs = ctx.transport.nl80211('NL80211_CMD_GET_SCAN', {'NL80211_ATTR_IFINDEX': ifindex}, dump=True)
    for x in msgs:
        b = x['attrs'].get('NL80211_ATTR_BSS') or {}
        if x['attrs'].get('NL80211_ATTR_IFINDEX', ifindex) == ifindex and b.get('NL80211_BSS_STATUS') is not None:
            return bss(ctx.manifest, b, None, ctx.warnings)
    return None


@op('station.link')
def station_link(ctx, ifname):
    i = ctx.live.iface(ifname)
    b = linked_bss(ctx, i['ifindex'])
    if b is None:
        return {'ifname': ifname, 'connected': False, 'status': None, 'bssid': None, 'ssid': None,
                'freq_mhz': None, 'beacon_interval_tu': None, 'station': None}
    try:
        msgs = ctx.transport.nl80211('NL80211_CMD_GET_STATION', {'NL80211_ATTR_IFINDEX': i['ifindex'],
                                                                 'NL80211_ATTR_MAC': b['bssid']})
    except TransportError as e:
        if e.errno != errno.ENOENT:
            raise
        msgs = []
    sta = next((_station(ctx.manifest, x['attrs']) for x in msgs), None)
    if sta is None:
        ctx.warnings.append('%s has no station entry for its linked BSS %s: the link went down between the two reads, '
                            'or the driver keeps no entry for it; station is null' % (ifname, b['bssid']))
    return {'ifname': ifname, 'connected': True, 'status': b['status'], 'bssid': b['bssid'], 'ssid': b['ssid'],
            'freq_mhz': b['freq_mhz'], 'beacon_interval_tu': b['beacon_interval_tu'], 'station': sta}
