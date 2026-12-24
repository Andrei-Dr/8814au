# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The capture socket: the one module of the engine that talks to the kernel.

PacketBackend opens an AF_PACKET socket with a TPACKET_V3 receive ring on one interface and offers the few calls
a Ring needs: open, poll, stats_into, attach, lost, rx_dropped, mac_rx, close. The open is a fixed sequence, and a step that
fails undoes the steps before it:

    1 the interface exists, has the wanted link type and is up
    2 socket(AF_PACKET, SOCK_RAW, protocol 0): nothing is delivered yet
    3 TPACKET_V3; outgoing frames ignored where the kernel can
    4 the ring, and its mapping
    5 the filter
    6 the interface's own drop counter and the MAC's receive totals are read, then the socket is bound:
      delivery starts here

The filter is attached before the bind, so no unfiltered frame ever enters the ring. No statistics are read at
open: a new socket's counters are zero, and a read after the bind would throw away the frames counted in
between.
"""
import errno
import mmap
import os
import select
import socket
import struct
import sys

from . import _impl, bpf, macrx
from ..errors import CaptureError
from ..transport import TransportError

__all__ = ['PacketBackend', 'ARPHRD_IEEE80211_RADIOTAP', 'STATS']

ARPHRD_IEEE80211_RADIOTAP = 803         # the link type of a monitor interface of this driver
_IFF_UP = 0x1

# linux/if_packet.h, linux/socket.h, asm-generic/socket.h
_SOL_PACKET = 263
_PACKET_RX_RING, _PACKET_STATISTICS, _PACKET_VERSION, _PACKET_IGNORE_OUTGOING = 5, 6, 10, 23
_TPACKET_V3 = 2
_SO_ATTACH_FILTER = getattr(socket, 'SO_ATTACH_FILTER', 26)
_ETH_P_ALL = 0x0003
_REQ3 = struct.Struct('=7I')            # tpacket_req3: block_size, block_nr, frame_size, frame_nr, retire_blk_tov,
#                                         sizeof_priv, feature_req_word
STATS = struct.Struct('=III')           # tpacket_stats_v3: tp_packets, tp_drops, tp_freeze_q_cnt

_NO_LIMIT = 1 << 62


def _mem_available(meminfo):
    # A function of its own because of its loop: CPython 3.12 to 3.14 leave the closing jump of a loop whose body
    # ends in an `if` outside the handlers of the `with` around it, so a loop never sits directly in such a block.
    for line in meminfo:
        if line.startswith('MemAvailable:'):
            return int(line.split()[1]) * 1024
    return _NO_LIMIT


def _refused(code, text, error, hint=None):
    return CaptureError(code, '%s: %s' % (text, os.strerror(error.errno) if error.errno else error),
                        errno=error.errno, hint=hint)


class PacketBackend(object):
    def __init__(self, ifname, linktype=ARPHRD_IEEE80211_RADIOTAP, sysfs='/sys/class/net', ethtool_stats=None):
        if not ifname or len(ifname) > 15 or '/' in ifname or ifname in ('.', '..') or '\0' in ifname:
            raise CaptureError('invalid_argument', 'not an interface name: %r' % (ifname,))
        self.ifname = ifname
        self.linktype = linktype
        self.page_size = mmap.PAGESIZE
        self._dir = '%s/%s' % (sysfs, ifname)
        self._sock = None
        self._poller = None
        self._rx_dropped0 = None
        self._mac0 = None
        self._ethtool_stats = ethtool_stats     # (names, values) of an interface's ethtool -S; None: the ioctl
        self.ignore_outgoing = False

    # ---- facts ------------------------------------------------------------------------------------------

    def mem_available(self):
        """Bytes the kernel says are available without swapping; no limit where it does not say."""
        try:
            with open('/proc/meminfo') as f:
                return _mem_available(f)
        except (OSError, ValueError, IndexError):
            pass
        return _NO_LIMIT

    def _read(self, name):
        with open('%s/%s' % (self._dir, name)) as f:
            return int(f.read().strip(), 0)

    def _read_rx_dropped(self):
        try:
            return self._read('statistics/rx_dropped')
        except (OSError, ValueError):
            return None

    def _adapter_ifnames(self):
        """The capture interface, then the other interfaces of its wiphy (their sysfs phy80211), by name. The MAC's
        counters are the device's, so any of them answers for them; a monitor vif has no ethtool -S of its own."""
        names = [self.ifname]
        sysfs = os.path.dirname(self._dir)
        try:
            phy = os.path.realpath('%s/phy80211' % self._dir, strict=True)
            others = sorted(os.listdir(sysfs))
        except OSError:
            return names
        for name in others:
            try:
                if name != self.ifname and os.path.realpath('%s/%s/phy80211' % (sysfs, name), strict=True) == phy:
                    names.append(name)
            except OSError:
                pass
        return names

    def _read_mac(self):
        """The MAC's receive totals: (macrx.Totals, None), or (None, {code, reason}) when no interface of the adapter
        answers ethtool -S or its answer has not the rows. A failed read is a reason, never an exception."""
        stats = self._ethtool_stats
        failed = []
        for name in self._adapter_ifnames():
            try:
                if stats is None:
                    from .._ethtool import stats
                names, values = stats(name)
            except (ImportError, OSError, TransportError) as error:
                failed.append('%s: %s' % (name, getattr(error, 'message', None) or error))
                continue
            found = macrx.totals(names, values)
            return (found, None) if found is not None else (None, macrx.unavailable('no_rows'))
        return None, macrx.unavailable('no_ethtool', '; '.join(failed) or None)

    def fileno(self):
        return self._sock.fileno()

    # ---- open -------------------------------------------------------------------------------------------

    def _check_interface(self):
        try:
            kind, flags = self._read('type'), self._read('flags')
        except FileNotFoundError:
            raise CaptureError('not_found', 'no interface %s' % self.ifname) from None
        except (OSError, ValueError) as error:
            raise CaptureError('kernel', 'cannot read the state of %s: %s' % (self.ifname, error)) from None
        if kind != self.linktype:
            raise CaptureError('wrong_state', '%s is not a monitor interface (link type %d, a capture needs %d)'
                               % (self.ifname, kind, self.linktype),
                               hint='switch it with iface.set_type, or add a monitor interface with '
                                    'iface.add_monitor')
        if not flags & _IFF_UP:
            raise CaptureError('wrong_state', '%s is down: a capture on it would start and never see a frame'
                               % self.ifname, hint='bring it up with link.set_state')

    def open(self, block_bytes, blocks, retire_ms, program):
        """The six steps. Returns the mapping of the ring; the caller owns it and closes it before close()."""
        if not sys.platform.startswith('linux'):
            raise CaptureError('unavailable', 'a live capture needs Linux: it reads the kernel\'s packet ring',
                               hint='run it on the Linux host the adapter is plugged into')
        self._check_interface()
        geometry = '%d blocks of %d bytes' % (blocks, block_bytes)
        sock = mm = None
        try:
            try:
                sock = socket.socket(socket.AF_PACKET, socket.SOCK_RAW, 0)
            except PermissionError as error:
                raise _refused('permission', 'a capture needs CAP_NET_RAW', error,
                               'run as root, or give the interpreter the capability CAP_NET_RAW') from None
            try:
                sock.setsockopt(_SOL_PACKET, _PACKET_VERSION, _TPACKET_V3)
            except OSError as error:
                if error.errno not in (errno.EINVAL, errno.ENOPROTOOPT):
                    raise
                raise _refused('unavailable', 'this kernel has no TPACKET_V3 packet ring', error) from None
            try:
                sock.setsockopt(_SOL_PACKET, _PACKET_IGNORE_OUTGOING, 1)
                self.ignore_outgoing = True
            except OSError:
                self.ignore_outgoing = False        # an older kernel: the filter rejects outgoing frames too
            try:
                sock.setsockopt(_SOL_PACKET, _PACKET_RX_RING,
                                _REQ3.pack(block_bytes, blocks, block_bytes, blocks, retire_ms, 0, 0))
                mm = mmap.mmap(sock.fileno(), block_bytes * blocks, mmap.MAP_SHARED,
                               mmap.PROT_READ | mmap.PROT_WRITE)
            except OSError as error:
                if error.errno == errno.ENOPROTOOPT:
                    raise _refused('unavailable', 'this kernel has no packet ring', error) from None
                raise _refused('kernel', 'the kernel refused a ring of %s' % geometry, error,
                               'ask for a smaller ring; none is ever substituted') from None
            try:
                self._attach(sock, program)
            except OSError as error:
                raise _refused('kernel', 'the kernel refused the capture filter (%d instructions)'
                               % len(program), error) from None
            self._rx_dropped0 = self._read_rx_dropped()
            self._mac0 = self._read_mac()
            try:
                sock.bind((self.ifname, _ETH_P_ALL))
            except OSError as error:
                if error.errno == errno.ENODEV:
                    raise _refused('no_device', '%s went away' % self.ifname, error) from None
                raise
            poller = select.poll()
            poller.register(sock.fileno(), select.POLLIN | select.POLLERR)
            self._poller, self._sock = poller, sock
            return mm
        except BaseException as error:
            if mm is not None:
                mm.close()
            if sock is not None:
                sock.close()
            self._sock = self._poller = None
            if isinstance(error, OSError) and not isinstance(error, CaptureError):
                raise _refused('kernel', 'opening a capture on %s failed' % self.ifname, error) from None
            raise

    @staticmethod
    def _attach(sock, program):
        prog, keep = bpf.fprog(program)
        sock.setsockopt(socket.SOL_SOCKET, _SO_ATTACH_FILTER, prog)
        del keep                                    # the kernel has copied the instructions by now

    # ---- what a Ring calls while the capture runs ------------------------------------------------------

    def poll(self, timeout_ms):
        """Wait for a closed block. 1: there is one. 0: the wait passed. -errno: the socket has an error
        (ENETDOWN when the interface went down or away)."""
        events = self._poller.poll(timeout_ms)
        if not events:
            return 0
        if events[0][1] & (select.POLLERR | select.POLLHUP | select.POLLNVAL):
            error = self._sock.getsockopt(socket.SOL_SOCKET, socket.SO_ERROR)
            if error:
                return -error
            if not events[0][1] & select.POLLIN:
                return -errno.ENETDOWN
        return 1

    def stats_into(self, log):
        """Read the kernel's counters and append what it answered to the list log: one tpacket_stats_v3
        (STATS unpacks it: tp_packets, tp_drops, tp_freeze_q_cnt). The kernel clears the counters with this
        read, so the answer exists once. It is therefore appended inside the call that reads it (land):
        with `x = getsockopt(...)` an interrupt could arrive after the kernel answered and before x was
        set, and those counts would be gone."""
        _impl.land(log, self._sock.getsockopt, _SOL_PACKET, _PACKET_STATISTICS, STATS.size)

    def attach(self, program):
        self._attach(self._sock, program)

    def lost(self):
        """Is the interface gone, or no longer of the wanted link type?"""
        try:
            return self._read('type') != self.linktype
        except (OSError, ValueError):
            return True

    def rx_dropped(self):
        """Frames the interface itself dropped since the open (its backlog was full): losses the capture
        socket never saw. None where the counter cannot be read, or went back (the interface was registered again
        under its name and its counter started over)."""
        now = self._read_rx_dropped()
        if now is None or self._rx_dropped0 is None or now < self._rx_dropped0:
            return None
        return now - self._rx_dropped0

    def mac_rx(self):
        """The MAC's receive counts since the open, as macrx.window() gives them: ({received, fifo_dropped, reads},
        None), or (None, {code, reason}). Read again at each call; a failed read is a reason, never an exception."""
        if self._mac0 is None:
            return None, macrx.unavailable('open')
        return macrx.window(self._mac0, self._read_mac())

    def close(self):
        sock, self._sock, self._poller = self._sock, None, None
        if sock is not None:
            sock.close()
