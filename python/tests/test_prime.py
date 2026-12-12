# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The session prime (prime.py) over the fake transport: who controls each interface, read from the daemons'
control sockets in their default directories (op_ctrl's), and the block the discovery calls render."""
import errno
import sys

sys.path.insert(0, __file__.rsplit('/', 1)[0])
import fake  # noqa: E402
from rtl8814au import ops, prime  # noqa: E402
from rtl8814au.manifest import load  # noqa: E402
from rtl8814au.op_ctrl import HOSTAPD_DIR, SUPPLICANT_DIR  # noqa: E402
from rtl8814au.transport import TransportError  # noqa: E402

M = load()
UNKNOWN = ('unknown (no wpa_supplicant or hostapd control socket in their default directories; see the ownership '
           'reference)')


def sockets(w, directory, *names):
    """W whose DIRECTORY holds a control socket per name (the fake's file model lists them)."""
    for n in names:
        w['files'][directory + '/' + n] = ''
    return w


class Unreadable(fake.FakeTransport):
    """The fake whose listdir of DENIED raises what the Linux transport raises on EACCES."""

    def __init__(self, w, denied):
        fake.FakeTransport.__init__(self, w)
        self.denied = denied

    def listdir(self, path):
        if path == self.denied:
            raise TransportError(errno.EACCES, '%s: Permission denied' % path)
        return fake.FakeTransport.listdir(self, path)


def owners(w, transport=None):
    return prime.owners(transport or fake.FakeTransport(w))


# ---- who controls an interface: the daemons' control sockets ----

def test_a_supplicant_socket_names_wpa_supplicant():
    w, _, ifname = fake.with_second_adapter(fake.world())
    assert owners(sockets(w, SUPPLICANT_DIR, ifname))(ifname) == 'wpa_supplicant (control socket)'


def test_a_hostapd_socket_names_hostapd():
    w, _, ifname = fake.with_second_adapter(fake.world())
    assert owners(sockets(w, HOSTAPD_DIR, ifname))(ifname) == 'hostapd (control socket)'


def test_both_sockets_name_both_daemons():
    w, _, ifname = fake.with_second_adapter(fake.world())
    w = sockets(sockets(w, SUPPLICANT_DIR, ifname), HOSTAPD_DIR, ifname)
    assert owners(w)(ifname) == 'wpa_supplicant and hostapd (control sockets)'


def test_no_socket_directory_reads_unknown_and_says_where_it_looked():
    w, _, ifname = fake.with_second_adapter(fake.world())
    t = fake.FakeTransport(w)
    assert t.listdir(SUPPLICANT_DIR) is None and t.listdir(HOSTAPD_DIR) is None
    assert owners(w)(ifname) == UNKNOWN


def test_an_unreadable_supplicant_directory_reads_unknown_and_still_names_hostapd():
    w, _, ifname = fake.with_second_adapter(fake.world())
    denied = 'unknown (/run/wpa_supplicant is not readable by this process)'
    assert owners(w, Unreadable(w, SUPPLICANT_DIR))(ifname) == denied
    w = sockets(w, HOSTAPD_DIR, ifname)
    assert owners(w, Unreadable(w, SUPPLICANT_DIR))(ifname) == 'hostapd (control socket); ' + denied


def test_a_socket_is_matched_by_the_exact_interface_name_never_a_prefix():
    w, _, ifname = fake.with_second_adapter(fake.world())
    assert ifname == 'wlan1'
    assert owners(sockets(w, SUPPLICANT_DIR, 'wlan10'))(ifname) == UNKNOWN


def test_the_probe_reads_each_directory_once_through_the_transport():
    w, _, ifname = fake.with_second_adapter(fake.world())
    t = fake.FakeTransport(w)
    of = prime.owners(t)
    of(ifname), of('wlan0')
    assert [c for c in t.calls if c[1] in (SUPPLICANT_DIR, HOSTAPD_DIR)] == [
        ('sysfs', SUPPLICANT_DIR), ('sysfs', HOSTAPD_DIR)]
