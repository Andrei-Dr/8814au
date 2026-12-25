# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The frame transmit socket of the live transport (_nl80211.FrameTx) over a local datagram socket pair standing in
for the kernel: nl80211's mlme multicast group is joined when the socket opens, before anything is sent; a command
goes out as a request that asks for an ACK and answers the replies that come before that ACK; a kernel error is a
TransportError with the errno and the extack message; a TX status event is matched by its cookie and interface,
also when it arrives before the reply that names the cookie, and the wait never outlasts its deadline. The frame
bytes are opaque filler: the socket carries a frame, it never reads one."""
import errno
import socket
import struct
import time

import pytest

from rtl8814au import _nl80211
from rtl8814au.manifest import load
from rtl8814au.transport import TransportError

C = _nl80211.Codec(load())
FAMILY = 0x1c   # nl80211's generic netlink family id (the kernel assigns it at boot)
GROUP = 4       # the id of nl80211's "mlme" multicast group (assigned at boot too)
OPAQUE = bytes([0xd0, 0x00]) + b'\xee' * 30
NLMSG_ERROR = 2
NLM_F_CAPPED, NLM_F_ACK_TLVS = 0x100, 0x200


def message(cmd, attrs, seq=0, pid=0):
    """An nl80211 message as the kernel sends it: the family's id as its type, SEQ and PID as given."""
    raw = C.encode(cmd, attrs)
    return raw[:4] + struct.pack('=HHII', FAMILY, 0, seq, pid) + raw[16:]


def ack(seq, err=0, extack=None):
    """The kernel's NLMSG_ERROR for request SEQ (0: the ACK), capped (NETLINK_CAP_ACK) with an extack message."""
    tlvs = _nl80211.tlv(1, extack.encode() + b'\0') if extack else b''
    body = struct.pack('=i', -err) + struct.pack('=IHHII', 16, FAMILY, 0, seq, 0) + tlvs
    flags = NLM_F_CAPPED | (NLM_F_ACK_TLVS if tlvs else 0)
    return struct.pack('=IHHII', 16 + len(body), NLMSG_ERROR, flags, seq, 0) + body


def status(cookie, ifindex=5, acked=True):
    attrs = {'NL80211_ATTR_WIPHY': 0, 'NL80211_ATTR_IFINDEX': ifindex, 'NL80211_ATTR_FRAME': OPAQUE,
             'NL80211_ATTR_COOKIE': cookie}
    if acked:
        attrs['NL80211_ATTR_ACK'] = True
    return message('NL80211_CMD_FRAME_TX_STATUS', attrs)


class Sock(object):
    """One end of a local datagram socket pair standing in for the AF_NETLINK socket. bind and setsockopt are
    recorded; each send is recorded and answered by KERNEL(request bytes) -> [datagram, ...], written to the
    other end."""

    def __init__(self, kernel=lambda req: []):
        self.mine, self.peer = socket.socketpair(socket.AF_UNIX, socket.SOCK_DGRAM)
        self.kernel = kernel
        self.log = []
        self.sent = []

    def bind(self, addr):
        self.log.append(('bind', addr))

    def setsockopt(self, *a):
        self.log.append(('setsockopt',) + a)

    def fileno(self):
        return self.mine.fileno()

    def send(self, data):
        self.sent.append(bytes(data))
        for d in self.kernel(bytes(data)):
            self.push(d)
        return len(data)

    def push(self, datagram):
        self.peer.send(datagram)

    def recv(self, n):
        return self.mine.recv(n)

    def close(self):
        self.log.append(('close',))
        self.mine.close()
        self.peer.close()


def seq_of(req):
    return struct.unpack_from('=I', req, 8)[0]


def frame_tx(sock):
    return _nl80211.FrameTx(C, FAMILY, GROUP, sock=sock)


def soon(s=1.0):
    return time.monotonic() + s


def test_the_mlme_group_is_joined_when_the_socket_opens():
    s = Sock()
    tx = frame_tx(s)
    assert s.log == [('bind', (0, 0)), ('setsockopt', _nl80211.SOL_NETLINK, _nl80211.NETLINK_CAP_ACK, 1),
                     ('setsockopt', _nl80211.SOL_NETLINK, _nl80211.NETLINK_EXT_ACK, 1),
                     ('setsockopt', _nl80211.SOL_NETLINK, _nl80211.NETLINK_ADD_MEMBERSHIP, GROUP)]
    assert s.sent == []
    tx.close()
    assert s.log[-1] == ('close',)


def test_a_command_asks_for_an_ack_and_answers_the_reply_before_it():
    s = Sock(lambda req: [message('NL80211_CMD_FRAME', {'NL80211_ATTR_COOKIE': 77}, seq=seq_of(req)),
                          ack(seq_of(req))])
    tx = frame_tx(s)
    replies = tx.request('NL80211_CMD_FRAME', {'NL80211_ATTR_IFINDEX': 5, 'NL80211_ATTR_FRAME': OPAQUE}, soon())
    assert replies == [{'cmd': 'NL80211_CMD_FRAME', 'attrs': {'NL80211_ATTR_COOKIE': 77}}]
    req, = s.sent
    n, typ, flags, seq, _ = struct.unpack_from('=IHHII', req)
    assert (n, typ, flags) == (len(req), FAMILY, 0x1 | 0x4)    # NLM_F_REQUEST | NLM_F_ACK
    assert seq != 0
    assert C.decode(req)['attrs'] == {'NL80211_ATTR_IFINDEX': 5, 'NL80211_ATTR_FRAME': OPAQUE}
    tx.close()


def test_a_socket_whose_setup_fails_is_closed_and_the_error_raised():
    for step in ('bind', 'setsockopt'):
        s = Sock()

        def refuse(*args):
            raise OSError(errno.EPERM, 'refused')
        setattr(s, step, refuse)
        with pytest.raises(OSError):
            frame_tx(s)
        assert s.log[-1] == ('close',), (step, s.log)


def test_a_request_answered_by_the_ack_alone_answers_no_reply():
    # nl80211_tx_mgmt with DONT_WAIT_FOR_ACK: no reply naming a cookie, only the ACK
    s = Sock(lambda req: [ack(seq_of(req))])
    tx = frame_tx(s)
    attrs = {'NL80211_ATTR_IFINDEX': 5, 'NL80211_ATTR_FRAME': OPAQUE, 'NL80211_ATTR_DONT_WAIT_FOR_ACK': True}
    assert tx.request('NL80211_CMD_FRAME', attrs, soon()) == []
    assert tx.statuses == {}
    tx.close()


def test_each_request_has_its_own_sequence_number():
    s = Sock(lambda req: [ack(seq_of(req))])
    tx = frame_tx(s)
    tx.request('NL80211_CMD_FRAME', {'NL80211_ATTR_IFINDEX': 5}, soon())
    tx.request('NL80211_CMD_FRAME', {'NL80211_ATTR_IFINDEX': 5}, soon())
    assert len(set(seq_of(r) for r in s.sent)) == 2
    tx.close()


def test_the_kernels_error_is_a_transport_error_with_its_errno_and_extack():
    s = Sock(lambda req: [ack(seq_of(req), errno.EINVAL, 'some reason')])
    tx = frame_tx(s)
    with pytest.raises(TransportError) as e:
        tx.request('NL80211_CMD_FRAME', {'NL80211_ATTR_IFINDEX': 5}, soon())
    assert (e.value.errno, e.value.extack) == (errno.EINVAL, 'some reason')
    s2 = Sock(lambda req: [ack(seq_of(req), errno.EBUSY)])
    with pytest.raises(TransportError) as e:
        frame_tx(s2).request('NL80211_CMD_FRAME', {'NL80211_ATTR_IFINDEX': 5}, soon())
    assert (e.value.errno, e.value.extack) == (errno.EBUSY, None)
    tx.close()


def test_an_ack_of_another_request_does_not_end_the_wait():
    s = Sock(lambda req: [ack(seq_of(req) + 100, errno.EINVAL),
                          message('NL80211_CMD_FRAME', {'NL80211_ATTR_COOKIE': 1}, seq=seq_of(req)), ack(seq_of(req))])
    tx = frame_tx(s)
    assert tx.request('NL80211_CMD_FRAME', {'NL80211_ATTR_IFINDEX': 5}, soon())[0]['attrs'] == {
        'NL80211_ATTR_COOKIE': 1}
    tx.close()


def test_no_ack_by_the_deadline_is_a_timeout():
    tx = frame_tx(Sock())
    t0 = time.monotonic()
    with pytest.raises(TransportError) as e:
        tx.request('NL80211_CMD_FRAME', {'NL80211_ATTR_IFINDEX': 5}, time.monotonic() + 0.05)
    assert e.value.errno == errno.ETIMEDOUT
    assert time.monotonic() - t0 < 1
    tx.close()


def test_the_status_of_the_cookie_ends_the_wait_acked_or_not():
    for acked in (True, False):
        s = Sock()
        tx = frame_tx(s)
        s.push(status(77, acked=acked))
        assert tx.status(77, 5, soon()) is acked
        tx.close()


def test_a_status_that_beats_the_reply_is_kept_for_the_wait():
    # the driver can report the frame's TX status before the kernel's reply naming the cookie reaches the socket:
    # the status read while waiting for the reply still answers the wait
    s = Sock(lambda req: [status(77), message('NL80211_CMD_FRAME', {'NL80211_ATTR_COOKIE': 77}, seq=seq_of(req)),
                          ack(seq_of(req))])
    tx = frame_tx(s)
    tx.request('NL80211_CMD_FRAME', {'NL80211_ATTR_IFINDEX': 5}, soon())
    assert tx.status(77, 5, time.monotonic() + 0.05) is True
    tx.close()


def test_another_cookies_or_interfaces_status_is_ignored():
    s = Sock()
    tx = frame_tx(s)
    s.push(status(76))
    s.push(status(77, ifindex=9))
    s.push(status(77, acked=False))
    assert tx.status(77, 5, soon()) is False
    tx.close()


def test_no_status_by_the_deadline_answers_none():
    s = Sock()
    tx = frame_tx(s)
    s.push(status(76))
    t0 = time.monotonic()
    assert tx.status(77, 5, time.monotonic() + 0.05) is None
    assert time.monotonic() - t0 < 1
    tx.close()
