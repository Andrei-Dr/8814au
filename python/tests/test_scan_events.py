# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The scan multicast subscription of the live transport (_nl80211.ScanEvents) over a local socket pair: the group
is joined when the subscription opens (before the op sends the trigger), and only the interface's own end event
after its own TRIGGER_SCAN event ends the wait, which never outlasts the deadline."""
import socket
import struct
import time

from rtl8814au import _nl80211
from rtl8814au.manifest import load

C = _nl80211.Codec(load())
FAMILY = 0x1c   # nl80211's generic netlink family id (the kernel assigns it at boot)
GROUP = 5       # the id of nl80211's "scan" multicast group (assigned at boot too)


def event(cmd, ifindex, family=FAMILY):
    raw = C.encode(cmd, {'NL80211_ATTR_IFINDEX': ifindex})
    return raw[:4] + struct.pack('=H', family) + raw[6:]


class Sock(object):
    """One end of a local socket pair standing in for the AF_NETLINK socket; bind and setsockopt are recorded."""

    def __init__(self):
        self.mine, self.peer = socket.socketpair()
        self.log = []

    def bind(self, addr):
        self.log.append(('bind', addr))

    def setsockopt(self, *a):
        self.log.append(('setsockopt',) + a)

    def fileno(self):
        return self.mine.fileno()

    def recv(self, n):
        return self.mine.recv(n)

    def close(self):
        self.log.append(('close',))
        self.mine.close()
        self.peer.close()


def subscribe(sock, ifindex=7):
    return _nl80211.ScanEvents(C, FAMILY, GROUP, ifindex, sock=sock)


def test_the_group_is_joined_when_the_subscription_opens():
    s = Sock()
    sub = subscribe(s)
    assert s.log == [('bind', (0, 0)), ('setsockopt', _nl80211.SOL_NETLINK, _nl80211.NETLINK_ADD_MEMBERSHIP, GROUP)]
    sub.close()
    assert s.log[-1] == ('close',)


def test_the_interfaces_end_event_after_its_trigger_event_ends_the_wait():
    s = Sock()
    sub = subscribe(s)
    # a scan that ended before ours started, another interface's, another family's: none of them ours
    s.peer.send(event('NL80211_CMD_NEW_SCAN_RESULTS', 7) + event('NL80211_CMD_TRIGGER_SCAN', 8)
                + event('NL80211_CMD_NEW_SCAN_RESULTS', 8) + event('NL80211_CMD_TRIGGER_SCAN', 7, family=0x10))
    s.peer.send(event('NL80211_CMD_TRIGGER_SCAN', 7))
    s.peer.send(event('NL80211_CMD_NEW_SCAN_RESULTS', 7))
    assert sub.wait(time.monotonic() + 5) == 'done'
    sub.close()


def test_an_aborted_scan_ends_the_wait():
    s = Sock()
    sub = subscribe(s)
    s.peer.send(event('NL80211_CMD_TRIGGER_SCAN', 7) + event('NL80211_CMD_SCAN_ABORTED', 7))
    assert sub.wait(time.monotonic() + 5) == 'aborted'
    sub.close()


def test_the_wait_ends_at_the_deadline_without_an_end_event():
    s = Sock()
    sub = subscribe(s)
    s.peer.send(event('NL80211_CMD_TRIGGER_SCAN', 7))
    t0 = time.monotonic()
    assert sub.wait(t0 + 0.2) is None
    assert time.monotonic() - t0 < 2
    assert sub.wait(time.monotonic() - 1) is None  # a deadline already past waits not at all
    sub.close()


def test_messages_splits_a_datagram_and_stops_at_a_short_tail():
    a, b = event('NL80211_CMD_TRIGGER_SCAN', 7), event('NL80211_CMD_SCAN_ABORTED', 7)
    assert list(_nl80211.messages(a + b)) == [a, b]
    assert list(_nl80211.messages(a + b'\x00' * 8)) == [a]
