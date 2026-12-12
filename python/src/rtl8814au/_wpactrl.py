# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""A client of the wpa_supplicant and hostapd control interface (the wpa_ctrl protocol), standard library only.

The daemon listens on a unix datagram socket (its ctrl_interface directory plus the interface name). The client
binds a socket of its own in a private directory, so the daemon can address its replies, and sends one command per
datagram. After ATTACH the daemon also sends unsolicited events ("<LEVEL>TEXT") to the same socket: they are queued
while a reply is awaited, never dropped. The daemon answers commands in order and with no correlation id, so a
reply that arrives after its command timed out belongs to that abandoned command, not to the next one: after a
timeout the connection is re-established before another command goes out (a queue that can only hold the
abandoned reply is dropped with the old socket, and ATTACH is redone when the client was a monitor; the
re-establishment fits the deadline of the command it retries under, so that command's timeout stays its
wall-clock bound). The SDK never
starts, configures or saves the daemon's configuration.

Errors are Rtl8814auError with transport {"kind": "wpa_ctrl", "socket", "request"[, "reply"]}. The request a
caller passes as SHOWN is the one an error names: a command carrying a secret is never put in an error, only its
redacted text.
"""
import errno as _errno
import os
import socket
import tempfile
import time

from .errors import Rtl8814auError

BUFSIZE = 65536
# how long close() waits for the daemon's answer to DETACH
DETACH_WAIT_S = 0.2
# the client's own socket, in its private directory
LOCAL_NAME = 'c'


class Conn(object):
    def __init__(self, path, missing_hint):
        self.path = path
        self.missing_hint = missing_hint
        self.attached = False
        self.stale = False
        self.events = []
        self.sock = None
        self.local_dir = None
        if not hasattr(socket, 'AF_UNIX'):
            raise self._error('unavailable', 'this host has no unix sockets: the daemon\'s control interface '
                              'cannot be reached', None, hint='run on the adapter\'s Linux host')
        self._open()

    def _open(self):
        """Bind the client's own socket in a private directory of its own and connect it to the daemon."""
        self.local_dir = tempfile.mkdtemp(prefix='rtl8814au-ctrl-', dir='/tmp')
        try:
            self.sock = socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM)
            self.sock.bind(os.path.join(self.local_dir, LOCAL_NAME))
            self.sock.connect(self.path)
        except OSError as e:
            self._discard()
            raise self._connect_error(e, self.missing_hint)

    def _discard(self):
        """Close the client's socket and remove its directory - the queue of unread datagrams goes with them.
        No DETACH: this abandons a connection, close() is the polite one."""
        if self.sock is not None:
            self.sock.close()
            self.sock = None
        if self.local_dir is not None:
            for path in (os.path.join(self.local_dir, LOCAL_NAME), self.local_dir):
                try:
                    (os.rmdir if path == self.local_dir else os.unlink)(path)
                except OSError:
                    pass
            self.local_dir = None

    def reconnect(self, end):
        """Drop the socket and whatever its queue holds and re-establish the connection, ATTACHing again when
        this client was a monitor. The daemon answers in order on the address a command came from, so a queue
        left by a timeout can only hold the abandoned command's reply: nothing in it may answer a new command.
        END (a time.monotonic() instant) is the deadline of the command this reconnect serves: the re-done
        ATTACH waits at most what is left of it, so the reconnect never doubles that command's time. When
        this raises (its own domain error) the connection stays stale: there is no socket to send on, so
        the next command re-establishes again instead of dying in the client's own send."""
        attached = self.attached
        self.attached = False          # abandon, do not DETACH: the old queue is thrown away unread
        self.stale = False             # the abandoned queue is gone: the ATTACH below travels through
        try:                           # request() and must find a connection that is not stale
            self._discard()
            self._open()
            if attached:
                self.attach(max(end - time.monotonic(), 0.0))
        except BaseException:          # a reconnect that failed is not a re-established connection
            self.stale = True
            raise

    def _transport(self, request=None, reply=None):
        t = {'kind': 'wpa_ctrl', 'socket': self.path}
        if request is not None:
            t['request'] = request
        if reply is not None:
            t['reply'] = reply
        return t

    def _error(self, code, message, request, hint=None, errno=None, retryable=False, reply=None):
        return Rtl8814auError(code, message, errno=errno, hint=hint, retryable=retryable,
                              transport=self._transport(request, reply))

    def _connect_error(self, e, missing_hint):
        if e.errno in (_errno.ENOENT, _errno.ECONNREFUSED, _errno.ENOTDIR):
            what = 'no control socket' if e.errno != _errno.ECONNREFUSED else 'a control socket with no daemon behind'
            return self._error('unavailable', '%s at %s: the daemon is not running for this interface; nothing was '
                               'sent' % (what, self.path), None, hint=missing_hint, errno=e.errno)
        if e.errno in (_errno.EACCES, _errno.EPERM):
            return self._error('permission', 'the control socket %s refuses this process; nothing was sent'
                               % self.path, None, errno=e.errno,
                               hint='run as root, or as a member of the group the daemon\'s ctrl_interface names '
                               '(ctrl_interface=DIR=/run/wpa_supplicant GROUP=netdev)')
        return self._error('kernel', 'connecting to the control socket %s failed: %s' % (self.path, e.strerror),
                           None, errno=e.errno)

    def _recv(self, timeout_s, request):
        """The next datagram as text, or None when TIMEOUT_S passes first."""
        self.sock.settimeout(max(timeout_s, 0.001))
        try:
            data = self.sock.recv(BUFSIZE)
        except socket.timeout:
            return None
        except OSError as e:
            raise self._error('kernel', 'reading from the control socket %s failed: %s' % (self.path, e.strerror),
                              request, errno=e.errno)
        return data.decode('utf-8', 'replace')

    def request(self, command, timeout_s, shown=None):
        """The daemon's reply to COMMAND (its text, as sent). SHOWN: what an error names in place of COMMAND.
        A command sent after a timeout goes out on a re-established connection (see reconnect): the queue of
        the old one can only hold the reply of the command that was given up on, and the re-establishment
        fits the deadline of this command - TIMEOUT_S bounds the whole call, reconnect included."""
        shown = command if shown is None else shown
        end = time.monotonic() + timeout_s
        if self.stale:
            self.reconnect(end)
        try:
            self.sock.send(command.encode('utf-8'))
        except OSError as e:
            code = 'unavailable' if e.errno in (_errno.ECONNREFUSED, _errno.ENOENT) else 'kernel'
            raise self._error(code, 'sending to the control socket %s failed: %s' % (self.path, e.strerror),
                              shown, errno=e.errno)
        while True:
            left = end - time.monotonic()
            text = self._recv(left, shown) if left > 0 else None
            if text is None:
                self.stale = True      # the reply may still come: it belongs to this command, and the
                raise self._error('timeout', 'the daemon at %s did not answer within %d ms'  #   queue it lands in is thrown away
                                  % (self.path, round(timeout_s * 1000)), shown, retryable=True,
                                  hint='read the state back (the command may have taken effect), then retry')
            if self.attached and text.startswith('<'):
                self.events.append(text)
                continue
            return text

    def request_ok(self, command, timeout_s, shown=None):
        """Send COMMAND; anything but OK is an error naming the request (SHOWN) and the reply."""
        reply = self.request(command, timeout_s, shown)
        if reply.strip() != 'OK':
            shown = command if shown is None else shown
            raise self._error('kernel', 'the daemon refused %s: %s' % (shown.split(' ')[0], reply.strip()[:80]),
                              shown, reply=reply.strip()[:80])

    def attach(self, timeout_s):
        """Become a monitor of the daemon: its events arrive from now on (event())."""
        self.attached = True
        try:
            self.request_ok('ATTACH', timeout_s)
        except Rtl8814auError:
            self.attached = False
            raise

    def event(self, timeout_s):
        """The next event's text without its <LEVEL> prefix, or None when TIMEOUT_S passes first."""
        end = time.monotonic() + timeout_s
        while not self.events:
            left = end - time.monotonic()
            text = self._recv(left, None) if left > 0 else None
            if text is None:
                return None
            if text.startswith('<'):
                self.events.append(text)
        text = self.events.pop(0)
        return text[text.index('>') + 1:] if '>' in text else text

    def close(self):
        """DETACH when attached, then remove the client's own socket and directory. Twice is harmless."""
        if self.sock is not None and self.attached:
            try:
                self.sock.send(b'DETACH')
                self.sock.settimeout(DETACH_WAIT_S)
                self.sock.recv(BUFSIZE)
            except OSError:
                pass
            self.attached = False
        self._discard()
