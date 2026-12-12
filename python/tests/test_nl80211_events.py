# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The nl80211 multicast subscription of the live transport (_nl80211.Events) over a local socket pair: every
named group is joined when the subscription opens, a datagram is answered as its whole list of messages, an
ENOBUFS is reported as one overrun and the next datagram still arrives, and a group this kernel's nl80211 does
not have is unsupported before anything is sent."""
import errno
import socket
import struct
import time

import pytest

from rtl8814au import _nl80211
from rtl8814au.errors import Rtl8814auError
from rtl8814au.manifest import load

C = _nl80211.Codec(load())
FAMILY = 0x1c   # nl80211's generic netlink family id (the kernel assigns it at boot)
GROUPS = {'config': 1, 'mlme': 2, 'regulatory': 4}   # group ids, assigned at boot too

# the two raw messages of the op test table, spelled as bytes by hand (test_nl80211_codec.py decodes them)
D = bytes.fromhex('280000001c0000000000000000000000300100000800010000000000080003000500000004004700')
MSG_CONNECT = bytes.fromhex(
    '440000001c00000000000000000000002e010000080001000000000008000300050000000a000600'
    '02000000000100000600480001000000040041000800f80001000000')


def raw(cmd, attrs=b'', family=FAMILY):
    """One message of command number CMD with attribute bytes ATTRS in genl family FAMILY, headers by hand."""
    body = struct.pack('=BBxx', cmd, 1) + attrs
    return struct.pack('=IHHII', 16 + len(body), family, 0, 0, 0) + body


class Sock(object):
    """One end of a local socket pair standing in for the AF_NETLINK socket; bind and setsockopt are recorded.
    fail_enobufs makes the next that many recv() calls fail with ENOBUFS first."""

    def __init__(self, fail_enobufs=0):
        self.mine, self.peer = socket.socketpair()
        self.log = []
        self.fail_enobufs = fail_enobufs

    def bind(self, addr):
        self.log.append(('bind', addr))

    def setsockopt(self, *a):
        self.log.append(('setsockopt',) + a)

    def fileno(self):
        return self.mine.fileno()

    def recv(self, n):
        if self.fail_enobufs:
            self.fail_enobufs -= 1
            raise OSError(errno.ENOBUFS, 'No buffer space available')
        return self.mine.recv(n)

    def close(self):
        self.log.append(('close',))
        self.mine.close()
        self.peer.close()


def subscribe(sock, groups=('mlme',), mcast=GROUPS, clock=time.monotonic_ns):
    return _nl80211.Events(C, FAMILY, list(groups), mcast, sock=sock, clock=clock)


def test_every_named_group_is_joined_when_the_subscription_opens():
    s = Sock()
    sub = subscribe(s, groups=('mlme', 'config'))
    assert s.log == [('bind', (0, 0)),
                     ('setsockopt', _nl80211.SOL_NETLINK, _nl80211.NETLINK_ADD_MEMBERSHIP, GROUPS['mlme']),
                     ('setsockopt', _nl80211.SOL_NETLINK, _nl80211.NETLINK_ADD_MEMBERSHIP, GROUPS['config'])]
    sub.close()
    assert s.log[-1] == ('close',)


def test_a_group_this_nl80211_does_not_have_is_unsupported():
    s = Sock()
    with pytest.raises(Rtl8814auError) as e:
        subscribe(s, groups=('mlme', 'novelty'))
    assert e.value.code == 'unsupported'
    assert 'novelty' in e.value.message and 'mlme' in e.value.message
    assert s.log == []           # nothing was opened or joined


def test_a_datagram_of_two_messages_is_answered_as_both_in_order():
    s = Sock()
    sub = subscribe(s)
    s.peer.send(D + MSG_CONNECT)
    assert sub.next(sub.clock() + 5 * 10 ** 9) == [D, MSG_CONNECT]
    sub.close()


def test_a_message_whose_length_runs_past_the_end_is_dropped():
    s = Sock()
    sub = subscribe(s)
    s.peer.send(D + MSG_CONNECT[:-4])
    assert sub.next(sub.clock() + 5 * 10 ** 9) == [D]
    sub.close()


def test_a_datagram_with_no_whole_message_is_answered_as_the_empty_list():
    s = Sock()
    sub = subscribe(s)
    s.peer.send(b'\x00' * 8)
    assert sub.next(sub.clock() + 5 * 10 ** 9) == []
    sub.close()


def test_the_wait_ends_at_the_deadline():
    s = Sock()
    sub = subscribe(s)
    t0 = sub.clock()
    assert sub.next(t0 + 200 * 10 ** 6) is None
    assert (sub.clock() - t0) / 10 ** 6 < 2000
    assert sub.next(sub.clock() - 1) is None    # a deadline already past waits not at all
    sub.close()


def test_an_enobufs_is_one_overrun_and_the_next_datagram_still_arrives():
    s = Sock(fail_enobufs=1)
    sub = subscribe(s)
    s.peer.send(D)
    assert sub.next(sub.clock() + 5 * 10 ** 9) == 'overrun'
    assert sub.next(sub.clock() + 5 * 10 ** 9) == [D]
    sub.close()


def test_the_subscription_reads_the_clock_it_was_given():
    seen = []

    def clock():
        seen.append(1)
        return 1234
    s = Sock()
    sub = subscribe(s, clock=clock)
    assert sub.clock() == 1234 and seen
    assert sub.next(1234) is None               # the deadline is already now: nothing is waited, nothing is read
    sub.close()


def event_of(raw_msg, family=FAMILY):
    return _nl80211.event_of(C, family, raw_msg)


def test_a_message_of_another_family_is_not_ours():
    other = D[:4] + struct.pack('=H', 0x10) + D[6:]
    assert event_of(other) is None
    assert event_of(D)['cmd'] == 'NL80211_CMD_DISCONNECT'


def test_a_command_the_vendored_names_do_not_have_decodes_to_no_event():
    n = 250
    assert n not in dict(load().enums['nl80211_commands'])
    assert event_of(raw(n, _nl80211.tlv(1, struct.pack('=I', 0)))) is None


def test_an_attribute_the_map_does_not_type_is_dropped_without_a_trace():
    padded = _nl80211.tlv(300, struct.pack('=I', 7))
    d_extra = D[:20] + padded + D[20:]
    d_extra = struct.pack('=I', len(d_extra)) + d_extra[4:]
    assert event_of(d_extra) == {'cmd': 'NL80211_CMD_DISCONNECT',
                                 'attrs': {'NL80211_ATTR_WIPHY': 0, 'NL80211_ATTR_IFINDEX': 5,
                                           'NL80211_ATTR_DISCONNECTED_BY_AP': True}}
