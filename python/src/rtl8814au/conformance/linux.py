# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Raw kernel interfaces for the recorder and the readbacks: generic netlink and rtnetlink bytes, ethtool strings.

Standard library only, and on purpose not the SDK's transport: the recorder
must keep the bytes exactly as the kernel sent them (the transport decodes
them), and a readback must not share the code it checks. The packing and
parsing functions are pure and tested anywhere; the sockets need Linux.
"""
import ctypes
import errno as _errno
import fcntl
import socket
import struct

NETLINK_GENERIC = 16
SOL_NETLINK = 270
NETLINK_EXT_ACK = 11
NLM_F_REQUEST, NLM_F_MULTI, NLM_F_ACK, NLM_F_DUMP = 0x1, 0x2, 0x4, 0x300
NLM_F_CAPPED, NLM_F_ACK_TLVS = 0x100, 0x200
NLMSG_ERROR, NLMSG_DONE = 2, 3
GENL_ID_CTRL, CTRL_CMD_GETFAMILY, CTRL_ATTR_FAMILY_ID, CTRL_ATTR_FAMILY_NAME = 0x10, 3, 1, 2
NLMSGERR_ATTR_MSG, NLMSGERR_ATTR_OFFS = 1, 2
NLHDR = struct.Struct('=IHHII')
GENLHDR = struct.Struct('=BBH')
ERRHDR = struct.Struct('=i')


class NetlinkError(Exception):
    def __init__(self, err, extack_msg=None, extack_offset=None):
        Exception.__init__(self, '%s%s' % (_errno.errorcode.get(err, err), ': ' + extack_msg if extack_msg else ''))
        self.errno = err
        self.extack_msg = extack_msg
        self.extack_offset = extack_offset


def nla(t, payload):
    n = 4 + len(payload)
    return struct.pack('=HH', n, t) + payload + b'\0' * (-n % 4)


def attrs_of(data):
    off, out = 0, []
    while off + 4 <= len(data):
        n, t = struct.unpack_from('=HH', data, off)
        if n < 4 or off + n > len(data):
            raise ValueError('attribute length %d at offset %d overruns %d bytes' % (n, off, len(data)))
        out.append((t & 0x3fff, data[off + 4:off + n]))
        off += (n + 3) & ~3
    return out


def pack(family, cmd, attrs, seq, dump=False, version=0):
    flags = NLM_F_REQUEST | NLM_F_ACK | (NLM_F_DUMP if dump else 0)
    body = GENLHDR.pack(cmd, version, 0) + attrs
    return NLHDR.pack(NLHDR.size + len(body), family, flags, seq, 0) + body


def parse(buf, seq):
    """(replies [(cmd, version, attribute bytes)], done, error) of one receive buffer for request SEQ.

    done: the request is finished (an ACK, NLMSG_DONE or an error); error: NetlinkError or None."""
    off, replies, done, error = 0, [], False, None
    while off + NLHDR.size <= len(buf):
        n, typ, flags, s, _pid = NLHDR.unpack_from(buf, off)
        if n < NLHDR.size or off + n > len(buf):
            raise ValueError('netlink message length %d at offset %d overruns %d bytes' % (n, off, len(buf)))
        body = buf[off + NLHDR.size:off + n]
        off += (n + 3) & ~3
        if s != seq:
            continue
        if typ == NLMSG_DONE:
            done = True
        elif typ == NLMSG_ERROR:
            (err,) = ERRHDR.unpack_from(body, 0)
            done = True
            if err:
                msg = offs = None
                if flags & NLM_F_ACK_TLVS:
                    orig_len = NLHDR.size if flags & NLM_F_CAPPED else struct.unpack_from('=I', body, 4)[0]
                    tlv = body[4 + ((orig_len + 3) & ~3):]
                    for t, v in attrs_of(tlv):
                        if t == NLMSGERR_ATTR_MSG:
                            msg = v.rstrip(b'\0').decode('utf-8', 'replace')
                        elif t == NLMSGERR_ATTR_OFFS and len(v) == 4:
                            offs = struct.unpack('=I', v)[0]
                error = NetlinkError(-err, msg, offs)
        else:
            cmd, version, _ = GENLHDR.unpack_from(body, 0)
            replies.append((cmd, version, bytes(body[GENLHDR.size:])))
    return replies, done, error


class Genl(object):
    """A generic netlink socket for one family; request() returns the raw replies of one request."""

    def __init__(self, family_name='nl80211', timeout=5.0):
        self.sock = socket.socket(socket.AF_NETLINK, socket.SOCK_RAW, NETLINK_GENERIC)
        self.sock.bind((0, 0))
        self.sock.settimeout(timeout)  # a kernel that never answers ends the recording, not the rig slot
        try:
            self.sock.setsockopt(SOL_NETLINK, NETLINK_EXT_ACK, 1)
        except OSError:
            pass
        self.seq = 0
        self.family = GENL_ID_CTRL
        replies, err = self.request(CTRL_CMD_GETFAMILY, nla(CTRL_ATTR_FAMILY_NAME, family_name.encode() + b'\0'))
        if err is not None:
            self.sock.close()
            raise OSError(err.errno, 'no generic netlink family %s (is its module loaded?): %s' % (family_name, err))
        for t, v in attrs_of(replies[0][2]) if replies else ():
            if t == CTRL_ATTR_FAMILY_ID:
                self.family = struct.unpack('=H', v[:2])[0]
                break
        else:
            self.sock.close()
            raise OSError('no family id for %s in the controller reply' % family_name)

    def close(self):
        self.sock.close()

    def request(self, cmd, attrs=b'', dump=False):
        """([(cmd, version, attrs)], NetlinkError or None) of one request; a failed request has no replies."""
        self.seq += 1
        self.sock.send(pack(self.family, cmd, attrs, self.seq, dump))
        out, error = [], None
        while True:
            replies, done, err = parse(self.sock.recv(1 << 20), self.seq)
            out += replies
            error = error or err
            if done:
                return ([] if error else out), error


# -- rtnetlink ----------------------------------------------------------------------------------------------
NETLINK_ROUTE = 0
RTM_NEWLINK = 16
# struct ifinfomsg (include/uapi/linux/rtnetlink.h): family, pad, type, index, flags, change
IFINFOMSG = struct.Struct('=BxHiII')


def ifinfomsg(family=0, type=0, index=0, flags=0, change=0):
    return IFINFOMSG.pack(family, type, index, flags, change)


def pack_rtnl(typ, body, seq):
    """An rtnetlink request with an ACK asked for, as pyroute2's IPRoute sends a 'req' (no create, no replace)."""
    return NLHDR.pack(NLHDR.size + len(body), typ, NLM_F_REQUEST | NLM_F_ACK, seq, 0) + body


class Rtnl(object):
    """An rtnetlink socket; request() returns the error (or None for an ACK) of one request."""

    def __init__(self, timeout=5.0):
        self.sock = socket.socket(socket.AF_NETLINK, socket.SOCK_RAW, NETLINK_ROUTE)
        self.sock.bind((0, 0))
        self.sock.settimeout(timeout)
        try:
            self.sock.setsockopt(SOL_NETLINK, NETLINK_EXT_ACK, 1)
        except OSError:
            pass
        self.seq = 0

    def close(self):
        self.sock.close()

    def request(self, typ, body):
        """([], NetlinkError or None): the requests the recorder sends are writes, answered by an ACK or an
        error only."""
        self.seq += 1
        self.sock.send(pack_rtnl(typ, body, self.seq))
        while True:
            off, buf = 0, self.sock.recv(1 << 16)
            while off + NLHDR.size <= len(buf):
                n, t, _flags, s, _pid = NLHDR.unpack_from(buf, off)
                if n < NLHDR.size or off + n > len(buf):
                    raise ValueError('netlink message length %d at offset %d overruns %d bytes' % (n, off, len(buf)))
                if s == self.seq and t == NLMSG_ERROR:
                    _, _, err = parse(buf[off:off + n], s)
                    return [], err
                off += (n + 3) & ~3


# -- packet socket ------------------------------------------------------------------------------------------
ETH_P_ALL = 0x0003


def capture(ifname, max_frames, wait_s):
    """[(bytes, wire length, monotonic ns)] of up to MAX_FRAMES frames heard on IFNAME within WAIT_S seconds, from
    a raw packet socket (CAP_NET_RAW). A frame longer than the buffer is cut; its wire length stays."""
    import time
    s = socket.socket(socket.AF_PACKET, socket.SOCK_RAW, socket.htons(ETH_P_ALL))
    try:
        s.bind((ifname, ETH_P_ALL))
        return _recv(s, max_frames, time.monotonic() + wait_s)
    finally:
        s.close()


def _recv(s, max_frames, end):
    """capture's loop, a function of its own: on CPython 3.12 and 3.13 the closing jump of a loop inside a
    try/finally lies outside the try's exception table entry, so an interrupt landing there would skip the close;
    the call is covered."""
    import time
    buf, out = bytearray(1 << 16), []
    while len(out) < max_frames:
        left = end - time.monotonic()
        if left <= 0:
            break
        s.settimeout(left)
        try:
            n = s.recv_into(buf, len(buf), socket.MSG_TRUNC)
        except socket.timeout:
            break
        out.append((bytes(buf[:min(n, len(buf))]), n, time.monotonic_ns()))
    return out


# -- ethtool ------------------------------------------------------------------------------------------------
SIOCETHTOOL = 0x8946
ETHTOOL_GSTRINGS, ETHTOOL_GSTATS, ETHTOOL_GSSET_INFO = 0x1b, 0x1d, 0x37
ETH_SS_STATS = 1
ETH_GSTRING_LEN = 32


def _ethtool(ifname, buf):
    ifr = struct.pack('16sP', ifname.encode()[:15], ctypes.addressof(buf))
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        fcntl.ioctl(s.fileno(), SIOCETHTOOL, ifr)
    finally:
        s.close()


def ethtool_stats(ifname):
    """(names, values) of the interface's ETH_SS_STATS string set, read with the ethtool ioctl."""
    info = ctypes.create_string_buffer(struct.pack('=IIQI', ETHTOOL_GSSET_INFO, 0, 1 << ETH_SS_STATS, 0))
    _ethtool(ifname, info)
    n = struct.unpack_from('=I', info.raw, 16)[0]
    strings = ctypes.create_string_buffer(struct.pack('=III', ETHTOOL_GSTRINGS, ETH_SS_STATS, n)
                                          + b'\0' * (n * ETH_GSTRING_LEN))
    _ethtool(ifname, strings)
    raw = strings.raw[12:12 + n * ETH_GSTRING_LEN]
    names = [raw[i:i + ETH_GSTRING_LEN].split(b'\0', 1)[0].decode('ascii', 'replace')
             for i in range(0, len(raw), ETH_GSTRING_LEN)]
    stats = ctypes.create_string_buffer(struct.pack('=II', ETHTOOL_GSTATS, n) + b'\0' * (8 * n))
    _ethtool(ifname, stats)
    values = list(struct.unpack_from('=%dQ' % n, stats.raw, 8))
    return names, values
