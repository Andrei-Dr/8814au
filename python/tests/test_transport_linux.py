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


def test_frame_tx_joins_the_mlme_group_of_the_bound_nl80211_socket(monkeypatch):
    # on Linux: the frame transmit socket is one of its own, joined to the "mlme" group whose id comes from the
    # bound socket, as scan_events takes the "scan" one
    from rtl8814au import _nl80211
    monkeypatch.setattr(transport_linux, 'LINUX', True)
    bound = type('Bound', (), {'prid': 0x1c, 'mcast_groups': {'config': 1, 'scan': 5, 'mlme': 7}})()
    codec = object()
    nl = type('Nl', (), {'codec': codec, '_open': lambda self: bound})()
    made = []
    monkeypatch.setattr(_nl80211, 'FrameTx', lambda *a: made.append(a) or made)
    t = transport_linux.LinuxTransport()
    t._nl = nl
    assert t.frame_tx() is made
    assert made == [(codec, 0x1c, 7)]


# ---- monitor.inject's socket, on a scripted AF_PACKET world (runs on any host) --------------------

class FakePacket(object):
    """A sys.modules swap for socket and select tight enough for inject(): every call lands in EVENTS in
    order; the first sends raise ERRORS (each an OSError), the rest succeed; a setsockopt of the qdisc-bypass
    option raises BYPASS_ERRNO when one is given."""

    AF_PACKET = 17
    SOCK_RAW = 3

    def __init__(self, errors=(), bypass_errno=None, setblocking_errno=None):
        self.errors, self.events, self.bypass_errno = list(errors), [], bypass_errno
        self.setblocking_errno = setblocking_errno

    def htons(self, x):
        return x

    def socket(self, family, type_, proto):
        self.events.append(('socket', family, type_, proto))
        return self

    def bind(self, addr):
        self.events.append(('bind', addr))

    def setsockopt(self, level, opt, val):
        self.events.append(('setsockopt', level, opt, val))
        if self.bypass_errno is not None and (level, opt) == (263, 20):
            raise OSError(self.bypass_errno, os.strerror(self.bypass_errno))

    def setblocking(self, flag):
        self.events.append(('setblocking', flag))
        if self.setblocking_errno is not None:
            raise OSError(self.setblocking_errno, os.strerror(self.setblocking_errno))

    def send(self, buf):
        self.events.append(('send', buf))
        if self.errors:
            raise self.errors.pop(0)
        return len(buf)

    def close(self):
        self.events.append(('close',))

    def register(self, sock, flags):
        self.events.append(('register', flags))

    def poll(self, ms):
        self.events.append(('poll', ms))
        return []


def patch_packet(monkeypatch, fake):
    import types
    monkeypatch.setitem(sys.modules, 'socket', fake)
    monkeypatch.setitem(sys.modules, 'select', types.SimpleNamespace(poll=lambda: fake, POLLOUT=4))
    monkeypatch.setattr(transport_linux, 'LINUX', True)


INJECT_BUF = b'\0\0\x08\0\0\0\0\0' + b'f' * 24     # an empty radiotap header and a 24-byte frame


def _again():
    return BlockingIOError(errno.EAGAIN, os.strerror(errno.EAGAIN))


def test_the_inject_socket_is_made_nonblocking_before_anything_can_block(monkeypatch):
    # a monitor interface with its qdisc can block a blocking send in the kernel past the deadline: the
    # socket must answer EAGAIN instead, which the loop already waits out with real, bounded waits
    fake = FakePacket(errors=[_again(), _again()])
    patch_packet(monkeypatch, fake)
    import time
    res = transport_linux.LinuxTransport().inject('wlan0', [INJECT_BUF], 1, 0, time.monotonic() + 5)
    assert fake.events[0][0] == 'socket'
    assert fake.events[1] == ('setblocking', False)                  # right after creating it: never blocking
    assert fake.events.index(('setblocking', False)) < fake.events.index(('send', INJECT_BUF))
    assert not [e for e in fake.events if e[0] == 'poll']  # the wait is the clock's, not a poll that is always ready
    assert res['sent'] == 1 and res['backpressure_waits'] == 2


def test_the_inject_socket_receives_nothing(monkeypatch):
    # a send-only packet socket uses protocol 0 (packet(7)): with ETH_P_ALL the kernel would copy every
    # frame the monitor hears into a queue nobody reads for the whole call
    fake = FakePacket()
    patch_packet(monkeypatch, fake)
    import time
    transport_linux.LinuxTransport().inject('wlan0', [INJECT_BUF], 1, 0, time.monotonic() + 5)
    assert fake.events[0] == ('socket', FakePacket.AF_PACKET, FakePacket.SOCK_RAW, 0)
    assert ('bind', ('wlan0', 0)) in fake.events


class ScriptedClock(object):
    """A sys.modules swap for the time module: monotonic answers the script's clock and sleep moves it."""

    def __init__(self):
        self.now, self.sleeps = 0.0, []

    def monotonic(self):
        return self.now

    def sleep(self, s):
        self.sleeps.append(s)
        self.now += s


def test_a_backpressure_wait_through_the_real_socket_path_is_a_real_wait(monkeypatch):
    # POLLOUT on a packet socket is ready whenever the socket's own send buffer has room
    # (af_packet's packet_poll ORs in datagram_poll), which is true even while the driver's transmit pool
    # is dry: a poll-based wait returns at once and collapses the advertised 10 ms absorption window to a
    # spin. The wait is the clock's, and the loop caps it at the deadline.
    cl = ScriptedClock()
    fake = FakePacket(errors=[_again(), _again()])
    patch_packet(monkeypatch, fake)
    monkeypatch.setitem(sys.modules, 'time', cl)
    res = transport_linux.LinuxTransport().inject('wlan0', [INJECT_BUF], 1, 0, 5.0)
    assert cl.sleeps == pytest.approx([0.01, 0.01])          # two real 10 ms waits through a full pool
    assert [e for e in fake.events if e[0] == 'poll'] == []  # nothing was spun on a poll that is always ready
    assert res['sent'] == 1 and res['backpressure_waits'] == 2


BYPASS_ASK = ('setsockopt', 263, 20, 1)     # SOL_PACKET, PACKET_QDISC_BYPASS, the int 1


def test_the_inject_socket_asks_the_kernel_to_bypass_the_qdisc(monkeypatch):
    # PACKET_QDISC_BYPASS pushes the frames this socket sends straight to the driver, past the qdisc: it is
    # asked for right after the socket exists, and the answer says whether the kernel took it
    fake = FakePacket()
    patch_packet(monkeypatch, fake)
    import time
    res = transport_linux.LinuxTransport().inject('wlan0', [INJECT_BUF], 1, 0, time.monotonic() + 5)
    assert BYPASS_ASK in fake.events
    assert fake.events.index(BYPASS_ASK) < fake.events.index(('bind', ('wlan0', 0)))    # right after creation
    assert res['qdisc_bypass'] is True
    assert res['sent'] == 1


def test_a_kernel_that_does_not_know_the_bypass_still_sends(monkeypatch):
    # ENOPROTOOPT is an old kernel's "no such option": not an error, the frames only go through the qdisc
    fake = FakePacket(bypass_errno=errno.ENOPROTOOPT)
    patch_packet(monkeypatch, fake)
    import time
    res = transport_linux.LinuxTransport().inject('wlan0', [INJECT_BUF], 1, 0, time.monotonic() + 5)
    assert BYPASS_ASK in fake.events
    assert res['qdisc_bypass'] is False and res['sent'] == 1


def test_a_socket_that_fails_after_its_fd_is_born_is_closed_anyway(monkeypatch):
    # F-FD-RACE: the fd was born at the socket() line, but the close owned it only from a later try block:
    # an OSError from setblocking - the fcntl of O_NONBLOCK, an ENOMEM-class raise between the two - left
    # the fd of a socket nobody will ever use. From the fd's birth to the finally that closes it, every
    # refusal closes first, the way a refused bypass already did.
    fake = FakePacket(setblocking_errno=errno.ENOMEM)
    patch_packet(monkeypatch, fake)
    import time
    with pytest.raises(TransportError) as e:
        transport_linux.LinuxTransport().inject('wlan0', [INJECT_BUF], 1, 0, time.monotonic() + 5)
    assert e.value.errno == errno.ENOMEM
    assert fake.events == [('socket', 17, 3, 0), ('setblocking', False), ('close',)], fake.events


def test_any_other_refusal_of_the_bypass_is_the_kernels_answer(monkeypatch):
    # a refusal that is not "no such option" says something is wrong with this socket: it ends the call
    # before anything was sent, and the socket is closed
    fake = FakePacket(bypass_errno=errno.EPERM)
    patch_packet(monkeypatch, fake)
    import time
    with pytest.raises(TransportError) as e:
        transport_linux.LinuxTransport().inject('wlan0', [INJECT_BUF], 1, 0, time.monotonic() + 5)
    assert e.value.errno == errno.EPERM
    assert ('send', INJECT_BUF) not in fake.events
    assert fake.events[-1] == ('close',)
