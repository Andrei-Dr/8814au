# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""iface.set_mac: an interface's MAC address, set over rtnetlink as `ip link set IF address MAC` sets it.

The adapter's own interface takes it only while down and idle: rtw_net_set_mac_address
(os_dep/linux/os_intfs.c) answers -1 (EPERM) while the netdev is up, while linked, linking or scanning, and for an
address that is all zero, broadcast or a group address; otherwise it sets the adapter's address, the netdev's and
the chip's MAC register. The monitor vif's address is its netdev's alone (eth_mac_addr): EBUSY while it is up,
EADDRNOTAVAIL for an address that is no valid unicast one. The op refuses what it can see first, so nothing is
sent: an up interface and an address the driver refuses.
"""
import errno

from .errors import Rtl8814auError
from .ops import GUARDED, Result, allow_spellings, op
from .transport import TransportError

FIX = 'link.set_state'


def _refused(mac):
    """Why the driver refuses MAC (rtw_check_invalid_mac_address, core/rtw_ieee80211.c, as eth_mac_addr's
    is_valid_ether_addr), or None."""
    octets = [int(x, 16) for x in mac.split(':')]
    if not any(octets):
        return 'the all-zero address'
    if octets[0] & 1:
        return 'a group (multicast or broadcast) address: the low bit of its first octet is set'
    return None


@op('iface.set_mac')
def iface_set_mac(ctx, ifname, mac):
    mac = mac.lower()
    why = _refused(mac)
    if why is not None:
        raise Rtl8814auError('invalid_argument', '%s is %s, which the driver refuses; nothing was sent' % (mac, why),
                             hint='give a unicast address (the low bit of the first octet clear); a locally '
                             'administered one sets the next bit, as 02:00:00:00:00:01 does')
    live = ctx.live
    i = live.iface(ifname)
    now = live.refresh_iface(ifname) or i
    before = now['mac']
    result = {'ifname': ifname, 'mac': mac}
    if before == mac:
        return Result(result, changed=False, previous={'mac': before})
    if (ctx.transport.link(ifname) or {}).get('up'):
        fix = ctx.manifest.methods[FIX]
        guard = (', which is %s: allow it (%s)' % (fix['x-safety'], allow_spellings(fix['x-safety']))
                 if fix['x-safety'] in GUARDED else '')
        raise Rtl8814auError('wrong_state', '%s is up, and the driver takes a new address only while it is down; '
                             'nothing was sent' % ifname,
                             hint='take it down first with %s {"ifname": "%s", "up": false}%s, and up again after'
                             % (FIX, ifname, guard))
    try:
        ctx.write('rtnetlink', {'msg': 'RTM_NEWLINK', 'ifindex': i['ifindex'], 'address': mac},
                  lambda: ctx.transport.set_address(i['ifindex'], mac))
    except TransportError as e:
        if e.errno == errno.EPERM:
            e.hint = ('the driver refused the address while %s is down: it takes none while the interface is linked '
                      'to a network, joining one or scanning (its log says which); iface.info shows the address in '
                      'force' % ifname)
        raise
    if ctx.dry_run:
        return Result(result, changed=True, previous={'mac': before})
    try:
        after = (live.refresh_iface(ifname) or {}).get('mac')
    except (Rtl8814auError, TransportError) as e:
        return Result(result, changed=True, previous={'mac': before},
                      warnings=['the address could not be read back after the request (%s); iface.info shows it'
                                % e.message])
    result['mac'] = after
    warnings = [] if after == mac else ['the interface reports %s after the request for %s' % (after, mac)]
    return Result(result, changed=after != before, previous={'mac': before}, warnings=warnings)
