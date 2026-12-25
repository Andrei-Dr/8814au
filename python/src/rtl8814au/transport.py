# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""What the ops need from the kernel, as one interface.

Values are already decoded: nl80211 messages are {'cmd': NAME, 'attrs':
{NAME: value}} with the types of api/nl80211.map.json (flags as lists of
names, u32 items and lists as lists of ints, nested sets as dicts, list sets
as lists of dicts, a MAC as lowercase colon text); file reads are text or
None. The kernel's errors are TransportError with the errno and the extack
message. LinuxTransport (transport_linux.py) is the real one; the tests use
a fake of the same shape.
"""
import time


class TransportError(Exception):
    """A kernel error (errno, message, extack), or one the transport raises itself; hint, when given, is what
    the caller should do (it replaces the hint of the errno's code); code, when given, replaces the errno's code."""

    def __init__(self, errno, message, extack=None, hint=None, code=None):
        Exception.__init__(self, message)
        self.errno = errno
        self.message = message
        self.extack = extack
        self.hint = hint
        self.code = code  # an error code that replaces the errno's (the transport's own refusal, e.g. unavailable)


class Transport(object):
    # sysfs and procfs
    def read(self, path):
        """The text of PATH, or None when it does not exist."""
        raise NotImplementedError

    def realpath(self, path):
        """Where the symlink PATH points (resolved), or None."""
        raise NotImplementedError

    def boottime_ns(self):
        """Nanoseconds of CLOCK_BOOTTIME right now, or None when this platform has no such clock (a macOS test
        host): the same clock the phydm tick stamps its record with, so its reader asks this one how old the
        record is. Inside a time namespace the kernel offsets a userspace CLOCK_BOOTTIME from the host's; the
        stamp comes from the kernel side, so a container's age reads shifted by that offset."""
        clock = getattr(time, 'CLOCK_BOOTTIME', None)
        return None if clock is None else time.clock_gettime_ns(clock)

    def listdir(self, path):
        """The sorted names in directory PATH, or None."""
        raise NotImplementedError

    def write(self, path, text):
        """Write TEXT to the existing file PATH in one write(2) (a sysfs attribute takes one store); never creates
        a file. The kernel's refusal is a TransportError with its errno."""
        raise NotImplementedError

    def caps(self):
        """The effective capabilities of this process, as CAP_* names."""
        raise NotImplementedError

    def euid(self):
        """The effective user id of this process."""
        raise NotImplementedError

    # nl80211
    def nl80211(self, cmd, attrs=None, dump=False):
        """Send CMD with ATTRS; the reply messages (a dump: all of them; a set: [])."""
        raise NotImplementedError

    def scan_events(self, ifindex):
        """A subscription to nl80211's scan multicast group for interface IFINDEX, open before the trigger is sent:
        .wait(deadline) answers 'done', 'aborted' or None (the deadline, a time.monotonic() value, passed first);
        .close() leaves the group."""
        raise NotImplementedError

    def frame_tx(self):
        """A socket of the frame transmit op's own (_nl80211.FrameTx), joined to nl80211's mlme multicast group when
        it opens, before anything is sent on it. .request(cmd, attrs, deadline) sends one command on it and answers
        its replies (the kernel's error is a TransportError, no answer by the deadline one of ETIMEDOUT);
        .status(cookie, ifindex, deadline) answers True (the FRAME_TX_STATUS event of that cookie and interface says
        acked), False (it says not acked) or None (the deadline passed first); deadlines are time.monotonic() values.
        .close() releases the socket."""
        raise NotImplementedError

    def nl80211_events(self, groups, clock=time.monotonic_ns):
        """A subscription to nl80211's multicast groups named GROUPS (names of the bound family's groups; the ids
        the kernel assigns at boot), one socket joined to every one of them. .next(deadline_ns) answers the whole
        list of raw messages of the next datagram, the string 'overrun' (an ENOBUFS: an unknown number of events
        was lost, the subscription keeps reading), or None when the deadline passed first; deadline_ns and
        .clock() are nanoseconds of the injected CLOCK (time.monotonic_ns by default), which .clock() reads;
        .close() leaves the groups. A group name this nl80211 does not have is unsupported and nothing is joined.
        The messages are raw: _nl80211.event_of decodes one."""
        raise NotImplementedError

    # rtnetlink
    def link(self, ifname):
        """{'ifindex', 'up', 'mtu', 'max_mtu'} of IFNAME (max_mtu, the device maximum, is None when the kernel
        does not report it), or None."""
        raise NotImplementedError

    def link_events(self, clock=time.monotonic_ns):
        """A subscription to rtnetlink's link group (RTMGRP_LINK) on a NETLINK_ROUTE socket of its own, with the
        contract of nl80211_events (next, clock, close); _rtnl.link_event decodes one of its messages."""
        raise NotImplementedError

    def wait_events(self, subs, deadline_ns):
        """The one of SUBS (subscriptions of nl80211_events and link_events, on one clock) that has a datagram to
        read, the first named when several have, or None when DEADLINE_NS (nanoseconds of their clock) passed
        first. Its .next(deadline_ns) then answers without waiting."""
        raise NotImplementedError

    def set_link(self, ifindex, up):
        raise NotImplementedError

    def set_address(self, ifindex, mac):
        """Set the MAC address of interface IFINDEX to MAC (colon text), as `ip link set IF address MAC`."""
        raise NotImplementedError

    # ethtool
    def ethtool_stats(self, ifname):
        """(names, values) of ethtool -S, in order."""
        raise NotImplementedError

    def ethtool_drvinfo(self, ifname):
        """ethtool -i: {'driver', 'version', 'fw_version', 'bus_info'}, each a text, '' where the driver gives
        none."""
        raise NotImplementedError

    # packet socket
    def sample(self, ifname, max_frames, timeout_ms, payload=False):
        """Up to MAX_FRAMES frames heard on monitor IFNAME within TIMEOUT_MS, read from a packet socket's ring by
        the capture engine: its SampleResult (.to_json() is the catalog's Sample). A CaptureError when the capture
        cannot start or the kernel reports an error."""
        raise NotImplementedError

    def capture(self, ifname, path, format, snaplen, duration_ms, max_frames, max_bytes, info=None):
        """Frames heard on monitor IFNAME into the new file PATH (a file is never overwritten), written unparsed
        from a packet socket's ring by the capture engine until DURATION_MS, MAX_FRAMES or MAX_BYTES is reached
        (at least one given), each frame cut to SNAPLEN bytes when given; INFO (a dict of text to text) is what a
        pcapng file's interface block says about the module that captured. Its CaptureFile (.to_json() is the
        catalog's). A CaptureError when the capture cannot start, the kernel reports an error, or the file cannot
        be written; a capture that cannot start leaves no file."""
        raise NotImplementedError

    def inject(self, ifname, buffers, count, interval_ms, deadline, timestamp=False):
        """TIMESTAMP: ask the kernel for each frame's software transmit stamp (SO_TIMESTAMPING, SCM_TSTAMP_SND:
        the moment the driver submits the transfer that carries it, CLOCK_REALTIME), always on the 'send' path;
        the answer then also has 'tx_times_ns', the stamps that came, in send order (a frame with none, one the
        driver dropped before its submit, is left out). No retry count and no completion status come with it.

        Send the bytes of each complete BUFFER (radiotap header + frame) out of monitor IFNAME, COUNT times
        over the whole list, INTERVAL_MS apart (0: as fast as the kernel accepts), stopping without error once
        the monotonic clock reaches DEADLINE. Returns {'sent', 'errors', 'first_errno', 'backpressure_waits',
        'bytes', 'elapsed_ns', 'first_send_ns', 'last_send_ns', 'stopped_at_deadline', 'path', 'qdisc_bypass'}:
        only frames the kernel accepted
        are counted in 'sent', and 'bytes' is their 802.11 payload without the radiotap header; 'first_send_ns'
        and 'last_send_ns' stamp when the first and the last accepted frame left, on the transport's own
        monotonic clock (None when nothing went out) — monitor.exchange anchors its answer window on them; a frame the
        kernel refused (a pool that stayed full through the transport's own waits, or any other errno) is in
        'errors' with its first errno in 'first_errno', and the loop goes on to the next frame. A frame the
        driver drops after accepting it is counted in 'sent' like every accepted frame; the drop itself shows
        in the netdev statistics. 'path' names the way the
        frames went: 'ring', the kernel's mapped TPACKET_V2 transmit ring (PACKET_TX_RING), one send() per
        filled batch, which an unpaced plan of enough frames takes; 'send', one send(2) per frame, below
        that, when pacing, or where the kernel has no ring. 'qdisc_bypass' says whether the sending
        socket got the kernel's PACKET_QDISC_BYPASS: with it the frames go to the driver without the qdisc's
        queueing, without it they pass the qdisc as any other socket's do."""
        raise NotImplementedError

    def stream(self, ifname, store='full'):
        """Open a capture on monitor IFNAME that runs until it is closed: a Capture (its frames() reads it, its
        close() ends it). The kernel hands over only frames that arrive after the socket opened, so a caller
        that wants to hear what its own send brings back opens the stream before it sends. A CaptureError when
        the capture cannot start."""
        raise NotImplementedError

    # the control interface of wpa_supplicant and hostapd
    def ctrl_open(self, path, missing_hint):
        """A connection (rtl8814au._wpactrl.Conn) to the daemon's control socket PATH; unavailable with
        MISSING_HINT when no daemon listens there."""
        raise NotImplementedError

    def close(self):
        """Release what the transport holds open (sockets)."""
