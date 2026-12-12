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
        """{'ifindex', 'up'} of IFNAME, or None."""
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

    # packet socket
    def sample(self, ifname, max_frames, timeout_ms, payload=False):
        """Up to MAX_FRAMES frames heard on monitor IFNAME within TIMEOUT_MS, read from a packet socket's ring by
        the capture engine: its SampleResult (.to_json() is the catalog's Sample). A CaptureError when the capture
        cannot start or the kernel reports an error."""
        raise NotImplementedError

    def close(self):
        """Release what the transport holds open (sockets)."""
