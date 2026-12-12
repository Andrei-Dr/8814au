# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Transport.wait_events: which of several event subscriptions has a datagram to read before a deadline. The Linux
transport waits on the subscriptions' sockets (socket pairs stand in for netlink here); the fake answers the
subscription whose scripted entry is due first, on the clock its subscriptions share."""
import socket

import fake
from rtl8814au.transport_linux import LinuxTransport


class Sub(object):
    """What wait_events reads of a subscription: its socket and its clock."""

    def __init__(self, now):
        self.sock, self.peer = socket.socketpair()
        self.now = now

    def clock(self):
        return self.now[0]

    def close(self):
        self.sock.close()
        self.peer.close()


def test_the_linux_transport_answers_the_subscription_whose_socket_has_data():
    now = [1000]
    a, b = Sub(now), Sub(now)
    try:
        t = LinuxTransport()
        b.peer.send(b'x')
        assert t.wait_events([a, b], now[0] + 5 * 10 ** 9) is b
        a.peer.send(b'y')
        assert t.wait_events([a, b], now[0] + 5 * 10 ** 9) is a     # both ready: the first named
        assert t.wait_events([a], now[0] + 5 * 10 ** 9) is a
    finally:
        a.close()
        b.close()


def test_the_linux_transport_answers_none_when_the_deadline_passes_first():
    now = [1000]
    a, b = Sub(now), Sub(now)
    try:
        t = LinuxTransport()
        assert t.wait_events([a, b], now[0] + 20 * 10 ** 6) is None     # 20 ms with nothing sent
        b.peer.send(b'x')
        assert t.wait_events([a, b], now[0]) is None                    # a deadline already reached: no wait at all
    finally:
        a.close()
        b.close()


def subs(nl, link):
    t = fake.FakeTransport(fake.with_link_events(fake.with_events(fake.world(), nl), link))
    return t, t.nl80211_events(['mlme']), t.link_events()


def test_the_fake_answers_the_subscription_whose_entry_is_due_first():
    t, nl, link = subs([(10, b'')], [(5, b''), (20, b'')])
    far = nl.clock() + 10 ** 9
    assert t.wait_events([nl, link], far) is link
    link.next(far)
    assert t.wait_events([nl, link], far) is nl
    nl.next(far)
    assert t.wait_events([nl, link], far) is link


def test_the_fake_answers_the_first_named_of_two_entries_due_together():
    t, nl, link = subs([(5, b'')], [(5, b'')])
    assert t.wait_events([nl, link], nl.clock() + 10 ** 9) is nl
    assert t.wait_events([link, nl], nl.clock() + 10 ** 9) is link


def test_the_fake_moves_the_shared_clock_to_the_deadline_when_nothing_is_due_before_it():
    t, nl, link = subs([(50, b'')], [])
    start = nl.clock()
    assert t.wait_events([nl, link], start + 20 * 10 ** 6) is None
    assert nl.clock() == link.clock() == start + 20 * 10 ** 6
    assert t.wait_events([nl, link], start + 60 * 10 ** 6) is nl       # the entry at 50 ms is still unread
