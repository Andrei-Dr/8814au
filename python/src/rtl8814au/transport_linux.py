# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The real transport: kernel files read directly, netlink and ethtool through their own modules.

This file holds the file half (sysfs, procfs, the process's capabilities) and imports no pyroute2: the socket
halves live in _nl80211.py, _rtnl.py and _ethtool.py, imported on first use. Off Linux the sockets answer
EOPNOTSUPP as a TransportError of code unavailable (an envelope, never an exception). `root` re-roots every absolute path, so the
file half is tested on any OS over a temporary tree.
"""
import errno
import os
import struct
import sys

from .transport import Transport, TransportError

LINUX = sys.platform.startswith('linux')


# the sending loop of monitor.inject (run_inject): what a full transmit pool costs before the transport gives up
ENOBUFS_WAITS = 100      # waits through a full pool: 100
ENOBUFS_WAIT_S = 0.01    # one poll(POLLOUT) waits at most 10 ms for the driver to free a transmit slot
# the kernel's "the queue is full, try again": the frame is offered again after a poll(POLLOUT) wait
BACKPRESSURE_ERRNOS = (errno.ENOBUFS, errno.EAGAIN, errno.EWOULDBLOCK)

# include/uapi/linux/socket.h, include/uapi/linux/if_packet.h (the packet socket's own options)
_SOL_PACKET = 263            # SOL_PACKET: include/uapi/linux/socket.h
_PACKET_QDISC_BYPASS = 20    # include/uapi/linux/if_packet.h

# include/uapi/linux/capability.h, CAP_* by bit number
CAPS = ('CHOWN', 'DAC_OVERRIDE', 'DAC_READ_SEARCH', 'FOWNER', 'FSETID', 'KILL', 'SETGID', 'SETUID', 'SETPCAP',
        'LINUX_IMMUTABLE', 'NET_BIND_SERVICE', 'NET_BROADCAST', 'NET_ADMIN', 'NET_RAW', 'IPC_LOCK', 'IPC_OWNER',
        'SYS_MODULE', 'SYS_RAWIO', 'SYS_CHROOT', 'SYS_PTRACE', 'SYS_PACCT', 'SYS_ADMIN', 'SYS_BOOT', 'SYS_NICE',
        'SYS_RESOURCE', 'SYS_TIME', 'SYS_TTY_CONFIG', 'MKNOD', 'LEASE', 'AUDIT_WRITE', 'AUDIT_CONTROL', 'SETFCAP',
        'MAC_OVERRIDE', 'MAC_ADMIN', 'SYSLOG', 'WAKE_ALARM', 'BLOCK_SUSPEND', 'AUDIT_READ', 'PERFMON', 'BPF',
        'CHECKPOINT_RESTORE')


def cap_names(capeff_hex):
    """The CAP_* names of the bits set in a CapEff value (hex text); an unnamed bit is CAP_<n>."""
    v = int(capeff_hex, 16)
    out = []
    bit = 0
    while v:
        if v & 1:
            out.append('CAP_' + (CAPS[bit] if bit < len(CAPS) else str(bit)))
        v >>= 1
        bit += 1
    return out


def _not_linux(what):
    return TransportError(errno.EOPNOTSUPP, '%s needs Linux (this is %s)' % (what, sys.platform), code='unavailable',
                          hint='the SDK reaches the driver through Linux kernel interfaces: run it on the Linux host '
                               'of the adapter (describe, tools and manifest.get work anywhere)')


def set_qdisc_bypass(setsockopt):
    """Ask the kernel to push this socket's frames straight into the driver, past the qdisc
    (PACKET_QDISC_BYPASS, the int 1 on SOL_PACKET): no queueing and no coalescing there, which is what a
    fast transmit wants. True when the kernel took it; a kernel with no such option answers ENOPROTOOPT and
    the frames only go the qdisc's way, which is an answer, not an error (packet_mmap.rst,
    PACKET_QDISC_BYPASS). Any other refusal is raised: it speaks about this socket, not about the option."""
    try:
        setsockopt(_SOL_PACKET, _PACKET_QDISC_BYPASS, 1)
    except OSError as e:
        if e.errno == errno.ENOPROTOOPT:
            return False
        raise
    return True


class LinuxTransport(Transport):
    def __init__(self, root='/', manifest=None):
        self.root = os.path.realpath(root)
        self._manifest = manifest
        self._nl = None

    # nl80211, rtnetlink, ethtool: the socket halves (pyroute2, in their own modules)
    def nl80211(self, cmd, attrs=None, dump=False):
        if not LINUX:
            raise _not_linux('nl80211')
        if self._nl is None:
            from ._nl80211 import Codec, Socket
            from .manifest import load
            self._nl = Socket(Codec(self._manifest or load()))
        return self._nl.request(cmd, attrs or {}, dump)

    def link(self, ifname):
        if not LINUX:
            raise _not_linux('rtnetlink')
        from . import _rtnl
        return _rtnl.link(ifname)

    def set_link(self, ifindex, up):
        if not LINUX:
            raise _not_linux('rtnetlink')
        from . import _rtnl
        return _rtnl.set_link(ifindex, up)

    def ethtool_stats(self, ifname):
        if not LINUX:
            raise _not_linux('ethtool')
        from . import _ethtool
        return _ethtool.stats(ifname)

    # the packet socket: the capture engine opens and owns it for reading (off Linux it raises CaptureError
    # unavailable itself); sending opens its own, used only while one call runs. That one send socket serves
    # both transmit paths (the plain send and, on a kernel with a TX ring, the mapped ring) and asks for the
    # qdisc bypass right after it exists, whichever path the call ends up on

    def inject(self, ifname, buffers, count, interval_ms, deadline):
        if not LINUX:
            raise _not_linux('sending frames on an interface')
        import select
        import socket
        import time
        # protocol 0: a send-only packet socket receives nothing (packet(7)); with ETH_P_ALL the kernel would
        # copy every frame the monitor hears into this queue nobody reads, for the whole call
        try:
            sock = socket.socket(socket.AF_PACKET, socket.SOCK_RAW, 0)
            # a monitor interface with its qdisc would block a blocking send in the kernel with no bound, past
            # the call's timeout_ms: nonblocking, a full queue answers EAGAIN and the loop waits it out with
            # poll(POLLOUT)
            sock.setblocking(False)
        except OSError as e:
            raise TransportError(e.errno, 'AF_PACKET: %s' % e.strerror)
        try:
            bypass = set_qdisc_bypass(sock.setsockopt)
        except OSError as e:
            sock.close()
            raise TransportError(e.errno, 'PACKET_QDISC_BYPASS: %s' % e.strerror)
        try:
            try:
                sock.bind((ifname, 0))
            except OSError as e:
                raise TransportError(e.errno, '%s: bind of a packet socket: %s' % (ifname, e.strerror))
            poller = select.poll()
            poller.register(sock, select.POLLOUT)

            def send(buf):
                sock.send(buf)

            def poll_out(seconds):
                poller.poll(seconds * 1000.0)

            res = run_inject(send, poll_out, time.monotonic, time.sleep, ifname, buffers, count, interval_ms,
                             deadline)
            res['qdisc_bypass'] = bypass
            return res
        finally:
            sock.close()

    def sample(self, ifname, max_frames, timeout_ms, payload=False):
        from . import _capture
        return _capture.sample(ifname, max_frames, timeout_ms, payload=payload)

    def capture(self, ifname, path, format, snaplen, duration_ms, max_frames, max_bytes, info=None):
        from . import _capture
        return _capture.capture(ifname, path, format=format, snaplen=snaplen, duration_ms=duration_ms,
                                max_frames=max_frames, max_bytes=max_bytes, info=info)

    def stream(self, ifname, store='full'):
        from . import _capture
        return _capture.open(ifname, store=store)

    def close(self):
        if self._nl is not None:
            self._nl.close()
            self._nl = None

    def _path(self, path):
        # /sys and /proc are the Linux kernel's: off Linux they are absent, which is no answer about the driver (an
        # "unloaded module"); the host cannot answer. A root other than / is a tree of plain files, read anywhere.
        if self.root == '/' and not LINUX and path.lstrip('/').split('/', 1)[0] in ('sys', 'proc'):
            raise _not_linux('reading %s' % path)
        return os.path.join(self.root, path.lstrip('/'))

    def read(self, path):
        try:
            with open(self._path(path), encoding='utf-8', errors='replace') as f:
                return f.read()
        except (FileNotFoundError, NotADirectoryError):
            return None
        except OSError as e:
            raise TransportError(e.errno, '%s: %s' % (path, e.strerror))

    def write(self, path, text):
        data = text.encode('utf-8')
        try:
            fd = os.open(self._path(path), os.O_WRONLY | os.O_TRUNC)  # no O_CREAT: as `echo V > file` minus create
        except OSError as e:
            raise TransportError(e.errno, '%s: %s' % (path, e.strerror))
        try:
            n = os.write(fd, data)
        except OSError as e:
            raise TransportError(e.errno, '%s: %s' % (path, e.strerror))
        finally:
            os.close(fd)
        if n != len(data):
            raise TransportError(errno.EIO, '%s: %d of %d bytes written' % (path, n, len(data)))

    def realpath(self, path):
        full = self._path(path)
        if not os.path.exists(full):
            return None
        real = os.path.realpath(full)
        if self.root == '/':
            return real
        if real != self.root and not real.startswith(self.root + os.sep):
            return None
        return '/' + os.path.relpath(real, self.root)

    def listdir(self, path):
        try:
            return sorted(os.listdir(self._path(path)))
        except (FileNotFoundError, NotADirectoryError):
            return None
        except OSError as e:
            raise TransportError(e.errno, '%s: %s' % (path, e.strerror))

    def caps(self):
        if self.root == '/' and not LINUX:
            raise _not_linux('reading the process capabilities')
        status = self.read('/proc/self/status')
        for line in (status or '').splitlines():
            if line.startswith('CapEff:'):
                return cap_names(line.split(':', 1)[1].strip())
        raise TransportError(None, '/proc/self/status has no CapEff line')

    def euid(self):
        if self.root == '/' and not LINUX:
            raise _not_linux('reading the process user')
        status = self.read('/proc/self/status')
        for line in (status or '').splitlines():
            if line.startswith('Uid:'):
                return int(line.split()[2])  # real, effective, saved, filesystem
        raise TransportError(None, '/proc/self/status has no Uid line')

def run_inject(send, poll_out, clock, sleep, ifname, buffers, count, interval_ms, deadline):
    """The whole sending loop of monitor.inject with the kernel replaced, so the fake transport runs the same
    rules the real one does. The plan is BUFFERS taken COUNT times over, in order; the send of plan entry n
    begins at CLOCK() + INTERVAL_MS/1000 * n (0: no waiting but the kernel's own), and the loop stops without
    error once CLOCK() reaches DEADLINE, keeping every frame the kernel accepted. SEND(buf) hands the bytes to
    the kernel; an OSError of ENOBUFS or EAGAIN says the driver's transmit pool is full: the loop waits once
    with POLL_OUT(ENOBUFS_WAIT_S) and offers the same frame again, up to ENOBUFS_WAITS such waits, every wait
    counted in backpressure_waits. A frame that never got through — after all its waits or from any other
    errno — is counted in errors (the first such errno in first_errno) and the loop goes on to the next frame:
    it never spins and never drops a frame silently; a frame still waiting on a full pool when CLOCK()
    reaches DEADLINE is that frame's error and ends the loop. Returns {'sent', 'errors', 'first_errno',
    'backpressure_waits', 'bytes', 'elapsed_ns', 'stopped_at_deadline'}: 'bytes' counts the 802.11 payload of
    each accepted frame, its radiotap header (its own it_len) stripped."""
    start = clock()
    interval = interval_ms / 1000.0
    total = count * len(buffers)
    sent = errors = waits_total = 0
    nbytes = 0
    first_errno = None
    stopped = False
    for index in range(total):
        if index:
            wait = start + interval * index - clock()
            if wait > 0:
                sleep(min(wait, max(0.0, deadline - clock())))
        if clock() >= deadline:
            stopped = True
            break
        buf = buffers[index % len(buffers)]
        waits = 0
        while True:
            try:
                send(buf)
            except OSError as e:
                if e.errno in BACKPRESSURE_ERRNOS:
                    waits += 1
                    if clock() >= deadline:
                        stopped = True        # a full pool must not buy the kernel another second past the deadline
                    elif waits <= ENOBUFS_WAITS:
                        waits_total += 1
                        poll_out(ENOBUFS_WAIT_S)
                        continue
                if first_errno is None:
                    first_errno = e.errno
                errors += 1
                break
            else:
                sent += 1
                nbytes += len(buf) - struct.unpack_from('<H', buf, 2)[0]
                break
    return {'sent': sent, 'errors': errors, 'first_errno': first_errno,
            'backpressure_waits': waits_total, 'bytes': nbytes, 'elapsed_ns': int(round((clock() - start) * 1e9)),
            'stopped_at_deadline': stopped}
