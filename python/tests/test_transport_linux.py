# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""transport_linux: the file half (sysfs, procfs, capabilities), over a temporary root on any OS."""
import errno
import os
import sys

import pytest

from rtl8814au import transport_linux
from rtl8814au.transport import TransportError

STATUS = 'Name:\tpython3\nCapInh:\t0000000000000000\nCapPrm:\t0000000000003000\nCapEff:\t%s\nCapBnd:\t000001ffffffffff\n'


@pytest.fixture
def root(tmp_path):
    (tmp_path / 'sys/module/8814au/parameters').mkdir(parents=True)
    (tmp_path / 'sys/module/8814au/parameters/rtw_api').write_text('1.0+6145f1643d3b\n')
    (tmp_path / 'sys/module/8814au/parameters/rtw_drv_log_level').write_text('2\n')
    (tmp_path / 'sys/class/ieee80211/phy0').mkdir(parents=True)
    (tmp_path / 'sys/devices/usb1/1-1/1-1:1.0').mkdir(parents=True)
    os.symlink(str(tmp_path / 'sys/devices/usb1/1-1/1-1:1.0'), str(tmp_path / 'sys/class/ieee80211/phy0/device'))
    (tmp_path / 'proc/self').mkdir(parents=True)
    (tmp_path / 'proc/self/status').write_text(STATUS % '0000000000003000')
    return tmp_path


def test_read_gives_text_or_none(root):
    t = transport_linux.LinuxTransport(root=str(root))
    assert t.read('/sys/module/8814au/parameters/rtw_api') == '1.0+6145f1643d3b\n'
    assert t.read('/sys/module/8814au/parameters/nope') is None
    assert t.read('/sys/module/nope/version') is None


def test_read_of_a_directory_is_a_transport_error(root):
    t = transport_linux.LinuxTransport(root=str(root))
    with pytest.raises(TransportError) as e:
        t.read('/sys/module/8814au')
    assert e.value.errno is not None


def test_listdir_is_sorted_or_none(root):
    t = transport_linux.LinuxTransport(root=str(root))
    assert t.listdir('/sys/module/8814au/parameters') == ['rtw_api', 'rtw_drv_log_level']
    assert t.listdir('/sys/class/nope') is None


def test_realpath_is_seen_from_the_root(root):
    t = transport_linux.LinuxTransport(root=str(root))
    assert t.realpath('/sys/class/ieee80211/phy0/device') == '/sys/devices/usb1/1-1/1-1:1.0'
    assert t.realpath('/sys/class/ieee80211/phy9/device') is None


def test_caps_from_capeff(root):
    t = transport_linux.LinuxTransport(root=str(root))
    assert t.caps() == ['CAP_NET_ADMIN', 'CAP_NET_RAW']
    (root / 'proc/self/status').write_text(STATUS % '0000000000000000')
    assert t.caps() == []


def test_cap_names_by_bit():
    assert transport_linux.cap_names('0000000000000001') == ['CAP_CHOWN']
    assert transport_linux.cap_names('0000000000201000') == ['CAP_NET_ADMIN', 'CAP_SYS_ADMIN']
    assert transport_linux.cap_names('0000010000000000') == ['CAP_CHECKPOINT_RESTORE']
    assert transport_linux.cap_names('0000800000000000') == ['CAP_47']


def test_caps_without_capeff_line_is_an_error(root):
    (root / 'proc/self/status').write_text('Name:\tx\n')
    with pytest.raises(TransportError):
        transport_linux.LinuxTransport(root=str(root)).caps()


@pytest.mark.skipif(transport_linux.LINUX, reason='the off-Linux answer')
def test_caps_off_linux_says_linux_is_needed():
    with pytest.raises(TransportError) as e:
        transport_linux.LinuxTransport().caps()
    assert e.value.errno == errno.EOPNOTSUPP and 'needs Linux' in e.value.message


def test_an_op_off_linux_says_to_run_it_on_linux(monkeypatch):
    # off Linux is the host, not the driver: unavailable (unsupported would say the driver cannot)
    monkeypatch.setattr(transport_linux, 'LINUX', False)
    from rtl8814au import ops
    from rtl8814au.manifest import load
    env = ops.Caller(load(), ops.REGISTRY, transport_linux.LinuxTransport()).call('ops.list', {})
    assert env['error']['code'] == 'unavailable' and 'needs Linux' in env['error']['message']
    assert 'Linux host of the adapter' in env['error']['hint'], env['error']['hint']


def test_off_linux_the_kernel_s_files_are_unavailable_never_an_unloaded_module(monkeypatch):
    # off Linux there is no /sys or /proc of a Linux kernel: driver.identity must not answer ok with loaded False
    monkeypatch.setattr(transport_linux, 'LINUX', False)
    from rtl8814au import ops
    from rtl8814au.manifest import load
    c = ops.Caller(load(), ops.REGISTRY, transport_linux.LinuxTransport())
    for op, args in (('driver.identity', {}), ('params.read', {}), ('adapter.list', {})):
        env = c.call(op, args)
        assert env['ok'] is False, (op, env)
        e = env['error']
        assert e['code'] == 'unavailable' and 'needs Linux' in e['message'] and sys.platform in e['message'], (op, e)
    t = transport_linux.LinuxTransport()
    for f in (lambda: t.read('/sys/module/x/version'), lambda: t.listdir('/proc/self'),
              lambda: t.realpath('/sys/class/ieee80211'), lambda: t.write('/sys/module/x/parameters/y', '1')):
        with pytest.raises(TransportError) as e:
            f()
        assert e.value.code == 'unavailable'


def test_off_linux_an_op_on_the_sdk_alone_still_answers(monkeypatch):
    monkeypatch.setattr(transport_linux, 'LINUX', False)
    from rtl8814au import ops
    from rtl8814au.manifest import load
    env = ops.Caller(load(), ops.REGISTRY, transport_linux.LinuxTransport()).call('manifest.get', {})
    assert env['ok'] is True and env['result']['rtw_api'], env


def test_a_root_other_than_slash_is_read_on_any_host(monkeypatch, root):
    # a recorded tree (tests, conformance replays) is plain files: off Linux it is still read
    monkeypatch.setattr(transport_linux, 'LINUX', False)
    (root / 'sys').mkdir(exist_ok=True)
    (root / 'sys/hello').write_text('x\n')
    assert transport_linux.LinuxTransport(root=str(root)).read('/sys/hello') == 'x\n'


def test_sample_is_the_capture_engines_sample(monkeypatch):
    # the one line joining monitor.sample to the engine on a real host: every argument passes through unchanged
    from rtl8814au import _capture
    seen = []

    def engine(ifname, max_frames, timeout_ms, payload=False):
        seen.append((ifname, max_frames, timeout_ms, payload))
        return seen
    monkeypatch.setattr(_capture, 'sample', engine)
    assert transport_linux.LinuxTransport().sample('wlan0', 5, 300, payload=True) is seen
    assert seen == [('wlan0', 5, 300, True)]


def test_scan_events_joins_the_scan_group_of_the_bound_nl80211_socket(monkeypatch):
    # on Linux: the family id and the "scan" group id come from the bound socket (pyroute2's GenericNetlinkSocket
    # sets prid and mcast_groups in bind, 0.9.1 and 0.9.7 alike) and pass to the subscription with the ifindex
    from rtl8814au import _nl80211
    monkeypatch.setattr(transport_linux, 'LINUX', True)
    bound = type('Bound', (), {'prid': 0x1c, 'mcast_groups': {'config': 1, 'scan': 5, 'mlme': 7}})()
    codec = object()
    nl = type('Nl', (), {'codec': codec, '_open': lambda self: bound})()
    made = []
    monkeypatch.setattr(_nl80211, 'ScanEvents', lambda *a: made.append(a) or made)
    t = transport_linux.LinuxTransport()
    t._nl = nl  # the socket _socket() made and keeps
    assert t.scan_events(7) is made
    assert made == [(codec, 0x1c, 5, 7)]
