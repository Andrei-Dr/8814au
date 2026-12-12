# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The real transport: kernel files read directly, netlink and ethtool through their own modules.

This file holds the file half (sysfs, procfs, the process's capabilities) and imports no pyroute2: the socket
halves live in _nl80211.py, _rtnl.py and _ethtool.py, imported on first use. Off Linux the sockets answer
EOPNOTSUPP as a TransportError of code unavailable (an envelope, never an exception). `root` re-roots every absolute path, so the
file half is tested on any OS over a temporary tree.
"""
import errno
import math
import os
import select
import struct
import sys
import time

from .transport import Transport, TransportError

LINUX = sys.platform.startswith('linux')


# the sending loop of monitor.inject (run_inject): what a full transmit pool costs before the transport gives up
ENOBUFS_WAITS = 100      # waits through a full pool: 100
ENOBUFS_WAIT_S = 0.01    # one wait is at most 10 ms of real time, capped at the call's deadline
# the kernel's "the queue is full, try again": the frame is offered again after one real wait
BACKPRESSURE_ERRNOS = (errno.ENOBUFS, errno.EAGAIN, errno.EWOULDBLOCK)

# include/uapi/linux/socket.h, include/uapi/linux/if_packet.h (the packet socket's own options)
_SOL_PACKET = 263            # SOL_PACKET: include/uapi/linux/socket.h
_PACKET_QDISC_BYPASS = 20    # include/uapi/linux/if_packet.h
_PACKET_VERSION, _PACKET_TX_RING = 10, 13      # include/uapi/linux/if_packet.h
_TPACKET_V2 = 1                                # include/uapi/linux/if_packet.h, enum tpacket_versions
# include/uapi/linux/if_packet.h, the Tx ring's header status values
_TP_STATUS_AVAILABLE = 0                       # the kernel is done with the slot (TP_STATUS_KERNEL)
_TP_STATUS_SEND_REQUEST = 1 << 0               # the slot waits for the next send()'s pass over the ring
_TP_STATUS_SENDING = 1 << 1                    # the kernel is handing the frame over now
_TP_STATUS_WRONG_FORMAT = 1 << 2               # the kernel refused the frame: that send() answers EINVAL
_TPACKET_ALIGNMENT = 16                        # include/uapi/linux/if_packet.h, TPACKET_ALIGNMENT
_TPACKET2_HDR = struct.Struct('=IIIHHIIHH4s')  # struct tpacket2_hdr (v6.12 uapi), field for field:
#                                                tp_status, tp_len, tp_snaplen __u32; tp_mac, tp_net __u16;
#                                                tp_sec, tp_nsec __u32; tp_vlan_tci, tp_vlan_tpid __u16;
#                                                tp_padding[4] - sizeof is 32, so .size feeds the offset below
_RING_REQ = struct.Struct('=4I')               # struct tpacket_req: tp_block_size, tp_block_nr, tp_frame_size,
#                                                tp_frame_nr
# TPACKET2_HDRLEN - sizeof(struct sockaddr_ll): the offset of the frame inside a slot, where the kernel
# reads it (packet_mmap.rst, "By default, the user should put data at: frame base + TPACKET_HDRLEN -
# sizeof(struct sockaddr_ll)"); for TPACKET_V2 that is TPACKET_ALIGN(32) = 32
_RING_DATA_OFF = -(-_TPACKET2_HDR.size // _TPACKET_ALIGNMENT) * _TPACKET_ALIGNMENT
_RING_BUDGET = 1 << 20                         # the mapped transmit ring stays under 1 MiB
_RING_REFUSED = (errno.ENOPROTOOPT, errno.EINVAL, errno.ENOMEM, errno.EOPNOTSUPP)
# what a kernel answers when it has no transmit ring, no TPACKET_V2 or no memory for the mapping: on any
# of these the plain path sends the very same plan
RING_MIN_FRAMES = 64                           # plan frames from which the ring beats one send() per frame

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


def use_ring(count, n_frames, interval_ms):
    """Which transmit path a plan takes: the mapped ring, for a plan of at least RING_MIN_FRAMES frames
    (COUNT times the N_FRAMES of the plan) with no pacing, where the ring pays for its setup by sending a
    whole batch per syscall; the plain path below that, and always with pacing, because a pace kept per
    frame belongs to a send per frame."""
    return interval_ms == 0 and count * n_frames >= RING_MIN_FRAMES


def tx_ring_geometry(max_frame_len, page_size, budget=_RING_BUDGET):
    """The tpacket_req numbers of a TPACKET_V2 transmit ring carrying frames up to MAX_FRAME_LEN bytes on
    a host whose page is PAGE_SIZE: a slot is the frame's offset plus the frame, rounded up to
    TPACKET_ALIGNMENT; a block is the least common multiple of slot and page, which is the smallest size
    that satisfies the kernel's constraints (packet_mmap.rst, "PACKET_MMAP setting constraints": block
    size a multiple of the page size, frame size a multiple of TPACKET_ALIGNMENT, blocks holding an exact
    number of frames); the mapping is the most whole blocks that fit in BUDGET bytes, and one block when a
    single block is already bigger. Returns (frame_size, block_size, block_nr, frame_nr)."""
    frame_size = -(-(_RING_DATA_OFF + max_frame_len) // _TPACKET_ALIGNMENT) * _TPACKET_ALIGNMENT
    block_size = frame_size // math.gcd(frame_size, page_size) * page_size
    block_nr = max(1, budget // block_size)
    return frame_size, block_size, block_nr, block_nr * (block_size // frame_size)


def open_tx_ring(setsockopt, map_ring, max_frame_len, page_size):
    """A TPACKET_V2 transmit ring on a bound packet socket: the version, the geometry, the mapping — the
    bind first because the kernel sizes the slots with the bound interface's header. SETSOCKOPT(OPT, VAL)
    is the socket's SOL_PACKET call, MAP_RING(NBYTES) maps what the kernel allocated and answers the
    mapping (its close unmaps it, the caller owns that). A kernel with no transmit ring, or one that
    refuses this geometry, answers an OSError whose errno is in _RING_REFUSED: the plain path sends the
    same plan then."""
    setsockopt(_PACKET_VERSION, _TPACKET_V2)
    frame_size, block_size, block_nr, frame_nr = tx_ring_geometry(max_frame_len, page_size)
    setsockopt(_PACKET_TX_RING, _RING_REQ.pack(block_size, block_nr, frame_size, frame_nr))
    return map_ring(block_size * block_nr), frame_size, frame_nr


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

    def link_events(self, clock=time.monotonic_ns):
        if not LINUX:
            raise _not_linux('rtnetlink')
        from . import _rtnl
        return _rtnl.LinkEvents(clock=clock)

    def wait_events(self, subs, deadline_ns):
        # the subscriptions' sockets (netlink; any socket select() takes): no Linux-only call here
        left = (deadline_ns - subs[0].clock()) / 1e9
        if left <= 0:
            return None
        ready, _, _ = select.select([s.sock for s in subs], [], [], left)
        for s in subs:
            if s.sock in ready:
                return s
        return None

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

    def ethtool_drvinfo(self, ifname):
        if not LINUX:
            raise _not_linux('ethtool')
        from . import _ethtool
        return _ethtool.drvinfo(ifname)

    # the packet socket: the capture engine opens and owns it for reading (off Linux it raises CaptureError
    # unavailable itself); sending opens its own, used only while one call runs. That one send socket serves
    # both transmit paths (the plain send and, on a kernel with a TX ring, the mapped ring) and asks for the
    # qdisc bypass right after it exists, whichever path the call ends up on

    def inject(self, ifname, buffers, count, interval_ms, deadline):
        if not LINUX:
            raise _not_linux('sending frames on an interface')
        import socket
        import time
        # protocol 0: a send-only packet socket receives nothing (packet(7)); with ETH_P_ALL the kernel would
        # copy every frame the monitor hears into this queue nobody reads, for the whole call
        try:
            sock = socket.socket(socket.AF_PACKET, socket.SOCK_RAW, 0)
        except OSError as e:
            raise TransportError(e.errno, 'AF_PACKET: %s' % e.strerror)
        # the fd is born at that line: from here to the finally that closes it, every raise closes first -
        # a failing setup must not leave the fd of a socket nobody will use
        try:
            try:
                # a monitor interface with its qdisc would block a blocking send in the kernel with no bound,
                # past the call's timeout_ms: nonblocking, a full queue answers EAGAIN and the loop waits it
                # out with real, deadline-bounded waits
                sock.setblocking(False)
            except OSError as e:
                raise TransportError(e.errno, 'AF_PACKET: nonblocking: %s' % e.strerror)
            try:
                bypass = set_qdisc_bypass(sock.setsockopt)
            except OSError as e:
                raise TransportError(e.errno, 'PACKET_QDISC_BYPASS: %s' % e.strerror)
            try:
                sock.bind((ifname, 0))
            except OSError as e:
                raise TransportError(e.errno, '%s: bind of a packet socket: %s' % (ifname, e.strerror))
            # the wait for the driver's transmit pool is the clock's, not poll(POLLOUT)'s: POLLOUT on a
            # packet socket says only that the socket's own send buffer has room (af_packet's packet_poll
            # ORs in datagram_poll), which is true even when the driver's pool is dry — such a poll returns
            # at once and every "10 ms" wait would be a spin. The loop caps each wait at the deadline.
            if use_ring(count, len(buffers), interval_ms):
                import mmap
                ring = None
                try:
                    ring, frame_size, frame_nr = open_tx_ring(
                        lambda opt, val: sock.setsockopt(_SOL_PACKET, opt, val),
                        lambda n: mmap.mmap(sock.fileno(), n, mmap.MAP_SHARED,
                                            mmap.PROT_READ | mmap.PROT_WRITE),
                        max(len(b) for b in buffers), mmap.PAGESIZE)
                except OSError as e:
                    if e.errno not in _RING_REFUSED:
                        raise TransportError(e.errno, 'PACKET_TX_RING: %s' % e.strerror)
                    ring = None        # a kernel without the ring: the plain path sends the very same plan
                if ring is not None:
                    try:
                        res = run_inject_ring(ring, frame_size, frame_nr, buffers, count, deadline,
                                              lambda: sock.send(b'', socket.MSG_DONTWAIT), time.sleep,
                                              time.monotonic)
                        res['path'] = 'ring'
                    finally:
                        ring.close()
                    res['qdisc_bypass'] = bypass
                    return res

            def send(buf):
                sock.send(buf)

            res = run_inject(send, time.sleep, time.monotonic, time.sleep, ifname, buffers, count, interval_ms,
                             deadline)
            res['path'] = 'send'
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

    # the daemons' control interface: a unix datagram socket of their own (any POSIX host reaches it)
    def ctrl_open(self, path, missing_hint):
        from . import _wpactrl
        return _wpactrl.Conn(path, missing_hint)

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

def run_inject(send, wait, clock, sleep, ifname, buffers, count, interval_ms, deadline):
    """The whole sending loop of monitor.inject with the kernel replaced, so the fake transport runs the same
    rules the real one does. The plan is BUFFERS taken COUNT times over, in order; the send of plan entry n
    begins at CLOCK() + INTERVAL_MS/1000 * n (0: no waiting but the kernel's own), and the loop stops without
    error once CLOCK() reaches DEADLINE, keeping every frame the kernel accepted. SEND(buf) hands the bytes to
    the kernel; an OSError of ENOBUFS or EAGAIN says the driver's transmit pool is full: the loop waits once
    with WAIT(min(ENOBUFS_WAIT_S, the time left before DEADLINE)) — a real wait of the clock's, never a
    poll that reports ready at once — and offers the same frame again, up to ENOBUFS_WAITS such waits, every wait
    counted in backpressure_waits. A frame that never got through — after all its waits or from any other
    errno — is counted in errors (the first such errno in first_errno) and the loop goes on to the next frame:
    it never spins and never drops a frame silently; a frame still waiting on a full pool when CLOCK()
    reaches DEADLINE is that frame's error and ends the loop. Returns {'sent', 'errors', 'first_errno',
    'backpressure_waits', 'bytes', 'elapsed_ns', 'first_send_ns', 'last_send_ns', 'stopped_at_deadline'}:
    'bytes' counts the 802.11 payload of
    each accepted frame, its radiotap header (its own it_len) stripped; 'first_send_ns' and 'last_send_ns'
    are CLOCK() at the moments the first and the last accepted send completed (None when nothing went
    out) — the time the kernel took the bytes, waits included, which no pacing estimate knows: a
    monitor.exchange anchors its answer window on them."""
    start = clock()
    interval = interval_ms / 1000.0
    total = count * len(buffers)
    sent = errors = waits_total = 0
    nbytes = 0
    first_errno = None
    stopped = False
    first_send = last_send = None
    for index in range(total):
        if index:
            left = start + interval * index - clock()
            if left > 0:
                sleep(min(left, max(0.0, deadline - clock())))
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
                        wait(min(ENOBUFS_WAIT_S, max(0.0, deadline - clock())))
                        continue
                if first_errno is None:
                    first_errno = e.errno
                errors += 1
                break
            else:
                sent += 1
                nbytes += len(buf) - struct.unpack_from('<H', buf, 2)[0]
                when = clock()
                if first_send is None:
                    first_send = when
                last_send = when
                break
    return {'sent': sent, 'errors': errors, 'first_errno': first_errno,
            'backpressure_waits': waits_total, 'bytes': nbytes, 'elapsed_ns': int(round((clock() - start) * 1e9)),
            'first_send_ns': None if first_send is None else int(round(first_send * 1e9)),
            'last_send_ns': None if last_send is None else int(round(last_send * 1e9)),
            'stopped_at_deadline': stopped}


def run_inject_ring(ring, frame_size, frame_nr, buffers, count, deadline, kick, wait, clock):
    """The whole sending loop of monitor.inject over the kernel's TPACKET_V2 transmit ring, with the kernel
    replaced the way run_inject replaces it for the plain path, so one set of rules runs on either. RING is
    the ring's mapping, frame_nr slots of frame_size bytes each; a slot is tp_status at 0 and tp_len at 4 of
    it, and its frame at _RING_DATA_OFF. The plan is BUFFERS taken COUNT times over, in order, filled into
    the slots in order; the kernel owns a slot from the moment its frame is marked TP_STATUS_SEND_REQUEST
    until the slot comes back TP_STATUS_AVAILABLE (the frame went out) or TP_STATUS_WRONG_FORMAT (the kernel
    refused that frame: an error of errno EINVAL, and the slot is free again - its tp_status is put back,
    and the kernel reads nothing past a slot it refused until that one is rewritten or re-marked, so the
    frames behind it wait for the fill's wrap-around to rewrite it, never for a resend the SDK does not
    make). The loop takes a slot back
    only then, and a slot the kernel has not returned is waited out with WAIT(min(ENOBUFS_WAIT_S, the time
    left before DEADLINE)), a real wait — every
    such wait counted in backpressure_waits — never spun on. KICK() is the one send(b'', MSG_DONTWAIT) that
    hands the kernel every frame marked since the last kick: the loop kicks each filled batch, a batch being
    the frames filled between two kicks, which is the syscall the plain path pays per frame. A kick that
    refuses first says what it finished reading: a refused frame stands WRONG_FORMAT and is counted there;
    a backpressure errno (the driver's pool dry: the frames stay marked for the next kick) is waited out and
    the kick retried with the plain loop's budget; any other refusal of a kick that read nothing back means
    this batch's marked frames were not sent: they are errors of that errno and their slots go back. CLOCK()
    reaching DEADLINE stops the filling without error and the rest of the plan is not sent; of the frames
    already marked, those a kick handed the kernel stand in 'sent' — the kick carried their bytes, and a
    refusal of one of them would have come back as WRONG_FORMAT; frames past a refusal the kernel never
    read stand as errors (it reads nothing behind a slot it refused and the SDK does not resend it); an
    un-kicked batch is counted nowhere, as the plain loop counts its unattempted frames nowhere. The return
    dict is run_inject's; 'bytes' is the 802.11 payload of
    each counted frame, its radiotap header (its own it_len) stripped; 'first_send_ns' and 'last_send_ns'
    are CLOCK() at the moments the plan's first and last frame were handed into the ring (None when the
    loop filled nothing)."""
    start = clock()
    total = count * len(buffers)
    sent = errors = waits_total = 0
    nbytes = 0
    first_errno = None
    stopped = False
    fill = check = inflight = 0
    batch = 0
    first_send = last_send = None

    def at(i):
        return (i % frame_nr) * frame_size

    def take(pos):
        """Take back the slot at POS if the kernel is done with it: AVAILABLE counts the frame it sent,
        WRONG_FORMAT counts the frame it refused and puts the slot back as free; a slot still held
        answers False and stays."""
        nonlocal check, inflight, sent, nbytes, errors, first_errno
        st = struct.unpack_from('<I', ring, pos)[0]
        if st == _TP_STATUS_AVAILABLE:
            n = struct.unpack_from('<I', ring, pos + 4)[0]
            sent += 1
            nbytes += n - struct.unpack_from('<H', ring, pos + _RING_DATA_OFF + 2)[0]
        elif st == _TP_STATUS_WRONG_FORMAT:
            if first_errno is None:
                first_errno = errno.EINVAL
            errors += 1
            struct.pack_into('<I', ring, pos, _TP_STATUS_AVAILABLE)   # the refused slot is the app's again
        else:
            return False
        check += 1
        inflight -= 1
        return True

    def drain():
        while inflight and take(at(check)):
            pass

    def hand():
        """The one kick of the filled batch and the kernel's answer to it; a wait past the deadline sets
        stopped and the batch is done either way."""
        nonlocal batch, check, inflight, waits_total, errors, first_errno, stopped
        waits = 0
        while True:
            held_before = inflight
            try:
                kick()
            except OSError as e:
                drain()                  # whatever the kernel finished reading before it refused stands there
                if e.errno in BACKPRESSURE_ERRNOS and clock() < deadline and waits < ENOBUFS_WAITS:
                    waits += 1
                    waits_total += 1
                    wait(min(ENOBUFS_WAIT_S, max(0.0, deadline - clock())))
                    continue             # the frames are still marked: the next kick takes them
                if inflight < held_before:
                    batch = 0            # the refusal was about a frame the kernel has now answered (it
                    return               # stands WRONG_FORMAT); the frames behind it wait for the next kick
                if first_errno is None:
                    first_errno = e.errno
                while inflight:          # the kernel read nothing of this batch: unmark its frames, they
                    pos = at(check)      # were not sent, and leave any slot the kernel already took alone
                    if struct.unpack_from('<I', ring, pos)[0] != _TP_STATUS_SEND_REQUEST:
                        break
                    struct.pack_into('<I', ring, pos, _TP_STATUS_AVAILABLE)
                    errors += 1
                    check += 1
                    inflight -= 1
                batch = 0
                if clock() >= deadline:
                    stopped = True       # a full pool at the deadline ends the plan the way the plain
                return                   #   loop ends it on the frame whose send failed there
            else:
                batch = 0
                drain()
                return

    for index in range(total):
        if clock() >= deadline:
            stopped = True
            break
        if inflight == frame_nr:
            while True:                  # a full ring of frames the kernel has not returned: wait for the oldest
                pos = at(check)
                if take(pos):
                    break
                if batch:
                    hand()               # the kernel cannot return a frame it was never kicked for
                    if stopped:
                        break
                    continue
                if clock() >= deadline:
                    stopped = True
                    break
                waits_total += 1
                wait(min(ENOBUFS_WAIT_S, max(0.0, deadline - clock())))
            if stopped:
                break
        buf = buffers[index % len(buffers)]
        pos = at(fill)
        struct.pack_into('<I', ring, pos + 4, len(buf))
        ring[pos + _RING_DATA_OFF:pos + _RING_DATA_OFF + len(buf)] = buf
        struct.pack_into('<I', ring, pos, _TP_STATUS_SEND_REQUEST)
        when = clock()                         # the frame's bytes are in the ring: the send is done here,
        if first_send is None:                 #   and the kernel takes them when the next kick runs
            first_send = when
        last_send = when
        fill += 1
        inflight += 1
        batch += 1
        if inflight == frame_nr or index == total - 1:
            hand()
            if stopped:
                break
    while inflight and not stopped:      # the plan is in the kernel's hands: wait for the last frames,
        pos = at(check)                  # and restart the send for any marked frame the kernel has not
        if take(pos):                    # read - its own remedy behind a refusal is a fresh send(2)
            continue
        if clock() >= deadline:
            stopped = True
            break
        waits_total += 1
        wait(min(ENOBUFS_WAIT_S, max(0.0, deadline - clock())))
        if batch or struct.unpack_from('<I', ring, pos)[0] == _TP_STATUS_SEND_REQUEST:
            hand()
    if stopped:
        while inflight > batch:          # what a kick handed the kernel: the frames it took (SENDING -
            pos = at(check)              # the bytes are in, a driver's drop after that counts in 'sent'
            if struct.unpack_from('<I', ring, pos)[0] == _TP_STATUS_SEND_REQUEST:
                errors += 1              # too) stand there; the frames it never read stand as errors:
            else:                        # the kernel reads nothing behind the slot it refused, and the
                n = struct.unpack_from('<I', ring, pos + 4)[0]
                sent += 1                # SDK does not resend a refused frame
                nbytes += n - struct.unpack_from('<H', ring, pos + _RING_DATA_OFF + 2)[0]
            check += 1
            inflight -= 1
        # the un-kicked batch never reached the kernel: counted nowhere, as the plain loop counts
        # the frames after its deadline break nowhere
    return {'sent': sent, 'errors': errors, 'first_errno': first_errno,
            'backpressure_waits': waits_total, 'bytes': nbytes, 'elapsed_ns': int(round((clock() - start) * 1e9)),
            'first_send_ns': None if first_send is None else int(round(first_send * 1e9)),
            'last_send_ns': None if last_send is None else int(round(last_send * 1e9)),
            'stopped_at_deadline': stopped}
