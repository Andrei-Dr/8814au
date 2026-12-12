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
import sys
import time

from .transport import Transport, TransportError

LINUX = sys.platform.startswith('linux')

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


class LinuxTransport(Transport):
    def __init__(self, root='/', manifest=None):
        self.root = os.path.realpath(root)
        self._manifest = manifest
        self._nl = None

    # nl80211, rtnetlink, ethtool: the socket halves (pyroute2, in their own modules)
    def _socket(self):
        if self._nl is None:
            from ._nl80211 import Codec, Socket
            from .manifest import load
            self._nl = Socket(Codec(self._manifest or load()))
        return self._nl

    def nl80211(self, cmd, attrs=None, dump=False):
        if not LINUX:
            raise _not_linux('nl80211')
        return self._socket().request(cmd, attrs or {}, dump)

    def scan_events(self, ifindex):
        if not LINUX:
            raise _not_linux('nl80211')
        from ._nl80211 import ScanEvents
        nl = self._socket()
        s = nl._open()  # the family's id and its multicast groups come with the bound socket
        return ScanEvents(nl.codec, s.prid, s.mcast_groups['scan'], ifindex)

    def nl80211_events(self, groups, clock=time.monotonic_ns):
        if not LINUX:
            raise _not_linux('nl80211')
        from ._nl80211 import Events
        nl = self._socket()
        s = nl._open()  # the family's id and its multicast groups come with the bound socket
        return Events(nl.codec, s.prid, list(groups), s.mcast_groups, clock=clock)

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

    def set_address(self, ifindex, mac):
        if not LINUX:
            raise _not_linux('rtnetlink')
        from . import _rtnl
        return _rtnl.set_address(ifindex, mac)

    def ethtool_stats(self, ifname):
        if not LINUX:
            raise _not_linux('ethtool')
        from . import _ethtool
        return _ethtool.stats(ifname)

    # the packet socket: the capture engine opens and owns it (off Linux it raises CaptureError unavailable itself)
    def sample(self, ifname, max_frames, timeout_ms, payload=False):
        from . import _capture
        return _capture.sample(ifname, max_frames, timeout_ms, payload=payload)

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
