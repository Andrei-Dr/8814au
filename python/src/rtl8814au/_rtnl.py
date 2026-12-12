# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Links over rtnetlink (pyroute2's IPRoute): an interface's index and up state, bringing it up or down, and
its MAC address; and the link multicast group (LinkEvents, a socket of its own, standard library only)."""
import errno
import select
import socket
import struct
import time

from ._nl80211 import messages, transport_error

IFF_UP = 0x1
# uAPI constants (linux/netlink.h, linux/rtnetlink.h), not adapter facts
NETLINK_ROUTE = 0
RTMGRP_LINK = 1
RTM_NEWLINK = 16
_NLMSGHDR = struct.Struct('=IHHII')
_IFINFOMSG = struct.Struct('=BxHiII')     # family, type, index, flags, change


def link_event(raw):
    """{'ifindex', 'up'} of one RTM_NEWLINK message RAW (IFF_UP of its ifinfomsg flags), or None for any other
    message type or a body shorter than an ifinfomsg."""
    if len(raw) < _NLMSGHDR.size + _IFINFOMSG.size or _NLMSGHDR.unpack_from(raw)[1] != RTM_NEWLINK:
        return None
    _family, _type, index, flags, _change = _IFINFOMSG.unpack_from(raw, _NLMSGHDR.size)
    return {'ifindex': index, 'up': bool(flags & IFF_UP)}


class LinkEvents(object):
    """rtnetlink's link group (RTMGRP_LINK) on a NETLINK_ROUTE socket of its own, joined when this opens.
    next(DEADLINE_NS) answers the whole list of the next datagram's messages, 'overrun' when recv() failed with
    ENOBUFS (an unknown number of messages lost; the next call still reads), or None when DEADLINE_NS (nanoseconds
    of the injected CLOCK) passed first; link_event decodes one message. The same contract as _nl80211.Events."""

    def __init__(self, sock=None, clock=time.monotonic_ns):
        self._clock = clock
        s = sock if sock is not None else socket.socket(socket.AF_NETLINK, socket.SOCK_RAW, NETLINK_ROUTE)
        try:
            s.bind((0, RTMGRP_LINK))
        except Exception:
            s.close()
            raise
        self.sock = s

    def clock(self):
        """Now, in nanoseconds of this subscription's clock."""
        return self._clock()

    def next(self, deadline_ns):
        while True:
            left = (deadline_ns - self._clock()) / 1e9
            if left <= 0:
                return None
            ready, _, _ = select.select([self.sock], [], [], left)
            if not ready:
                return None
            try:
                data = self.sock.recv(65536)
            except OSError as e:
                if e.errno == errno.ENOBUFS:
                    return 'overrun'
                raise
            return list(messages(data))

    def close(self):
        self.sock.close()


def link(ifname):
    """{'ifindex', 'up', 'mtu', 'max_mtu'} of IFNAME (the MTU and the device maximum as the kernel reports
    them now; max_mtu is None when the dump carries no IFLA_MAX_MTU), or None when there is no such
    interface."""
    from pyroute2 import IPRoute
    from pyroute2.netlink.exceptions import NetlinkError
    try:
        with IPRoute(ext_ack=True) as ipr:
            idx = ipr.link_lookup(ifname=ifname)
            if not idx:
                return None
            msg = ipr.get_links(idx[0])[0]
            return {'ifindex': idx[0], 'up': bool(msg['flags'] & IFF_UP), 'mtu': msg.get_attr('IFLA_MTU'),
                    'max_mtu': msg.get_attr('IFLA_MAX_MTU')}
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
