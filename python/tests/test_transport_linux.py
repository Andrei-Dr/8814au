# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""transport_linux: the file half (sysfs, procfs, capabilities), over a temporary root on any OS."""
import errno
import os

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
