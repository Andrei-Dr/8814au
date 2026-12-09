# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""conformance/linux.capture: the raw packet socket is closed on every way out, an interrupt included."""
import dis
import types
import unittest
from unittest import mock

from rtl8814au.conformance import linux


class Timeout(OSError):
    pass


class FakeSocket:
    """A packet socket that hands out FRAMES, then raises AFTER (a timeout ends the capture; anything else is an
    exception from inside the loop)."""

    def __init__(self, frames, after):
        self.frames, self.after, self.closed, self.bound = list(frames), after, 0, None

    def bind(self, addr):
        self.bound = addr

    def settimeout(self, t):
        pass

    def recv_into(self, buf, n, flags):
        if not self.frames:
            raise self.after
        f = self.frames.pop(0)
        buf[:len(f)] = f
        return len(f)

    def close(self):
        self.closed += 1


def fake_socket_module(sock):
    return types.SimpleNamespace(AF_PACKET=17, SOCK_RAW=3, MSG_TRUNC=0x20, timeout=Timeout,
                                 htons=lambda v: v, socket=lambda *a: sock)


class Capture(unittest.TestCase):
    def run_capture(self, sock, max_frames=8):
        with mock.patch.object(linux, 'socket', fake_socket_module(sock)):
            return linux.capture('mon0', max_frames, 5.0)

    def test_frames_until_the_timeout_and_the_socket_is_closed(self):
        sock = FakeSocket([b'\x00' * 30, b'\x01' * 40], Timeout())
        got = self.run_capture(sock)
        self.assertEqual([(f, n) for f, n, _ in got], [(b'\x00' * 30, 30), (b'\x01' * 40, 40)])
        self.assertEqual((sock.closed, sock.bound), (1, ('mon0', linux.ETH_P_ALL)))

    def test_an_interrupt_in_the_loop_still_closes_the_socket(self):
        sock = FakeSocket([b'\x00' * 30], KeyboardInterrupt())
        with self.assertRaises(KeyboardInterrupt):
            self.run_capture(sock)
        self.assertEqual(sock.closed, 1)

    def test_no_loop_inside_the_guarded_block(self):
        """On CPython 3.12 and 3.13 the closing jump of a loop inside a try/finally is outside the try's exception
        table entry: an interrupt that lands on it skips the finally, and the socket stays open. capture's own code
        therefore has no backward jump; its loop is a function called from the try."""
        back = [i for i in dis.get_instructions(linux.capture)
                if i.opcode in dis.hasjrel + dis.hasjabs and isinstance(i.argval, int) and i.argval < i.offset]
        self.assertEqual(back, [])


if __name__ == '__main__':
    unittest.main()
