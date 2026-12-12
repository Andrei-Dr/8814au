# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The rtnetlink link subscription (_rtnl.LinkEvents) on a local socket pair, its parser (link_event) on the
golden RTM_NEWLINK bytes of the events.watch brief, and the fake's subscription."""
import socket
import sys
import time

sys.path.insert(0, __file__.rsplit('/', 1)[0])
import fake  # noqa: E402
from rtl8814au import _rtnl  # noqa: E402
from test_nl80211_events import Sock  # noqa: E402

# RTM_NEWLINK of index 5, flags 0x1003 (up) and 0x1002 (down), change 0x1 (the brief's U and W, by hand)
U = bytes.fromhex('2000000010000000000000000000000000000100050000000310000001000000')
W = bytes.fromhex('2000000010000000000000000000000000000100050000000210000001000000')


def test_the_subscription_binds_to_the_link_group_of_netlink_route():
    s = Sock()
    sub = _rtnl.LinkEvents(sock=s)
    assert s.log == [('bind', (0, _rtnl.RTMGRP_LINK))] and _rtnl.RTMGRP_LINK == 1
    sub.close()
    assert s.log[-1] == ('close',)


def test_a_datagram_answers_its_messages_and_an_enobufs_is_one_overrun():
    s = Sock(fail_enobufs=1)
    sub = _rtnl.LinkEvents(sock=s)
    s.peer.send(W + U)
    assert sub.next(sub.clock() + 5 * 10 ** 9) == 'overrun'
    assert sub.next(sub.clock() + 5 * 10 ** 9) == [W, U]
    t0 = sub.clock()
    assert sub.next(t0 + 100 * 10 ** 6) is None
    sub.close()


def test_the_subscription_reads_the_clock_it_was_given():
    ticks = iter(range(10 ** 9, 10 ** 12, 10 ** 9))
    sub = _rtnl.LinkEvents(sock=Sock(), clock=lambda: next(ticks))
    assert sub.clock() == 10 ** 9 and sub.next(0) is None
    sub.close()


def test_link_event_reads_the_index_and_iff_up():
    assert _rtnl.link_event(U) == {'ifindex': 5, 'up': True}
    assert _rtnl.link_event(W) == {'ifindex': 5, 'up': False}
    nine = U[:20] + (9).to_bytes(4, 'little') + U[24:]
    assert _rtnl.link_event(nine) == {'ifindex': 9, 'up': True}


def test_a_short_body_or_another_message_type_is_no_link_event():
    short = (31).to_bytes(4, 'little') + U[4:31]
    assert len(short) == 31 and _rtnl.link_event(short) is None
    dellink = U[:4] + (17).to_bytes(2, 'little') + U[6:]
    assert _rtnl.link_event(dellink) is None


def test_the_fake_link_subscription_answers_its_script():
    w = fake.with_link_events(fake.world(), [(0, W), (5, 'overrun'), (10, U)])
    t = fake.FakeTransport(w)
    sub = t.link_events()
    assert ('rtnetlink', 'RTMGRP_LINK multicast group') in t.calls and 'events_watch' in t.modeled
    far = sub.clock() + 10 ** 9
    assert sub.next(far) == [W] and sub.next(far) == 'overrun' and sub.next(far) == [U] and sub.next(far) is None
    sub.close()
    assert sub.closed


def test_the_linux_transport_opens_a_netlink_route_socket(monkeypatch):
    from rtl8814au import transport_linux
    monkeypatch.setattr(transport_linux, 'LINUX', True)
    made = []
    monkeypatch.setattr(_rtnl, 'LinkEvents', lambda clock=time.monotonic_ns: made.append(clock) or 'sub')
    assert transport_linux.LinuxTransport().link_events() == 'sub' and made == [time.monotonic_ns]


# REG_CHANGE, initiator 1 (USER), type 0 (COUNTRY), alpha2 "US", no WIPHY (the brief's R, by hand)
R = bytes.fromhex('2c0000001c000000000000000000000024010000050030000100000005003100000000000700210055530000')


def test_the_map_types_the_regulatory_initiator_and_type():
    from rtl8814au import _nl80211
    from rtl8814au.manifest import load
    msg = _nl80211.event_of(_nl80211.Codec(load()), 0x1c, R)
    assert msg['cmd'] == 'NL80211_CMD_REG_CHANGE'
    assert msg['attrs'] == {'NL80211_ATTR_REG_INITIATOR': 1, 'NL80211_ATTR_REG_TYPE': 0,
                            'NL80211_ATTR_REG_ALPHA2': 'US'}


def test_a_socket_pair_stands_in_for_netlink():
    assert isinstance(Sock().mine, socket.socket)
