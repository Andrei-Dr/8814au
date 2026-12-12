# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The sending loop of monitor.inject: pacing, the ENOBUFS backpressure and the deadline, on a scripted sender.

run_inject is the whole loop with the kernel replaced: send raises OSError(ENOBUFS) when the driver's pool is
full, poll_out waits for the pool, clock and sleep are the script's. A frame the kernel never takes is an
error the loop counts and goes on past. The same loop runs against the fake transport, so these rows are the
backpressure and pacing rules of the op on any OS.
"""
import errno
import struct
import sys
import time

import pytest

sys.path.insert(0, __file__.rsplit('/', 1)[0])
import fake  # noqa: E402
from rtl8814au import transport_linux  # noqa: E402

HEADER = struct.pack('<BBHI', 0, 0, 8, 0)     # an empty radiotap header: it_len 8
FRAME = bytes(range(12))
BUF = HEADER + FRAME                          # 20 bytes on the wire, 12 of 802.11


class Script(object):
    def __init__(self, fails=0, err=errno.ENOBUFS):
        self.fails, self.err = fails, err
        self.now, self.sends, self.polls, self.sleeps = 0.0, [], [], []

    def send(self, buf):
        if self.fails:
            self.fails -= 1
            raise OSError(self.err, os_strerror(self.err))
        self.sends.append(buf)

    def poll(self, s):
        self.polls.append(s)

    def clock(self):
        return self.now

    def sleep(self, s):
        self.sleeps.append(s)
        self.now += s


def os_strerror(e):
    import os
    return os.strerror(e)


def run(sc, buffers=(BUF,), count=1, interval_ms=0, deadline=1e9):
    return transport_linux.run_inject(sc.send, sc.poll, sc.clock, sc.sleep, 'wlan0', list(buffers), count,
                                      interval_ms, deadline)


def test_a_send_counts_its_80211_bytes_without_the_radiotap_header():
    r = run(Script(), count=2)
    assert r == {'sent': 2, 'errors': 0, 'first_errno': None, 'backpressure_waits': 0, 'bytes': 24,
                 'first_send_ns': 0, 'last_send_ns': 0,
                 'elapsed_ns': 0, 'stopped_at_deadline': False}


def test_the_plan_is_the_list_count_times_in_order():
    def mk(tag):
        return HEADER + tag * 16
    sc = Script()
    r = run(sc, buffers=(mk(b'a'), mk(b'b'), mk(b'c')), count=2)
    assert [x[8:9] for x in sc.sends] == [b'a', b'b', b'c', b'a', b'b', b'c']
    assert r['sent'] == 6 and r['bytes'] == 6 * 16


def test_enobufs_waits_and_retries_the_same_frame():
    sc = Script(fails=2)
    r = run(sc)
    assert r['sent'] == 1 and r['bytes'] == 12 and r['backpressure_waits'] == 2
    assert sc.polls == [0.01, 0.01]
    assert sc.sends == [BUF]


def test_eagain_is_backpressure_like_enobufs():
    sc = Script(fails=1, err=errno.EAGAIN)
    r = run(sc)
    assert r['sent'] == 1 and r['errors'] == 0 and r['backpressure_waits'] == 1
    assert sc.polls == [0.01]


def test_a_pool_still_full_after_a_hundred_waits_is_that_frames_error_and_the_loop_goes_on():
    sc = Script(fails=101)
    r = run(sc, count=2)
    assert r['sent'] == 1 and r['errors'] == 1 and r['first_errno'] == errno.ENOBUFS
    assert r['backpressure_waits'] == 100
    assert sc.polls == [0.01] * 100
    assert sc.sends == [BUF]          # only the second frame ever reached the kernel: the first tried 101 times


def test_an_errno_that_is_not_backpressure_refuses_that_frame_at_once_and_the_loop_goes_on():
    sc = Script(fails=5, err=errno.EIO)
    r = run(sc, count=5)
    assert r['sent'] == 0 and r['errors'] == 5 and r['first_errno'] == errno.EIO
    assert r['backpressure_waits'] == 0
    assert sc.polls == [] and sc.sends == []                  # every frame refused, none waited, none retried


def test_no_interval_never_sleeps():
    sc = Script()
    run(sc, count=3, interval_ms=0)
    assert sc.sleeps == [] and sc.sends == [BUF, BUF, BUF]


def test_the_interval_spaces_the_sends():
    sc = Script()
    r = run(sc, count=3, interval_ms=10, deadline=1000.0)
    assert sc.sleeps == pytest.approx([0.01, 0.01])
    assert r['sent'] == 3 and r['elapsed_ns'] == 20_000_000


def test_the_loop_stops_at_the_deadline_and_keeps_what_it_sent():
    sc = Script()
    r = run(sc, count=3, interval_ms=10, deadline=0.015)
    assert r['sent'] == 2 and r['stopped_at_deadline'] is True
    assert sc.sleeps == pytest.approx([0.01, 0.005])   # the last wait is cut at the deadline, not slept past it
    assert r['elapsed_ns'] == 15_000_000


def test_a_backpressure_wait_is_cut_short_by_the_time_left_before_the_deadline():
    # the wait must never be longer than the time the call still has: a kernel whose pool stays dry is
    # given at most the deadline's remaining fraction of a wait, then the frame is that wait's error
    class Blocking(Script):
        """A kernel whose wait really waits: the clock moves by what it was asked for."""

        def poll(self, s):
            self.polls.append(s)
            self.now += s

    sc = Blocking(fails=2)                    # the pool is dry once past the deadline's 5 ms
    r = run(sc, count=1, deadline=0.005)
    assert sc.polls == [0.005]                # asked for 10 ms, given the 5 ms the call had left
    assert r['sent'] == 0 and r['errors'] == 1 and r['stopped_at_deadline'] is True
    assert r['elapsed_ns'] == 5_000_000       # never slept past the deadline


def test_a_deadline_already_passed_sends_nothing():
    r = run(Script(), count=3, deadline=0.0)
    assert r == {'sent': 0, 'errors': 0, 'first_errno': None, 'backpressure_waits': 0, 'bytes': 0,
                 'first_send_ns': None, 'last_send_ns': None,
                 'elapsed_ns': 0, 'stopped_at_deadline': True}


def test_the_answer_stamps_the_first_and_the_last_accepted_send():
    # F-EXCH-WINDOW: monitor.exchange anchors its window on the real sends, so the loop reports when the
    # first and the last accepted send completed on its own clock. The scripted clock makes the stamps
    # exact: a paced plan's last send sits (count-1)*interval after the first, and a plan whose pool was
    # dry is stamped after the real waits its sends waited out - time the pacing estimate never knew about.
    r = run(Script(), count=3, interval_ms=10)
    assert r['first_send_ns'] == 0 and r['last_send_ns'] == 20_000_000

    class Pool(Script):
        """A kernel whose backpressure wait really waits: the clock moves by what the loop asked for."""

        def poll(self, s):
            self.polls.append(s)
            self.now += s

    sc = Pool(fails=2)
    r = run(sc, count=1)
    assert r['sent'] == 1 and r['backpressure_waits'] == 2
    assert r['first_send_ns'] == 20_000_000 and r['last_send_ns'] == 20_000_000   # the accepted send left
                                                                                  # after both waits


# ---- the same loop through the fake transport (the op's tests and the conformance case run on it) ----

def fake_run(t, buffers=(BUF,), count=1, interval_ms=0, timeout=30.0):
    return t.inject('wlan0', list(buffers), count, interval_ms, time.monotonic() + timeout)


def test_fake_inject_records_the_buffers_and_counts_the_wire():
    w = fake.world()
    t = fake.FakeTransport(w)
    r = fake_run(t, count=3)
    # the send stamps are host-clock facts (the exchange window is anchored on them): the fake stamps its
    # accepted sends with the host's monotonic clock, span knob aside
    first_send, last_send = r.pop('first_send_ns'), r.pop('last_send_ns')
    assert r == {'sent': 3, 'errors': 0, 'first_errno': None, 'backpressure_waits': 0, 'bytes': 36,
                 'elapsed_ns': 0, 'stopped_at_deadline': False, 'path': 'send', 'qdisc_bypass': True}
    assert isinstance(first_send, int) and first_send <= last_send
    assert 0 <= last_send - first_send < 1_000_000_000
    assert t.sent[-1] == {'inject': 'wlan0', 'buffers': [BUF, BUF, BUF], 'bytes': 36}
    assert ('packet', 'wlan0') in t.calls
    assert w['tx_stats']['wlan0']['tx_packets'] == 3


def test_fake_inject_reports_the_ring_path_for_a_big_paceless_plan():
    # the path the real transport would have picked: a plan of 64 frames with no pacing rides the TX ring,
    # the same answer shape and the same loop underneath on the fake
    t = fake.FakeTransport(fake.world())
    assert fake_run(t, count=64)['path'] == 'ring'
    assert fake_run(t, count=64, interval_ms=1)['path'] == 'send'
    assert fake_run(t, count=63)['path'] == 'send'


def test_fake_inject_runs_the_backpressure_of_the_real_loop():
    w = fake.world()
    w['inject_enobufs'] = 2
    t = fake.FakeTransport(w)
    r = fake_run(t, count=1)
    assert r['sent'] == 1 and r['backpressure_waits'] == 2 and t.modeled >= {'packet_inject'}


def test_a_world_whose_pool_stays_full_errors_the_frame_the_way_the_kernel_does():
    w = fake.world()
    w['inject_enobufs'] = 150
    t = fake.FakeTransport(w)
    r = fake_run(t, count=2)
    assert r['sent'] == 1 and r['errors'] == 1 and r['first_errno'] == errno.ENOBUFS
    assert w['tx_stats']['wlan0']['tx_packets'] == 1


def test_fake_inject_paces_on_a_scripted_clock_so_pps_is_exact():
    t = fake.FakeTransport(fake.world())
    r = fake_run(t, count=3, interval_ms=10)
    assert r['elapsed_ns'] == 20_000_000 and r['sent'] == 3


def test_the_pool_waits_stop_at_the_deadline_and_end_the_loop():
    class Blocking(Script):
        """A kernel whose poll actually waits: the clock moves by what it was asked for."""

        def poll(self, s):
            self.polls.append(s)
            self.now += s

    sc = Blocking(fails=10 ** 6)              # the pool never frees: an ENOBUFS storm
    r = run(sc, count=5, deadline=0.03)       # 30 ms in: three 10 ms waits, then the deadline
    assert sc.polls == pytest.approx([0.01, 0.01, 0.01])   # the last is the deadline's remainder
    assert r['sent'] == 0 and r['errors'] == 1 and r['first_errno'] == errno.ENOBUFS
    assert r['stopped_at_deadline'] is True
    assert r['elapsed_ns'] <= 40_000_000      # never more than the deadline plus one wait
