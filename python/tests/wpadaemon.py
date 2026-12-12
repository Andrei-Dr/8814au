# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""A fake wpa_supplicant / hostapd control interface for the tests: a unix datagram socket served by a thread.

It speaks the wpa_ctrl protocol as the daemons do (ctrl_iface_unix.c): each datagram from a client is one command,
the reply goes back to the client's own address, ATTACH makes the client a monitor that gets the unsolicited events
("<N>TEXT") the test pushes. HANDLER maps a command to its reply text, or None for no reply (a daemon that hangs).
"""
import errno as _errno
import os
import shutil
import socket
import tempfile
import threading
import time


def short_dir():
    """A private directory with a short path: sun_path holds 104 bytes on macOS (108 on Linux)."""
    return tempfile.mkdtemp(prefix='wpad-', dir='/tmp')


# wpa_supplicant/ctrl_iface.h CTRL_IFACE_MAX_LEN: the daemon receives one command into this many bytes
# plus the NUL, and a longer datagram is dropped unread and unanswered (wpa_supplicant/ctrl_iface_unix.c)
CMD_MAX = 8192


class Daemon(object):
    def __init__(self, handler, ifname='wlan0'):
        self.dir = short_dir()
        self.path = os.path.join(self.dir, ifname)
        self.handler = handler
        self.received = []      # every command, in order
        self.delays = {}        # command -> seconds to wait before its reply: slow daemon-side work
                                # (a real daemon takes its time with a scan, an SAE commit, and can be busy
                                # on ATTACH too); the special answers of _serve are delayed the same way
        self.monitors = []      # the addresses of the attached clients
        self.errors = {}        # per monitor address: its consecutive failed event sends (the daemon's dst->errors)
        self.sock = socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM)
        # the receive space the control socket has by default on the Linux host: FreeBSD's default 2 KB
        # answers a larger send with ENOBUFS, so a command near CTRL_IFACE_MAX_LEN could not even be
        # delivered here and the daemon's own command bound below would be unobservable
        self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 262144)
        self.sock.bind(self.path)
        self._stop = False
        self._thread = threading.Thread(target=self._serve, daemon=True)
        self._thread.start()

    def _serve(self):
        self.sock.settimeout(0.05)
        while not self._stop:
            try:
                data, addr = self.sock.recvfrom(CMD_MAX + 1)
            except socket.timeout:
                continue
            except OSError:
                return
            cmd = data.decode('utf-8', 'replace')
            self.received.append(cmd)
            if len(data) > CMD_MAX:
                continue        # the daemon prints "input truncated" and answers nothing: the command
                                # never reaches its parser, so neither ATTACH nor the handler runs
            if cmd == 'ATTACH':
                self.monitors.append(addr)
                reply = 'OK\n'
            elif cmd == 'DETACH':
                if addr in self.monitors:
                    self.monitors.remove(addr)
                reply = 'OK\n'
            else:
                reply = self.handler(cmd)
            if reply is None:
                continue
            delay = self.delays.get(cmd)
            if delay:
                time.sleep(delay)
            try:
                self.sock.sendto(reply.encode('utf-8') if isinstance(reply, str) else reply, addr)
            except OSError:
                pass

    def event(self, text, level=2):
        """Send the unsolicited event TEXT to every attached client, by the rule the daemon uses
        (wpa_supplicant/ctrl_iface_unix.c): a send that lands clears the address's error count; a
        failed send counts, and the address is detached only when the send hit ENOENT or EPERM, or
        after more than 10 errors. The old address of a client that re-established its connection
        answers ECONNREFUSED - neither - so it lingers until the 11th failure, as it lingers in the
        daemon until then."""
        for addr in list(self.monitors):
            try:
                self.sock.sendto(('<%d>%s' % (level, text)).encode('utf-8'), addr)
            except OSError as e:
                self.errors[addr] = self.errors.get(addr, 0) + 1
                if e.errno in (_errno.ENOENT, _errno.EPERM) or self.errors[addr] > 10:
                    self.monitors.remove(addr)
            else:
                self.errors[addr] = 0

    def close(self):
        self._stop = True
        self._thread.join(1)
        self.sock.close()
        shutil.rmtree(self.dir, ignore_errors=True)
