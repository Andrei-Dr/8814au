# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The real transport: kernel files read directly, netlink and ethtool through their own modules.

This file holds the file half (sysfs, procfs, the process's capabilities) and imports no pyroute2: the
socket halves live in _nl80211.py, _rtnl.py and _ethtool.py. `root` re-roots every absolute path, so the
file half is tested on any OS over a temporary tree.
"""
import os

from .transport import Transport, TransportError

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


class LinuxTransport(Transport):
    def __init__(self, root='/'):
        self.root = os.path.realpath(root)

    def _path(self, path):
        return os.path.join(self.root, path.lstrip('/'))

    def read(self, path):
        try:
            with open(self._path(path), encoding='utf-8', errors='replace') as f:
                return f.read()
        except (FileNotFoundError, NotADirectoryError):
            return None
        except OSError as e:
            raise TransportError(e.errno, '%s: %s' % (path, e.strerror))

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
        status = self.read('/proc/self/status')
        for line in (status or '').splitlines():
            if line.startswith('CapEff:'):
                return cap_names(line.split(':', 1)[1].strip())
        raise TransportError(None, '/proc/self/status has no CapEff line')
