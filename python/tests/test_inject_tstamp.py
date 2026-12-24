# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The software transmit stamp of monitor.inject (tx.timestamp): the reader of a packet socket's error queue
(SO_TIMESTAMPING, SCM_TSTAMP_SND reports) and the op's answer. The driver stamps a frame when it submits the
USB transfer that carries it; the stamp says nothing of retries or of completion."""
import errno
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import fake  # noqa: E402
from rtl8814au import _inject, _schema, ops, transport_linux  # noqa: E402
from rtl8814au.manifest import load  # noqa: E402

M = load()
PROBE = ('40 00 3c 00 ff ff ff ff ff ff 02 00 00 00 00 01 02 00 00 00 00 01 00 00').replace(' ', '')
SOL_SOCKET, SO_TIMESTAMPING, SOL_PACKET, PACKET_TX_TIMESTAMP = 1, 37, 263, 16
ORIGIN_TIMESTAMPING, SND, SCHED = 4, 0, 1


def stamp_cmsg(ns):
    return (SOL_SOCKET, SO_TIMESTAMPING, struct.pack('@llllll', ns // 10**9, ns % 10**9, 0, 0, 0, 0))


def err_cmsg(key, info=SND, origin=ORIGIN_TIMESTAMPING):
    return (SOL_PACKET, PACKET_TX_TIMESTAMP, struct.pack('=IBBBBII', errno.ENOMSG, origin, 0, 0, 0, info, key))


def msg(key, ns, info=SND):
    return (b'', [stamp_cmsg(ns), err_cmsg(key, info)], 0, None)


class Queue(object):
    """An error queue: each item a message, or an errno to raise; empty raises EAGAIN. at(t, item) queues an item
    that arrives once the clock reaches t."""

    def __init__(self, items=(), clock=None):
        self.items = list(items)
        self.later = []
        self.clock = clock

    def at(self, t, item):
        self.later.append((t, item))

    def __call__(self):
        if self.clock is not None:
            for t, item in list(self.later):
                if self.clock[0] >= t:
                    self.items.append(item)
                    self.later.remove((t, item))
        if not self.items:
            raise OSError(errno.EAGAIN, 'empty')
        item = self.items.pop(0)
        if isinstance(item, int):
            raise OSError(item, os.strerror(item))
        return item


def clocked():
    clock = [0.0]

    def nap(s):
        clock[0] += s
    return clock, (lambda: clock[0]), nap


# ---- one error-queue message ----

def test_a_send_report_answers_its_key_and_its_software_stamp():
    assert transport_linux.parse_tx_stamp([stamp_cmsg(1700000000123456789), err_cmsg(5)]) == (5, 1700000000123456789)


def test_the_order_of_the_two_control_messages_does_not_matter():
    assert transport_linux.parse_tx_stamp([err_cmsg(2), stamp_cmsg(42)]) == (2, 42)


def test_a_report_of_another_moment_is_not_a_send_stamp():
    assert transport_linux.parse_tx_stamp([stamp_cmsg(42), err_cmsg(0, info=SCHED)]) is None


def test_a_report_of_another_origin_is_passed_over():
    assert transport_linux.parse_tx_stamp([stamp_cmsg(42), err_cmsg(0, origin=2)]) is None


def test_a_message_without_its_report_or_its_stamp_is_passed_over():
    assert transport_linux.parse_tx_stamp([stamp_cmsg(42)]) is None
    assert transport_linux.parse_tx_stamp([err_cmsg(0)]) is None
    assert transport_linux.parse_tx_stamp([stamp_cmsg(0), err_cmsg(0)]) is None     # no software stamp
    assert transport_linux.parse_tx_stamp([(SOL_SOCKET, SO_TIMESTAMPING, b'\0' * 3), err_cmsg(0)]) is None


def test_the_socket_asks_for_software_send_stamps_keyed_and_without_the_frame():
    # SOF_TIMESTAMPING_TX_SOFTWARE | SOFTWARE | OPT_ID | OPT_TSONLY (include/uapi/linux/net_tstamp.h)
    assert transport_linux.TSTAMP_FLAGS == (1 << 1) | (1 << 4) | (1 << 7) | (1 << 11)


# ---- the reader ----

def test_take_reads_what_is_queued_now_and_does_not_wait():
    q = Queue([msg(0, 10), msg(1, 20)])
    s = transport_linux.TxStamps(q)
    assert s.take() == 2 and s.take() == 0
    assert s.times() == [10, 20]


def test_stamps_come_back_in_send_order_by_their_keys():
    clock, now, nap = clocked()
    s = transport_linux.TxStamps(Queue([msg(2, 30), msg(0, 10), msg(1, 20)]))
    assert s.finish(3, now, nap, 10.0) == [10, 20, 30]


def test_a_kernel_that_keys_every_stamp_alike_keeps_the_arrival_order():
    clock, now, nap = clocked()
    s = transport_linux.TxStamps(Queue([msg(0, 30), msg(0, 10), msg(0, 20)]))
    assert s.finish(3, now, nap, 10.0) == [30, 10, 20]


def test_a_stamp_that_comes_late_inside_the_linger_is_kept():
    clock, now, nap = clocked()
    q = Queue([msg(0, 10)], clock=clock)
    q.at(0.15, msg(1, 20))
    assert transport_linux.TxStamps(q).finish(2, now, nap, 10.0) == [10, 20]


def test_the_linger_counts_from_the_last_stamp_that_came():
    clock, now, nap = clocked()
    q = Queue([], clock=clock)
    q.at(0.15, msg(0, 10))
    q.at(0.30, msg(1, 20))
    assert transport_linux.TxStamps(q).finish(2, now, nap, 10.0) == [10, 20]


def test_a_frame_with_no_stamp_is_left_out_once_the_linger_passed():
    clock, now, nap = clocked()
    s = transport_linux.TxStamps(Queue([msg(0, 10)], clock=clock))
    assert s.finish(3, now, nap, 10.0) == [10]
    assert transport_linux.TSTAMP_LINGER_S - 0.01 <= clock[0] <= transport_linux.TSTAMP_LINGER_S + 0.01


def test_the_reader_never_waits_past_the_deadline():
    clock, now, nap = clocked()
    s = transport_linux.TxStamps(Queue([], clock=clock))
    assert s.finish(1, now, nap, 0.05) == []
    assert clock[0] <= 0.05 + 1e-9


def test_another_error_stops_the_reading_and_keeps_what_came():
    clock, now, nap = clocked()
    s = transport_linux.TxStamps(Queue([msg(0, 10), errno.EBADF, msg(1, 20)]))
    assert s.finish(2, now, nap, 10.0) == [10]
    assert s.errno == errno.EBADF and clock[0] == 0.0


def test_messages_that_are_not_send_stamps_are_read_and_passed_over():
    clock, now, nap = clocked()
    s = transport_linux.TxStamps(Queue([msg(0, 5, info=SCHED), msg(0, 10)]))
    assert s.finish(1, now, nap, 10.0) == [10]


# ---- the op ----

def caller(w=None):
    t = fake.FakeTransport(w)
    return ops.Caller(M, ops.REGISTRY, t), t


def valid(env):
    assert env['ok'] is True, env
    assert _schema.validate(env['result'], M.methods['monitor.inject']['result']['schema'], M.schemas) == []
    return env['result']


def test_a_stamped_send_answers_one_stamp_per_frame_in_send_order():
    c, t = caller()
    r = valid(c.call('monitor.inject', {'ifname': 'wlan0', 'frames': [PROBE], 'count': 3,
                                        'tx': {'timestamp': True}}, allow=('transmit',)))
    assert r['sent'] == 3 and len(r['tx_times_ns']) == 3
    assert r['tx_times_ns'] == sorted(r['tx_times_ns'])


def test_a_stamped_plan_goes_one_send_per_frame_even_where_the_ring_would_take_it():
    c, t = caller()
    r = valid(c.call('monitor.inject', {'ifname': 'wlan0', 'frames': [PROBE], 'count': 200,
                                        'tx': {'timestamp': True}}, allow=('transmit',)))
    assert r['path'] == 'send' and len(r['tx_times_ns']) == 200


def test_frames_with_no_stamp_are_named_in_a_warning():
    w = fake.world()
    w['tx_stamps_missing'] = 2                 # the last two frames dropped before their submit
    c, t = caller(w)
    env = c.call('monitor.inject', {'ifname': 'wlan0', 'frames': [PROBE], 'count': 5, 'tx': {'timestamp': True}},
                 allow=('transmit',))
    assert len(valid(env)['tx_times_ns']) == 3
    w = ' '.join(env['warnings'])
    assert '2 of the 5 frames' in w and 'no transmit stamp' in w


def test_an_unstamped_send_answers_no_stamps():
    c, t = caller()
    r = valid(c.call('monitor.inject', {'ifname': 'wlan0', 'frames': [PROBE]}, allow=('transmit',)))
    assert 'tx_times_ns' not in r


def test_the_stamp_is_no_field_of_the_radiotap_header():
    c, t = caller()
    c.call('monitor.inject', {'ifname': 'wlan0', 'frames': [PROBE], 'tx': {'timestamp': True}}, allow=('transmit',))
    assert t.sent[-1]['buffers'] == [bytes.fromhex('0000080000000000' + PROBE)]


def test_timestamp_is_a_true_or_false():
    for v in (1, 'yes', None):
        try:
            _inject.check_tx({'timestamp': v}, '2ghz', 20)
        except Exception as e:
            assert 'timestamp' in str(e)
        else:
            raise AssertionError('timestamp %r was taken' % (v,))


def test_monitor_exchange_refuses_the_stamp_and_sends_nothing():
    c, t = caller()
    env = c.call('monitor.exchange', {'ifname': 'wlan0', 'frames': [PROBE], 'tx': {'timestamp': True}},
                 allow=('transmit',))
    assert env['ok'] is False and env['error']['code'] == 'invalid_argument'
    assert 'tx.timestamp' in env['error']['message'] and 'nothing was sent' in env['error']['message']
    assert not any('inject' in s for s in t.sent)


def test_the_catalog_says_what_the_stamp_is_not():
    d = M.schemas['Injection']['properties']['tx_times_ns']['description']
    assert 'SCM_TSTAMP_SND' in d and 'no retry count' in d and 'no' in d and 'completion status' in d
    assert 'tx_times_ns' not in M.schemas['Injection']['required']
