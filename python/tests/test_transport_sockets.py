# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The socket halves of LinuxTransport: nl80211 (pyroute2's generic netlink socket with our message class),
rtnetlink links and ethtool statistics. On Linux against the running kernel (read-only, no capabilities); off
Linux they answer "not supported" as an error, never an exception. RTL8814AU_REQUIRE_LINUX=1 turns a skip for
want of Linux into a failure (the Linux gate sets it)."""
import errno
import os
import sys

import pytest

from rtl8814au import _nl80211
from rtl8814au.manifest import load
from rtl8814au.transport import TransportError
from rtl8814au.transport_linux import LinuxTransport

LINUX = sys.platform.startswith('linux')


@pytest.fixture
def linux():
    if not LINUX:
        if os.environ.get('RTL8814AU_REQUIRE_LINUX') == '1':
            pytest.fail('this test needs Linux and RTL8814AU_REQUIRE_LINUX=1 forbids the skip')
        pytest.skip('needs Linux')
    t = LinuxTransport()
    yield t
    t.close()


def test_off_linux_the_sockets_are_an_error_not_an_exception():
    if LINUX:
        pytest.skip('runs off Linux')
    t = LinuxTransport()
    for f, args in ((t.nl80211, ('NL80211_CMD_GET_PROTOCOL_FEATURES',)), (t.link, ('lo',)),
                    (t.set_link, (1, True)), (t.set_address, (1, '02:00:00:00:00:01')),
                    (t.scan_events, (1,)), (t.frame_tx, ()), (t.ethtool_stats, ('lo',)),
                    (t.ethtool_drvinfo, ('lo',))):
        with pytest.raises(TransportError) as e:
            f(*args)
        assert e.value.errno == errno.EOPNOTSUPP and 'Linux' in e.value.message


def test_nl80211_protocol_features(linux):
    replies = linux.nl80211('NL80211_CMD_GET_PROTOCOL_FEATURES')
    assert len(replies) == 1 and replies[0]['cmd'] == 'NL80211_CMD_GET_PROTOCOL_FEATURES'
    assert isinstance(replies[0]['attrs']['NL80211_ATTR_PROTOCOL_FEATURES'], int)


def test_nl80211_dumps_decode_to_the_codec_contract(linux):
    for msg in linux.nl80211('NL80211_CMD_GET_WIPHY', {'NL80211_ATTR_SPLIT_WIPHY_DUMP': True}, dump=True):
        assert msg['cmd'] == 'NL80211_CMD_NEW_WIPHY' and isinstance(msg['attrs']['NL80211_ATTR_WIPHY'], int)
    for msg in linux.nl80211('NL80211_CMD_GET_INTERFACE', {}, dump=True):
        assert isinstance(msg['attrs']['NL80211_ATTR_IFNAME'], str)


def test_nl80211_kernel_error_is_a_transport_error(linux):
    with pytest.raises(TransportError) as e:
        linux.nl80211('NL80211_CMD_GET_INTERFACE', {'NL80211_ATTR_IFINDEX': 0x7ffffff0})
    assert e.value.errno == errno.ENODEV


def test_rtnl_link_of_loopback(linux):
    lo = linux.link('lo')
    assert sorted(lo) == ['ifindex', 'max_mtu', 'mtu', 'up']
    assert isinstance(lo['ifindex'], int) and isinstance(lo['mtu'], int)
    assert lo['max_mtu'] is None or isinstance(lo['max_mtu'], int)
    assert linux.link('no-such-if0') is None


def test_link_view_carries_the_device_maximum_the_kernel_reports(monkeypatch):
    # IFLA_MAX_MTU of the link dump (pyroute2's name for it) is the device maximum: the view carries it as
    # max_mtu; a kernel that does not report it answers None, never a hardcoded guess
    import pyroute2
    from rtl8814au import _rtnl

    class Msg(dict):
        def __init__(self, flags, **attrs):
            dict.__init__(self, flags=flags)
            self.attrs = attrs

        def get_attr(self, name):
            return self.attrs.get(name)

    dumps = {}

    class Ipr(object):
        def __init__(self, *a, **kw):
            pass

        def __enter__(self):
            return self

        def __exit__(self, *a):
            return False

        def link_lookup(self, ifname=None):
            return [7]

        def get_links(self, idx):
            return [dumps[idx]]

    monkeypatch.setattr(pyroute2, 'IPRoute', Ipr)
    dumps[7] = Msg(0, IFLA_MTU=1500, IFLA_MAX_MTU=2304)
    assert _rtnl.link('wlan0') == {'ifindex': 7, 'up': False, 'mtu': 1500, 'max_mtu': 2304}
    dumps[7] = Msg(0, IFLA_MTU=1500)
    assert _rtnl.link('wlan0') == {'ifindex': 7, 'up': False, 'mtu': 1500, 'max_mtu': None}


def test_ethtool_stats_of_an_interface_without_them(linux):
    with pytest.raises(TransportError) as e:
        linux.ethtool_stats('lo')
    assert e.value.errno == errno.EOPNOTSUPP
    with pytest.raises(TransportError) as e:
        linux.ethtool_stats('no-such-if0')
    assert e.value.errno == errno.ENODEV


def _cycles_left(call, rounds=20):
    """The objects only the garbage collector can free that ROUNDS calls of CALL leave behind."""
    import gc
    for _ in range(3):
        call()
    gc.collect()
    gc.disable()
    try:
        for _ in range(rounds):
            call()
        return gc.collect()
    finally:
        gc.enable()


def test_ethtool_stats_leave_no_reference_cycles(linux):
    # the capture engine reads the statistics at every open and close, so a read leaves nothing for the
    # collector, whether the interface has statistics, has none or is gone (pyroute2's own readers build a
    # ctypes class per call: 15 cyclic objects per refused read, 29 per read that answers)
    def reader(ifname):
        def call():
            try:
                linux.ethtool_stats(ifname)
            except TransportError as e:
                assert e.errno in (errno.EOPNOTSUPP, errno.ENODEV), e
        return call
    for ifname in ['lo', 'no-such-if0'] + sorted(os.listdir('/sys/class/net')):
        assert _cycles_left(reader(ifname)) == 0, ifname


def test_ethtool_stats_of_this_host_are_the_names_pyroute2_reads(linux):
    from pyroute2.ethtool.ioctl import IoctlEthtool
    seen = 0
    for ifname in sorted(os.listdir('/sys/class/net')):
        try:
            names, values = linux.ethtool_stats(ifname)
        except TransportError as e:
            assert e.errno in (errno.EOPNOTSUPP, errno.ENODEV), e
            continue
        seen += 1
        assert len(names) == len(values) and all(isinstance(n, str) and n and '\0' not in n for n in names)
        assert all(isinstance(v, int) and 0 <= v < 1 << 64 for v in values)
        e = IoctlEthtool(ifname)
        try:
            assert names == [n for n, _ in e.get_statistics()], ifname
        finally:
            e.close()
    if not seen:
        pytest.skip('no interface of this host has ethtool statistics')


def test_ethtool_stats_answers_parse():
    import struct

    from rtl8814au import _ethtool
    # GSSET_INFO: the mask says whether the interface has the set, the first length word is its length
    assert _ethtool.parse_sset_info(struct.pack('=IIQI', 0x37, 0, 1 << 1, 3)) == 3
    assert _ethtool.parse_sset_info(struct.pack('=IIQI', 0x37, 0, 1 << 1, 0)) == 0
    assert _ethtool.parse_sset_info(struct.pack('=IIQI', 0x37, 0, 0, 0)) is None
    # GSTRINGS: NUL-padded names of 32 bytes; a full one has no terminator, what follows a NUL is not the name
    names = [b'rx_packets', b'x' * 32, b'tx\0junk']
    raw = struct.pack('=III', 0x1b, 1, 3) + b''.join(n + b'\0' * (32 - len(n)) for n in names)
    assert _ethtool.parse_gstrings(raw, 3) == ['rx_packets', 'x' * 32, 'tx']
    assert _ethtool.parse_gstrings(struct.pack('=III', 0x1b, 1, 0), 0) == []
    # GSTATS: n_stats, then the 64-bit values
    assert _ethtool.parse_gstats(struct.pack('=II3Q', 0x1d, 3, 1, (1 << 64) - 1, 0), 3) == [1, (1 << 64) - 1, 0]
    # the kernel writes the count it used: one that moved between the requests is refused, never misread
    for raw, parse in ((struct.pack('=III', 0x1b, 1, 2) + b'\0' * 96, _ethtool.parse_gstrings),
                       (struct.pack('=II3Q', 0x1d, 2, 1, 2, 3), _ethtool.parse_gstats)):
        with pytest.raises(TransportError) as e:
            parse(raw, 3)
        assert e.value.errno == errno.EIO


def test_ethtool_drvinfo_of_an_interface_that_is_gone(linux):
    with pytest.raises(TransportError) as e:
        linux.ethtool_drvinfo('no-such-if0')
    assert e.value.errno == errno.ENODEV


def test_ethtool_drvinfo_of_this_host_is_texts(linux):
    # whichever interface of this host has driver information (loopback has none on most kernels)
    seen = 0
    for ifname in os.listdir('/sys/class/net'):
        try:
            info = linux.ethtool_drvinfo(ifname)
        except TransportError as e:
            assert e.errno in (errno.EOPNOTSUPP, errno.ENODEV), e
            continue
        seen += 1
        assert sorted(info) == ['bus_info', 'driver', 'fw_version', 'version']
        assert all(isinstance(v, str) and '\0' not in v for v in info.values()) and info['driver']
    if not seen:
        pytest.skip('no interface of this host has ethtool driver information')


def test_drvinfo_texts_end_at_their_first_nul():
    from rtl8814au import _ethtool

    def field(text, size):
        return text.encode() + b'\0' * (size - len(text))
    raw = (b'\x03\0\0\0' + field('rtl8814au', 32) + field('v5.8.5.1', 32) + field('33.1', 32)
           + field('2-1:1.0', 32) + field('rom', 32) + b'\0' * 12 + b'\x01\0\0\0' * 5)
    assert len(raw) == _ethtool.DRVINFO_SIZE == 196
    assert _ethtool.parse_drvinfo(raw) == {'driver': 'rtl8814au', 'version': 'v5.8.5.1', 'fw_version': '33.1',
                                           'bus_info': '2-1:1.0'}
    # a field the driver left empty is '', a full one has no terminator, and what follows a NUL is not text
    raw = (b'\x03\0\0\0' + b'd' * 32 + field('', 32) + b'33.1\0junk' + b'\0' * 23 + field('', 32)
           + field('', 32) + b'\0' * 32)
    assert _ethtool.parse_drvinfo(raw) == {'driver': 'd' * 32, 'version': '', 'fw_version': '33.1', 'bus_info': ''}


def test_codec_finish_is_decode():
    from rtl8814au._nl80211 import Codec
    c = Codec(load())
    raw = c.encode('NL80211_CMD_SET_INTERFACE', {'NL80211_ATTR_IFINDEX': 7, 'NL80211_ATTR_IFTYPE': 6,
                                                 'NL80211_ATTR_MNTR_FLAGS': ['NL80211_MNTR_FLAG_FCSFAIL']})
    msg = c.msg(raw)
    msg.decode()
    assert c.finish(msg) == c.decode(raw)


def test_the_sockets_ask_the_kernel_for_extended_acks(monkeypatch):
    # pyroute2 sets NETLINK_EXT_ACK only when asked; without it error.extack can never be filled
    import pyroute2
    import pyroute2.netlink.generic as generic
    from rtl8814au import _rtnl
    seen = []

    class Sock(object):
        def __init__(self, *a, **kw):
            seen.append(('genl', kw))

        def bind(self, *a, **kw):
            raise RuntimeError('stop here')

        def close(self):
            pass

    class Ipr(object):
        def __init__(self, *a, **kw):
            seen.append(('rtnl', kw))
            raise RuntimeError('stop here')

    monkeypatch.setattr(generic, 'GenericNetlinkSocket', Sock)
    monkeypatch.setattr(pyroute2, 'IPRoute', Ipr)
    with pytest.raises(RuntimeError):
        _nl80211.Socket(_nl80211.Codec(load()))._open()
    with pytest.raises(RuntimeError):
        _rtnl.link('lo')
    with pytest.raises(RuntimeError):
        _rtnl.set_link(1, True)
    with pytest.raises(RuntimeError):
        _rtnl.set_address(1, '02:00:00:00:00:01')
    assert seen == [('genl', {'ext_ack': True})] + [('rtnl', {'ext_ack': True})] * 3


def test_set_address_asks_rtnetlink_for_the_address_and_maps_its_error(monkeypatch):
    # ip link set IF address MAC: RTM_NEWLINK with IFLA_ADDRESS; a refusal is the kernel's errno, not an exception
    import pyroute2
    from pyroute2.netlink.exceptions import NetlinkError
    from rtl8814au import _rtnl
    calls = []

    class Ipr(object):
        refuse = None

        def __init__(self, *a, **kw):
            pass

        def __enter__(self):
            return self

        def __exit__(self, *a):
            return False

        def link(self, *a, **kw):
            calls.append((a, kw))
            if Ipr.refuse:
                raise NetlinkError(Ipr.refuse, 'Operation not permitted')

    monkeypatch.setattr(pyroute2, 'IPRoute', Ipr)
    assert _rtnl.set_address(9, '02:00:00:00:00:01') is None
    assert calls == [(('set',), {'index': 9, 'address': '02:00:00:00:00:01'})]
    Ipr.refuse = errno.EPERM
    with pytest.raises(TransportError) as e:
        _rtnl.set_address(9, '02:00:00:00:00:01')
    assert e.value.errno == errno.EPERM
