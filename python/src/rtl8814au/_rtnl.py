# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Links over rtnetlink (pyroute2's IPRoute): an interface's index and up state, bringing it up or down, and
its MAC address."""
from ._nl80211 import transport_error

IFF_UP = 0x1


def link(ifname):
    """{'ifindex', 'up', 'mtu'} of IFNAME (the MTU as the kernel reports it now), or None when there is no such
    interface."""
    from pyroute2 import IPRoute
    from pyroute2.netlink.exceptions import NetlinkError
    try:
        with IPRoute(ext_ack=True) as ipr:
            idx = ipr.link_lookup(ifname=ifname)
            if not idx:
                return None
            msg = ipr.get_links(idx[0])[0]
            return {'ifindex': idx[0], 'up': bool(msg['flags'] & IFF_UP), 'mtu': msg.get_attr('IFLA_MTU')}
    except NetlinkError as e:
        raise transport_error(e)


def set_link(ifindex, up):
    from pyroute2 import IPRoute
    from pyroute2.netlink.exceptions import NetlinkError
    try:
        with IPRoute(ext_ack=True) as ipr:
            ipr.link('set', index=ifindex, state='up' if up else 'down')
    except NetlinkError as e:
        raise transport_error(e)


def set_address(ifindex, mac):
    """RTM_NEWLINK with IFLA_ADDRESS: the kernel hands it to the driver's ndo_set_mac_address."""
    from pyroute2 import IPRoute
    from pyroute2.netlink.exceptions import NetlinkError
    try:
        with IPRoute(ext_ack=True) as ipr:
            ipr.link('set', index=ifindex, address=mac)
    except NetlinkError as e:
        raise transport_error(e)
