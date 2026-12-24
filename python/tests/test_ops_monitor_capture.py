# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""monitor.capture: the op is the transport's capture() (the capture engine's, on a real host), behind the
call path's checks. The op hands the engine the catalog's parameters, bounds the capture by the time the call
has left of its timeout_ms, and names the module in the file through the engine's info; the fake's packet
socket is the engine over a ring nothing is heard on, so the file it writes is real and holds its header
alone."""
import copy
import os


import fake

from rtl8814au import ops
from rtl8814au.errors import CaptureError
from test_ops_monitor import caller, monitor_world, valid

SYS_MODULE = fake.SYS_MODULE


def module_info(w):
    """(rtw_api, srcversion) the world's module reports through sysfs, as driver.identity reads them."""
    return dict((key, w['files'][path].strip()) for key, path in
                (('rtw_api', SYS_MODULE + '/parameters/rtw_api'), ('srcversion', SYS_MODULE + '/srcversion'))
                if path in w['files'])


class Engine(object):
    """Stand-in for the transport's capture(): records the call, answers a CaptureFile of its own."""

    def __init__(self, result=None, error=None):
        self.result, self.error, self.calls = result, error, []

    def __call__(self, ifname, path, format, snaplen, duration_ms, max_frames, max_bytes, info):
        self.calls.append((ifname, path, format, snaplen, duration_ms, max_frames, max_bytes, info))
        if self.error:
            raise self.error
        return self

    def to_json(self):
        return copy.deepcopy(self.result)


FILE = {'path': '/var/tmp/wlan0.pcapng', 'format': 'pcapng', 'frames_written': 0, 'bytes_written': 220,
        'capture': {'ended': 'duration', 'duration_ms': 500, 'frames_returned': 0, 'frames_unread': 0,
                    'kernel_stored': 0, 'kernel_dropped': 0, 'ring_freezes': 0, 'cut': 0, 'malformed': 0, 'netdev_rx_dropped_delta': 0, 'no_signal': {'frames': 0, 'ampdu': 0, 'unknown': 0},
                    'mac_received': None, 'mac_fifo_dropped': None, 'mac_reads': None, 'completeness': None,
                    'completeness_unavailable': {'code': 'not_read', 'reason': 'the driver did not read the MAC'},
                    'accounting': 'exact', 'filter': None, 'snaplen': 'full',
                    'ring': {'block_bytes': 262144, 'blocks': 16, 'retire_ms': 100},
                    'engine': {'c_extension': 'absent', 'c_extension_version': None, 'parser': 'python',
                               'harvest': 'python', 'writer': 'python'}}}


def message(env):
    assert env['ok'] is False, env
    return env['error']['code'], env['error']['message']


def test_capture_is_the_transports_capture(monkeypatch):
    # every catalog parameter reaches the transport unchanged, and the answer is the engine's CaptureFile
    e = Engine(FILE)
    w = monitor_world()
    c, t = caller(w)
    monkeypatch.setattr(t, 'capture', e)
    r = valid(c.call('monitor.capture', {'ifname': 'wlan0', 'path': '/var/tmp/wlan0.pcapng', 'format': 'pcapng',
                                         'snaplen': 128, 'duration_ms': 500, 'max_frames': 10, 'max_bytes': 4096}))
    assert r == FILE
    assert e.calls == [('wlan0', '/var/tmp/wlan0.pcapng', 'pcapng', 128, 500, 10, 4096, module_info(w))]


def test_the_file_names_the_module_the_identity_reads(monkeypatch):
    # info is what driver.identity reads of the module (no typed value): a module that reports neither of the
    # two names nothing in the file, and the operator is warned the file will say no module
    e = Engine(FILE)
    w = monitor_world(rtw_api=None)
    c, t = caller(w)
    monkeypatch.setattr(t, 'capture', e)
    assert c.call('monitor.capture', {'ifname': 'wlan0', 'path': '/var/tmp/a.pcapng',
                                      'duration_ms': 100})['ok'] is True
    assert e.calls[0][7] == {'srcversion': module_info(w)['srcversion']}

    del w['files'][SYS_MODULE + '/srcversion']
    c, t = caller(w)
    monkeypatch.setattr(t, 'capture', e)
    env = c.call('monitor.capture', {'ifname': 'wlan0', 'path': '/var/tmp/b.pcapng', 'duration_ms': 100})
    assert env['ok'] is True and e.calls[1][7] == {}
    assert any('names no module' in w for w in env['warnings']), env['warnings']


def test_without_a_bound_is_refused(tmp_path):
    # x-params-any-of: the call path refuses before anything runs, so no file and no socket
    c, t = caller(monitor_world())
    path = str(tmp_path / 'cap.pcapng')
    code, text = message(c.call('monitor.capture', {'ifname': 'wlan0', 'path': path}))
    assert code == 'invalid_argument' and 'give at least one of duration_ms, max_frames, max_bytes' in text
    assert not os.path.exists(path) and ('packet', 'wlan0') not in t.calls


def test_a_relative_path_is_refused(tmp_path):
    # the catalog's path pattern is absolute-only; the engine says the same in its own words
    c, t = caller(monitor_world())
    code, text = message(c.call('monitor.capture', {'ifname': 'wlan0', 'path': 'cap.pcapng',
                                                    'duration_ms': 100}))
    assert code == 'invalid_argument' and 'cap.pcapng' in text
    assert not os.path.exists(str(tmp_path / 'cap.pcapng')) and ('packet', 'wlan0') not in t.calls


def test_an_existing_file_is_refused_as_the_engine_refuses_it(tmp_path):
    # the refusal is the engine's, verbatim, and the file is left exactly as it was
    c, t = caller(monitor_world())
    path = tmp_path / 'cap.pcapng'
    path.write_bytes(b'mine')
    code, text = message(c.call('monitor.capture', {'ifname': 'wlan0', 'path': str(path),
                                                    'duration_ms': 100}))
    assert code == 'invalid_argument'
    assert text == '%s exists; a capture never overwrites a file' % path
    assert path.read_bytes() == b'mine'


def test_dry_run_answers_the_file_and_writes_nothing(tmp_path):
    c, t = caller(monitor_world())
    path = str(tmp_path / 'cap.pcapng')
    env = c.call('monitor.capture', {'ifname': 'wlan0', 'path': path, 'duration_ms': 100}, dry_run=True)
    assert env['ok'] is True and env['dry_run'] is True and env['result'] is None
    assert env['would_send'] == [{'kind': 'file', 'path': path}]
    assert not os.path.exists(path) and ('packet', 'wlan0') not in t.calls


def test_a_station_interface_is_refused_before_the_engine(monkeypatch, tmp_path):
    e = Engine(FILE)
    c, t = caller(fake.world(iftype='station'))
    monkeypatch.setattr(t, 'capture', e)
    env = c.call('monitor.capture', {'ifname': 'wlan0', 'path': str(tmp_path / 'c.pcapng'),
                                     'duration_ms': 100})
    assert env['error']['code'] == 'wrong_state' and e.calls == []
    assert not os.path.exists(str(tmp_path / 'c.pcapng'))


def test_a_monitor_that_is_down_is_refused_by_the_call_path(tmp_path):
    w = monitor_world()
    w['ifaces']['wlan0']['up'] = False
    c, t = caller(w)
    path = str(tmp_path / 'cap.pcapng')
    env = c.call('monitor.capture', {'ifname': 'wlan0', 'path': path, 'duration_ms': 100})
    assert env['ok'] is False and env['error']['code'] == 'wrong_state', env
    assert 'link.set_state' in env['error']['hint']
    assert not os.path.exists(path) and ('packet', 'wlan0') not in t.calls


def test_the_calls_timeout_bounds_the_duration(monkeypatch, tmp_path):
    # timeout_ms is the whole op's bound: a longer duration_ms is cut to the time the call has left, and the
    # warning says so in the same shape as monitor.sample's wait_ms cut
    monkeypatch.setattr(ops.time, 'monotonic', lambda: 100.0)
    e = Engine(FILE)
    c, t = caller(monitor_world())
    monkeypatch.setattr(t, 'capture', e)
    env = c.call('monitor.capture', {'ifname': 'wlan0', 'path': str(tmp_path / 'cap.pcapng'),
                                     'duration_ms': 60000}, timeout_ms=200)
    assert env['ok'] is True
    assert any('duration_ms 60000 is cut to 200 ms' in w and "the call's timeout_ms" in w
               for w in env['warnings']), env['warnings']
    assert e.calls[0][4] == 200


def test_a_capture_without_a_duration_is_bounded_by_the_time_left(monkeypatch, tmp_path):
    # no duration_ms: max_frames alone could outlast the call, so the capture is bounded to the time left and
    # the warning names the bound and what may still end it sooner
    monkeypatch.setattr(ops.time, 'monotonic', lambda: 100.0)
    e = Engine(FILE)
    c, t = caller(monitor_world())
    monkeypatch.setattr(t, 'capture', e)
    env = c.call('monitor.capture', {'ifname': 'wlan0', 'path': str(tmp_path / 'cap.pcapng'),
                                     'max_frames': 100}, timeout_ms=150)
    assert env['ok'] is True and e.calls[0][4] == 150
    assert any('no duration_ms' in w and '150 ms' in w for w in env['warnings']), env['warnings']


def test_the_capture_runs_on_the_transports_packet_socket(tmp_path):
    # no engine patched: the fake's packet socket is the engine over a kernel ring nothing is heard on
    # (modeled: packet_ring), so the real engine opens, waits, writes the file and reports
    c, t = caller(monitor_world())
    path = tmp_path / 'cap.pcapng'
    r = valid(c.call('monitor.capture', {'ifname': 'wlan0', 'path': str(path), 'duration_ms': 300}))
    assert r['path'] == str(path) and r['format'] == 'pcapng' and r['frames_written'] == 0
    assert r['capture']['ended'] == 'duration' and r['capture']['duration_ms'] >= 300
    assert r['capture']['accounting'] == 'exact' and r['capture']['ring']['blocks'] == 16
    assert os.path.getsize(str(path)) == r['bytes_written'] > 0
    assert ('packet', 'wlan0') in t.calls and 'packet_ring' in t.modeled


def test_a_capture_error_turns_into_its_envelope(monkeypatch):
    e = Engine(error=CaptureError('permission', 'cannot create /var/tmp/x.pcapng: Permission denied',
                                  errno=1, hint='give a path in a directory this process may write to'))
    c, t = caller(monitor_world())
    monkeypatch.setattr(t, 'capture', e)
    env = c.call('monitor.capture', {'ifname': 'wlan0', 'path': '/var/tmp/x.pcapng', 'duration_ms': 100})
    assert env['ok'] is False and env['error']['code'] == 'permission'
    assert env['error']['hint'] == 'give a path in a directory this process may write to'


def test_an_unprivileged_process_is_refused_before_anything(tmp_path):
    c, t = caller(fake.world(caps=()))
    path = str(tmp_path / 'cap.pcapng')
    env = c.call('monitor.capture', {'ifname': 'wlan0', 'path': path, 'duration_ms': 100})
    assert env['ok'] is False and env['error']['code'] == 'permission' and 'CAP_NET_RAW' in env['error']['message']
    assert not os.path.exists(path) and ('packet', 'wlan0') not in t.calls
