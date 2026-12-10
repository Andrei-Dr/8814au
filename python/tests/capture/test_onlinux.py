# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The gate of the tests on a real packet ring (onlinux.packet_socket), against a fake socket module: a test
runs where the ring can be had, skips where it cannot, and fails instead where a gate forbids skipping.

A packet socket that opens is not yet a ring: a system call layer that emulates another CPU (qemu-user, as
cibuildwheel runs the armv7l tests) opens the socket and then refuses the ring's options with ENOPROTOOPT."""
import errno
import os
import unittest

import onlinux


class FakeSocket(object):
    def __init__(self, refuse):
        self.refuse = refuse

    def setsockopt(self, level, name, value):
        if name in self.refuse:
            raise OSError(errno.ENOPROTOOPT, os.strerror(errno.ENOPROTOOPT))

    def close(self):
        pass


class FakeModule(object):
    AF_PACKET, SOCK_RAW = 17, 3

    def __init__(self, refuse=(), opens=True):
        self.refuse, self.opens, self.made = refuse, opens, 0

    def socket(self, family, kind, proto):
        if not self.opens:
            raise PermissionError(errno.EPERM, os.strerror(errno.EPERM))
        self.made += 1
        return FakeSocket(self.refuse)


class TheGate(unittest.TestCase):
    def outcome(self, module, require=None):
        ran = []

        class Case(unittest.TestCase):
            @onlinux.packet_socket
            def test_it(self):
                ran.append(1)
        saved = onlinux.socket, onlinux.LINUX, os.environ.get('RTL8814AU_REQUIRE_NET_RAW')
        onlinux.socket, onlinux.LINUX = module, True
        if require is None:
            os.environ.pop('RTL8814AU_REQUIRE_NET_RAW', None)
        else:
            os.environ['RTL8814AU_REQUIRE_NET_RAW'] = require
        try:
            result = unittest.TestResult()
            Case('test_it').run(result)
        finally:
            onlinux.socket, onlinux.LINUX = saved[:2]
            if saved[2] is None:
                os.environ.pop('RTL8814AU_REQUIRE_NET_RAW', None)
            else:
                os.environ['RTL8814AU_REQUIRE_NET_RAW'] = saved[2]
        return (bool(ran), [why for _, why in result.skipped], len(result.failures))

    def test_a_ring_that_can_be_had_runs_the_test(self):
        self.assertEqual(self.outcome(FakeModule()), (True, [], 0))

    def test_a_socket_whose_ring_version_is_refused_skips_with_the_reason(self):
        ran, skipped, failed = self.outcome(FakeModule(refuse=(onlinux.PACKET_VERSION,)))
        self.assertEqual((ran, failed), (False, 0))
        self.assertEqual(len(skipped), 1)
        self.assertIn('TPACKET_V3', skipped[0])

    def test_a_socket_whose_ring_is_refused_skips_too(self):
        ran, skipped, failed = self.outcome(FakeModule(refuse=(onlinux.PACKET_RX_RING,)))
        self.assertEqual((ran, len(skipped), failed), (False, 1, 0))

    def test_a_gate_that_requires_the_ring_fails_instead(self):
        self.assertEqual(self.outcome(FakeModule(refuse=(onlinux.PACKET_VERSION,)), require='1'), (False, [], 1))

    def test_no_right_to_a_packet_socket_still_skips_or_fails_as_before(self):
        ran, skipped, failed = self.outcome(FakeModule(opens=False))
        self.assertEqual((ran, failed), (False, 0))
        self.assertIn('CAP_NET_RAW', skipped[0])
        self.assertEqual(self.outcome(FakeModule(opens=False), require='1'), (False, [], 1))


if __name__ == '__main__':
    unittest.main()
