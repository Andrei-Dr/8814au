# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Tests that need the Linux kernel, or a packet socket on it: skipped where they cannot run, and failed there
when a gate forbids skipping.

    RTL8814AU_REQUIRE_LINUX=1      a test that needs Linux fails elsewhere instead of skipping
    RTL8814AU_REQUIRE_NET_RAW=1    a test that needs a packet socket fails without CAP_NET_RAW instead of
                                   skipping (in a container the capability belongs to root: a gate that runs
                                   as another user has none, and says so by not setting this)
"""
import functools
import os
import socket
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
    """A test on a real packet ring: Linux, and the right to open a packet socket."""
    @functools.wraps(test)
    def run(self):
        try:
            socket.socket(socket.AF_PACKET, socket.SOCK_RAW, 0).close()
        except PermissionError:
            if os.environ.get('RTL8814AU_REQUIRE_NET_RAW') == '1':
                self.fail('this test needs CAP_NET_RAW, and RTL8814AU_REQUIRE_NET_RAW=1 forbids skipping it')
            self.skipTest('needs CAP_NET_RAW: a packet socket is the oracle')
        return test(self)
    return linux_only(run)
