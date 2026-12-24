# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""monitor.sample: the op is the transport's sample() (the capture engine's, on a real host), behind the call path's
checks."""
import copy

import pytest

import fake

from rtl8814au import ops
from rtl8814au.errors import CaptureError
from test_ops_monitor import caller, monitor_world, valid




class Engine(object):
    def __init__(self, result=None, error=None):
        self.result, self.error, self.calls = result, error, []

    def __call__(self, ifname, max_frames, timeout_ms, payload=False):
        self.calls.append((ifname, max_frames, timeout_ms, payload))
        if self.error:
            raise self.error
        return self

    def to_json(self):
        return copy.deepcopy(self.result)


SAMPLE = {'frames': [], 'capture': {'ended': 'timeout', 'duration_ms': 2000, 'frames_returned': 0,
                                    'frames_unread': 0, 'kernel_stored': 0, 'kernel_dropped': 0, 'ring_freezes': 0,
                                    'cut': 0, 'malformed': 0, 'netdev_rx_dropped_delta': 0, 'no_signal': {'frames': 0, 'ampdu': 0, 'unknown': 0},
                                    'mac_received': 0, 'mac_fifo_dropped': 0, 'mac_reads': 1,
                                    'completeness': None,
                                    'completeness_unavailable': {'code': 'none_received',
                                                                 'reason': 'the MAC counted no intact frame'}, 'accounting': 'exact', 'filter': None,
                                    'snaplen': 'radiotap', 'ring': {'block_bytes': 65536, 'blocks': 4, 'retire_ms': 25},
                                    'engine': {'c_extension': 'absent', 'c_extension_version': None,
                                               'parser': 'python', 'harvest': 'python', 'writer': 'python'}}}


def test_sample_is_the_transports_sample(monkeypatch):
    e = Engine(SAMPLE)
    c, t = caller(monitor_world())
    monkeypatch.setattr(t, 'sample', e)
    r = valid(c.call('monitor.sample', {'ifname': 'wlan0', 'max_frames': 5, 'payload': True}))
    assert r == SAMPLE and e.calls == [('wlan0', 5, 2000, True)]


def test_sample_turns_a_capture_error_into_its_envelope(monkeypatch):
    e = Engine(error=CaptureError('permission', 'AF_PACKET needs CAP_NET_RAW', errno=1, hint='run with CAP_NET_RAW'))
    c, t = caller(monitor_world())
    monkeypatch.setattr(t, 'sample', e)
    env = c.call('monitor.sample', {'ifname': 'wlan0'})
    assert env['ok'] is False and env['error']['code'] == 'permission'
    assert env['error']['transport'] == {'kind': 'packet'}


def test_sample_is_refused_before_the_engine_on_a_station(monkeypatch):
    e = Engine(SAMPLE)
    c, t = caller(fake.world(iftype='station'))
    monkeypatch.setattr(t, 'sample', e)
    assert c.call('monitor.sample', {'ifname': 'wlan0'})['error']['code'] == 'wrong_state' and e.calls == []


def test_the_sample_is_read_from_the_transports_packet_socket():
    # no engine patched: the op asks the transport, and the fake's packet socket is the engine over a kernel ring
    # on which nothing is heard (modeled: packet_ring), so the real engine opens, waits and reports
    c, t = caller(monitor_world())
    r = valid(c.call('monitor.sample', {'ifname': 'wlan0', 'max_frames': 4, 'wait_ms': 300}))
    assert r['frames'] == [] and r['capture']['ended'] == 'timeout' and r['capture']['accounting'] == 'exact'
    assert ('packet', 'wlan0') in t.calls and 'packet_ring' in t.modeled


def test_a_monitor_that_is_down_is_refused_by_the_call_path():
    # "the interface is up" is one of the catalog's x-preconditions: the call path refuses before the engine opens
    # anything, and the hint, generated from fixed_by, carries link.set_state's safety guard
    w = monitor_world()
    w['ifaces']['wlan0']['up'] = False
    c, t = caller(w)
    env = c.call('monitor.sample', {'ifname': 'wlan0', 'wait_ms': 100})
    assert env['ok'] is False and env['error']['code'] == 'wrong_state', env
    assert ("allow=['disruptive']" in env['error']['hint'] and 'link.set_state' in env['error']['hint']), env
    assert ('packet', 'wlan0') not in t.calls and t.sent == []


def test_the_engine_still_refuses_a_down_monitor_on_its_own():
    # the engine's check stays as a backstop (an interface that goes down between the check and the open)
    w = monitor_world()
    w['ifaces']['wlan0']['up'] = False
    with pytest.raises(CaptureError) as e:
        fake.FakeTransport(w).sample('wlan0', 4, 100)
    assert e.value.code == 'wrong_state' and 'link.set_state' in e.value.hint



def test_the_call_s_timeout_bounds_the_wait(monkeypatch):
    # timeout_ms is the whole op's bound: a longer wait_ms is cut to the time the call has left. The call's clock is
    # held still, so the reads before the sample take none of the 200 ms however loaded the machine is.
    monkeypatch.setattr(ops.time, 'monotonic', lambda: 100.0)
    c, t = caller(monitor_world())
    env = c.call('monitor.sample', {'ifname': 'wlan0', 'wait_ms': 60000}, timeout_ms=200)
    r = valid(env)
    assert any('wait_ms 60000 is cut' in w and "the call's timeout_ms" in w for w in env['warnings']), env['warnings']
    assert r['capture']['ended'] == 'timeout' and r['capture']['duration_ms'] <= 200, r['capture']
