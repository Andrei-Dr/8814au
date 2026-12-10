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
                    (t.set_link, (1, True)), (t.ethtool_stats, ('lo',))):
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
    assert lo == {'ifindex': lo['ifindex'], 'up': lo['up']} and isinstance(lo['ifindex'], int)
    assert linux.link('no-such-if0') is None


def test_ethtool_stats_of_an_interface_without_them(linux):
    with pytest.raises(TransportError) as e:
        linux.ethtool_stats('lo')
    assert e.value.errno == errno.EOPNOTSUPP
    with pytest.raises(TransportError) as e:
        linux.ethtool_stats('no-such-if0')
    assert e.value.errno == errno.ENODEV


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
    assert seen == [('genl', {'ext_ack': True}), ('rtnl', {'ext_ack': True}), ('rtnl', {'ext_ack': True})]
