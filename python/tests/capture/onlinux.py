# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Tests that need the Linux kernel, or a packet socket on it: skipped where they cannot run, and failed there
when a gate forbids skipping.

    RTL8814AU_REQUIRE_LINUX=1      a test that needs Linux fails elsewhere instead of skipping
    RTL8814AU_REQUIRE_NET_RAW=1    a test that needs a packet socket fails without CAP_NET_RAW instead of
                                   skipping (in a container the capability belongs to root: a gate that runs
                                   as another user has none, and says so by not setting this)
"""
import errno
import functools
import mmap
import os
import socket
import struct
import sys

LINUX = sys.platform.startswith('linux')


def linux_only(test):
    @functools.wraps(test)
    def run(self):
        if not LINUX:
            if os.environ.get('RTL8814AU_REQUIRE_LINUX') == '1':
                self.fail('this test needs Linux, and RTL8814AU_REQUIRE_LINUX=1 forbids skipping it')
            self.skipTest('needs Linux: the kernel is the oracle')
        return test(self)
    return run


def packet_socket(test):
    """A test on a real packet ring: Linux, the right to open a packet socket, and a TPACKET_V3 ring on it."""
    @functools.wraps(test)
    def run(self):
        try:
            sock = socket.socket(socket.AF_PACKET, socket.SOCK_RAW, 0)
        except PermissionError:
            if os.environ.get('RTL8814AU_REQUIRE_NET_RAW') == '1':
                self.fail('this test needs CAP_NET_RAW, and RTL8814AU_REQUIRE_NET_RAW=1 forbids skipping it')
            self.skipTest('needs CAP_NET_RAW: a packet socket is the oracle')
        try:
            refused = _no_ring(sock)
        finally:
            sock.close()
        if refused is not None:
            if os.environ.get('RTL8814AU_REQUIRE_NET_RAW') == '1':
                self.fail('%s, and RTL8814AU_REQUIRE_NET_RAW=1 forbids skipping this test' % refused)
            self.skipTest(refused)
        return test(self)
    return linux_only(run)


SOL_PACKET, PACKET_RX_RING, PACKET_VERSION, TPACKET_V3 = 263, 5, 10, 2
# the smallest ring: one block of one page (the kernel wants whole pages), one frame; struct tpacket_req3
_SMALLEST_RING = struct.pack('=IIIIIII', mmap.PAGESIZE, 1, mmap.PAGESIZE, 1, 10, 0, 0)


def _no_ring(sock):
    """Why this packet socket has no TPACKET_V3 ring, or None when it has one. An emulated system call layer
    (qemu-user, as cibuildwheel runs the armv7l tests) opens the socket and refuses the ring's options with
    ENOPROTOOPT; so can a kernel built without the ring. The errnos are the ones the capture engine itself
    reads as "no ring here" (backend.py); any other refusal is raised."""
    for name, value, what, none in (
            (PACKET_VERSION, TPACKET_V3, 'version TPACKET_V3', (errno.EINVAL, errno.ENOPROTOOPT)),
            (PACKET_RX_RING, _SMALLEST_RING, 'receive ring', (errno.ENOPROTOOPT,))):
        try:
            sock.setsockopt(SOL_PACKET, name, value)
        except OSError as error:
            if error.errno in none:
                return 'needs a TPACKET_V3 packet ring: the packet socket here refuses its %s (%s)' % (
                    what, os.strerror(error.errno))
            raise
    return None
