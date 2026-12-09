# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""monitor.sample: the op is the capture engine's sample(), behind the call path's checks."""
import copy

import fake

from rtl8814au import _capture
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
                                    'cut': 0, 'malformed': 0, 'accounting': 'exact', 'filter': None,
                                    'snaplen': 'radiotap', 'ring': {'block_bytes': 65536, 'blocks': 4, 'retire_ms': 25},
                                    'engine': {'c_extension': 'absent', 'c_extension_version': None,
                                               'parser': 'python', 'harvest': 'python', 'writer': 'python'}}}


def test_sample_is_the_engines_sample(monkeypatch):
    e = Engine(SAMPLE)
    monkeypatch.setattr(_capture, 'sample', e, raising=False)
    c, t = caller(monitor_world())
    r = valid(c.call('monitor.sample', {'ifname': 'wlan0', 'max_frames': 5, 'payload': True}))
    assert r == SAMPLE and e.calls == [('wlan0', 5, 2000, True)]


def test_sample_turns_a_capture_error_into_its_envelope(monkeypatch):
    e = Engine(error=CaptureError('permission', 'AF_PACKET needs CAP_NET_RAW', errno=1, hint='run with CAP_NET_RAW'))
    monkeypatch.setattr(_capture, 'sample', e, raising=False)
    c, _ = caller(monitor_world())
    env = c.call('monitor.sample', {'ifname': 'wlan0'})
    assert env['ok'] is False and env['error']['code'] == 'permission'
    assert env['error']['transport'] == {'kind': 'packet'}


def test_sample_is_refused_before_the_engine_on_a_station(monkeypatch):
    e = Engine(SAMPLE)
    monkeypatch.setattr(_capture, 'sample', e, raising=False)
    c, _ = caller(fake.world(iftype='station'))
    assert c.call('monitor.sample', {'ifname': 'wlan0'})['error']['code'] == 'wrong_state' and e.calls == []

