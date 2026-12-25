# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""nl80211 messages, built from the manifest: numbers from the vendored uAPI names, types from api/nl80211.map.json.

The message class is a fresh pyroute2 genlmsg subclass made at import time;
it does not use pyroute2's own nl80211 tables, so a pyroute2 release that
retypes an attribute cannot change what this package encodes or decodes, and
commands past pyroute2's table are reachable. Top-level scalars are typed for
pyroute2; every nested attribute of the map (nested, list, indexed, u32
items and lists, binary items, s8 by index) travels as raw bytes and is decoded (and the item lists
encoded) here by the map, so the nesting grammar is this file's and nothing else's. Attributes the map does
not type are ignored, never guessed.
"""
import errno
import os
import select
import socket
import struct
import time

from pyroute2.netlink import genlmsg, nla

from .errors import Rtl8814auError

NLA_TYPE_MASK = 0x3fff
NETLINK_GENERIC = 16        # linux/netlink.h
SOL_NETLINK = 270           # linux/socket.h
NETLINK_ADD_MEMBERSHIP = 1  # linux/netlink.h
_PR = {'u8': 'uint8', 'u16': 'uint16', 'u32': 'uint32', 'u64': 'uint64', 's8': 'int8', 's32': 'int32', 'flag': 'flag',
       'string': 'asciiz', 'mac': 'l2addr', 'binary': 'cdata', 'u32-list': 'cdata', 'u32-items': 'cdata',
       'binary-items': 'cdata', 's8-indexed': 'cdata', 'u16-items-indexed': 'cdata', 'bitmask': 'uint32'}
_FMT = {'u8': '=B', 'u16': '=H', 'u32': '=I', 'u64': '=Q', 's8': '=b', 's32': '=i'}


class CodecError(Exception):
    pass


def tlv(t, payload):
    """One netlink attribute of type T around PAYLOAD, padded to 4 bytes."""
    n = 4 + len(payload)
    return struct.pack('=HH', n, t) + payload + b'\0' * (-n % 4)


def tlvs(payload):
    """(type, value bytes) of each netlink attribute in PAYLOAD."""
    i = 0
    n = len(payload)
    while i + 4 <= n:
        ln, t = struct.unpack_from('=HH', payload, i)
        if ln < 4 or i + ln > n:
            raise CodecError('attribute at offset %d: length %d past the end (%d)' % (i, ln, n))
        yield t & NLA_TYPE_MASK, payload[i + 4:i + ln]
        i += (ln + 3) & ~3


class Codec(object):
    def __init__(self, manifest):
        self.m = manifest
        self.sets = manifest.map['sets']
        top = self.sets['nl80211_attrs']
        nla_map = []
        ns = {'prefix': 'NL80211_ATTR_'}
        for name, typ in sorted(top.items(), key=lambda kv: manifest.value('nl80211_attrs', kv[0])):
            num = manifest.value('nl80211_attrs', name)
            kind, arg = self.kind(typ)
            if kind == 'flags':
                cls = self._flag_class(arg)
                ns[cls.__name__] = cls
                nla_map.append((num, name, cls.__name__))
            else:
                nla_map.append((num, name, _PR.get(kind, 'cdata')))
        ns['nla_map'] = tuple(nla_map)
        self.msg = type('rtw_nl80211_msg', (genlmsg,), ns)

    @staticmethod
    def kind(typ):
        """(kind, argument) of a map type, or None."""
        if typ in _PR and typ != 'bitmask':
            return typ, None
        k, _, arg = typ.partition(':')
        if k in ('nested', 'list', 'indexed', 'flags', 'bitmask') and arg:
            return k, arg
        return None

    def _flag_class(self, enum):
        fields = tuple((v, n, 'flag') for n, v in self.m.enums[enum] if not n.startswith(('__', 'NUM_')))
        return type('flags_' + enum, (nla,), {'nla_map': fields})

    # encode
    def encode(self, cmd, attrs, seq=0, flags=0x1):
        msg = self.build(cmd, attrs)
        msg['header']['flags'] = flags
        msg['header']['sequence_number'] = seq
        msg.encode()
        return bytes(msg.data)

    def build(self, cmd, attrs):
        """The message object of CMD with ATTRS (names and values as decode() returns them), not yet encoded."""
        msg = self.msg()
        msg['cmd'] = self.m.value('nl80211_commands', cmd)
        msg['version'] = 0
        out = []
        top = self.sets['nl80211_attrs']
        for name, value in attrs.items():
            typ = top.get(name)
            if typ is None:
                raise CodecError('%s is not typed in api/nl80211.map.json' % name)
            kind, arg = self.kind(typ)
            if kind == 'flags':
                value = {'attrs': [[f, True] for f in value]}
            elif kind == 'flag':
                if not value:
                    continue
                value = True
            elif kind == 'u32-items':
                # the kernel reads the children in order (nla_for_each_nested) and ignores their type
                value = b''.join(tlv(n, struct.pack('=I', v)) for n, v in enumerate(value, 1))
            elif kind == 'binary-items':
                # an item given as text is its UTF-8 bytes (an SSID from JSON)
                value = b''.join(tlv(n, v.encode('utf-8') if isinstance(v, str) else bytes(v))
                                 for n, v in enumerate(value, 1))
            elif kind == 'indexed':
                # the kernel reads the children in order (nla_for_each_nested), each one's type its index (the band
                # of NL80211_ATTR_TX_RATES), each a nest of the set's attributes
                value = b''.join(tlv(int(n), self._nest(arg, v)) for n, v in value.items())
            elif kind in ('nested', 'list', 's8-indexed', 'u32-list', 'u16-items-indexed'):
                raise CodecError('%s: encoding a %s attribute is not needed by any op' % (name, kind))
            out.append([name, value])
        msg['attrs'] = out
        return msg

    def _nest(self, set_name, attrs):
        """The payload of one nest of SET_NAME's attributes: binary (bytes, or a list of byte values), flag and the
        fixed-size integers; any other kind is a CodecError."""
        typed = self.sets[set_name]
        out = b''
        for name, v in attrs.items():
            k = self.kind(typed[name]) if name in typed else None
            kind = k[0] if k else None
            if kind == 'binary':
                payload = bytes(v)
            elif kind == 'flag':
                if not v:
                    continue
                payload = b''
            elif kind in _FMT:
                payload = struct.pack(_FMT[kind], v)
            else:
                raise CodecError('%s: encoding a %s attribute of %s is not needed by any op' % (name, kind, set_name))
            out += tlv(self.m.value(set_name, name), payload)
        return out

    # decode
    def decode(self, raw):
        msg = self.msg(raw)
        msg.decode()
        return self.finish(msg)

    def finish(self, msg):
        """{'cmd': NAME, 'attrs': {NAME: value}} of a decoded message, typed by the map; untyped attributes dropped."""
        attrs = {}
        top = self.sets['nl80211_attrs']
        for name, value in msg['attrs']:
            typ = top.get(name)
            if typ is None:
                continue
            attrs[name] = self._finish(name, typ, value)
        cmd = self.m.name('nl80211_commands', msg['cmd'])
        return {'cmd': cmd, 'attrs': attrs}

    def _finish(self, name, typ, value):
        kind, arg = self.kind(typ)
        if kind == 'flags':
            # pyroute2 names a type its nla_map (the vendored names) lacks UNKNOWN: keep its number (a newer
            # kernel's value), which the op decodes (uapi_word)
            return [v['header']['type'] if n == 'UNKNOWN' else n for n, v in value.get('attrs', [])]
        if kind in ('nested', 'list', 'indexed', 'u32-items', 'binary-items', 's8-indexed', 'u32-list',
                    'u16-items-indexed'):
            return self._value(name, typ, bytes(value))
        if kind == 'binary':
            return bytes(value)
        return value

    def _scalar(self, name, kind, raw):
        if kind == 'flag':
            return True
        if kind == 'string':
            return raw.split(b'\0', 1)[0].decode('utf-8', 'replace')
        if kind == 'mac':
            if len(raw) != 6:
                raise CodecError('%s: a MAC of %d bytes' % (name, len(raw)))
            return ':'.join('%02x' % b for b in raw)
        if kind == 'binary':
            return raw
        fmt = _FMT[kind]
        if len(raw) < struct.calcsize(fmt):
            raise CodecError('%s: %d bytes for a %s' % (name, len(raw), kind))
        return struct.unpack_from(fmt, raw)[0]

    def _value(self, name, typ, raw):
        kind, arg = self.kind(typ)
        if kind == 'u32-list':
            if len(raw) % 4:
                raise CodecError('%s: %d bytes are no list of u32' % (name, len(raw)))
            return list(struct.unpack('=%dI' % (len(raw) // 4), raw))
        if kind == 'u32-items':
            return [self._scalar(name, 'u32', v) for _, v in tlvs(raw)]
        if kind == 'binary-items':
            return [bytes(v) for _, v in tlvs(raw)]
        if kind == 's8-indexed':
            # the child's type is its index (nl80211_put_signal: the chain number), and indexes may skip
            return dict((t, self._scalar(name, 's8', v)) for t, v in tlvs(raw))
        if kind == 'u16-items-indexed':
            # the child's type is its index (nl80211_send_mgmt_stypes: the interface type), each a run of u16
            # children (NL80211_ATTR_FRAME_TYPE, repeated), in order
            return dict((t, [self._scalar(name, 'u16', x) for _, x in tlvs(v)]) for t, v in tlvs(raw))
        if kind == 'flags':
            # a value the vendored names lack keeps its number (a newer kernel); the op decodes it (uapi_word)
            return [self.m.name(arg, t) or t for t, _ in tlvs(raw)]
        if kind == 'nested':
            return self._set(arg, raw)
        if kind == 'list':
            return [self._set(arg, v) for _, v in tlvs(raw)]
        if kind == 'indexed':
            return dict((t, self._set(arg, v)) for t, v in tlvs(raw))
        if kind == 'bitmask':
            return self._scalar(name, 'u32', raw)
        return self._scalar(name, kind, raw)

    def _set(self, set_name, raw):
        typed = self.sets[set_name]
        out = {}
        for t, v in tlvs(raw):
            n = self.m.name(set_name, t)
            if n in typed:
                out[n] = self._value(n, typed[n], v)
        return out


class Socket(object):
    """The live nl80211 socket: pyroute2's generic netlink socket, bound with this package's message class, so
    replies arrive decoded by the manifest's types. Opened on first use; close() releases it."""

    def __init__(self, codec):
        self.codec = codec
        self.sock = None

    def _open(self):
        if self.sock is None:
            from pyroute2.netlink.generic import GenericNetlinkSocket
            s = GenericNetlinkSocket(ext_ack=True)  # NETLINK_EXT_ACK: the kernel's error text reaches the envelope
            try:
                s.bind('nl80211', self.codec.msg)
            except Exception:
                s.close()
                raise
            self.sock = s
        return self.sock

    def request(self, cmd, attrs, dump):
        """The replies to CMD (a dump: every message; a set: [])."""
        from pyroute2.netlink import NLM_F_ACK, NLM_F_DUMP, NLM_F_REQUEST
        from pyroute2.netlink.exceptions import NetlinkError
        s = self._open()
        flags = NLM_F_REQUEST | (NLM_F_DUMP if dump else NLM_F_ACK)
        try:
            replies = s.nlm_request(self.codec.build(cmd, attrs), msg_type=s.prid, msg_flags=flags)
            return [self.codec.finish(r) for r in replies if r['header']['type'] == s.prid]
        except NetlinkError as e:
            raise transport_error(e)

    def close(self):
        if self.sock is not None:
            self.sock.close()
            self.sock = None


def messages(data):
    """The netlink messages of one datagram, each as its bytes (nlmsg_len long); a tail too short for a header,
    or one whose length runs past the end, ends the list."""
    i = 0
    while i + 16 <= len(data):
        n = struct.unpack_from('=I', data, i)[0]
        if n < 16 or i + n > len(data):
            return
        yield data[i:i + n]
        i += (n + 3) & ~3


SCAN_EVENTS = {'NL80211_CMD_TRIGGER_SCAN': 'started', 'NL80211_CMD_NEW_SCAN_RESULTS': 'done',
               'NL80211_CMD_SCAN_ABORTED': 'aborted'}


def scan_event(codec, family, raw, ifindex):
    """'started', 'done' or 'aborted' for a scan event of interface IFINDEX in RAW (one message of nl80211's
    FAMILY), else None."""
    if struct.unpack_from('=H', raw, 4)[0] != family:
        return None
    msg = codec.decode(raw)
    if msg['attrs'].get('NL80211_ATTR_IFINDEX') != ifindex:
        return None
    return SCAN_EVENTS.get(msg['cmd'])


class ScanEvents(object):
    """nl80211's "scan" multicast group, joined on a socket of its own when this opens: the op opens it before it
    sends TRIGGER_SCAN, because the end event can arrive before the trigger's ACK. wait() answers 'done'
    (NEW_SCAN_RESULTS) or 'aborted' (SCAN_ABORTED) for interface IFINDEX, counted only after that interface's
    TRIGGER_SCAN event (nl80211_trigger_scan sends it once the driver took the request), so a scan that ended
    before ours is not taken for it; None when the deadline passes first."""

    def __init__(self, codec, family, group, ifindex, sock=None):
        self.codec = codec
        self.family = family
        self.ifindex = ifindex
        self.started = False
        s = sock if sock is not None else socket.socket(socket.AF_NETLINK, socket.SOCK_RAW, NETLINK_GENERIC)
        try:
            s.bind((0, 0))
            s.setsockopt(SOL_NETLINK, NETLINK_ADD_MEMBERSHIP, group)
        except Exception:
            s.close()
            raise
        self.sock = s

    def feed(self, data):
        """The end of the scan in DATA (one datagram), or None."""
        for raw in messages(data):
            ev = scan_event(self.codec, self.family, raw, self.ifindex)
            if ev == 'started':
                self.started = True
            elif ev is not None and self.started:
                return ev
        return None

    def wait(self, deadline):
        """'done', 'aborted', or None at DEADLINE (time.monotonic())."""
        while True:
            left = deadline - time.monotonic()
            if left <= 0:
                return None
            ready, _, _ = select.select([self.sock], [], [], left)
            if not ready:
                return None
            try:
                data = self.sock.recv(65536)
            except OSError as e:
                if e.errno == errno.ENOBUFS:
                    continue  # the socket overran: events were lost, the next ones still count
                raise
            out = self.feed(data)
            if out is not None:
                return out

    def close(self):
        self.sock.close()


NLMSG_ERROR = 2         # linux/netlink.h: an error, or the ACK when its error is 0
NLM_F_REQUEST = 0x1
NLM_F_ACK = 0x4
NLM_F_CAPPED = 0x100    # the NLMSG_ERROR echoes only the request's header (NETLINK_CAP_ACK)
NLM_F_ACK_TLVS = 0x200  # the NLMSG_ERROR carries extended ACK attributes
NLMSGERR_ATTR_MSG = 1
NETLINK_CAP_ACK = 10
NETLINK_EXT_ACK = 11


def _nlmsgerr(raw):
    """(errno, extack message or None) of the NLMSG_ERROR RAW; errno 0 is the ACK."""
    flags = struct.unpack_from('=H', raw, 6)[0]
    err = -struct.unpack_from('=i', raw, 16)[0]
    if not flags & NLM_F_ACK_TLVS:
        return err, None
    off = 20 + (16 if flags & NLM_F_CAPPED else struct.unpack_from('=I', raw, 20)[0])
    try:
        for t, v in tlvs(raw[off:]):
            if t == NLMSGERR_ATTR_MSG:
                return err, v.split(b'\0', 1)[0].decode('utf-8', 'replace') or None
    except CodecError:
        pass
    return err, None


class FrameTx(object):
    """A socket of the frame transmit op's own: bound, with capped ACKs and extended ACKs on, and joined to
    nl80211's "mlme" multicast group (GROUP) when this opens, so the TX status event of a frame sent on it cannot be
    missed (nl80211_frame_tx_status multicasts it there, and the driver can report it before the reply naming the
    cookie arrives). request() sends one command asking for an ACK and answers the replies before that ACK; the
    kernel's error is a TransportError (errno, extack). status(COOKIE, IFINDEX, DEADLINE) answers True (acked) or
    False for the FRAME_TX_STATUS event of that cookie and interface, also one read while a request waited, and
    None when DEADLINE (time.monotonic()) passed first; another cookie's or interface's event is ignored. close()
    releases the socket and with it everything the kernel keeps per socket."""

    def __init__(self, codec, family, group, sock=None):
        self.codec = codec
        self.family = family
        self.seq = 0
        self.statuses = {}  # (cookie, ifindex) -> acked, every TX status event read so far
        s = sock if sock is not None else socket.socket(socket.AF_NETLINK, socket.SOCK_RAW, NETLINK_GENERIC)
        try:
            s.bind((0, 0))
            s.setsockopt(SOL_NETLINK, NETLINK_CAP_ACK, 1)
            s.setsockopt(SOL_NETLINK, NETLINK_EXT_ACK, 1)
            s.setsockopt(SOL_NETLINK, NETLINK_ADD_MEMBERSHIP, group)
        except Exception:
            s.close()
            raise
        self.sock = s

    def _recv(self, deadline):
        """The netlink messages of the next datagram, [] after an overrun, or None at DEADLINE."""
        left = deadline - time.monotonic()
        if left <= 0:
            return None
        ready, _, _ = select.select([self.sock], [], [], left)
        if not ready:
            return None
        try:
            data = self.sock.recv(65536)
        except OSError as e:
            if e.errno == errno.ENOBUFS:
                return []  # the socket overran: events were lost; what comes next still counts
            raise
        return list(messages(data))

    def _keep(self, raw):
        """Keep RAW when it is a TX status event of nl80211."""
        if struct.unpack_from('=H', raw, 4)[0] != self.family:
            return
        msg = self.codec.decode(raw)
        a = msg['attrs']
        if msg['cmd'] == 'NL80211_CMD_FRAME_TX_STATUS' and 'NL80211_ATTR_COOKIE' in a:
            self.statuses[(a['NL80211_ATTR_COOKIE'], a.get('NL80211_ATTR_IFINDEX'))] = bool(a.get('NL80211_ATTR_ACK'))

    def request(self, cmd, attrs, deadline):
        from .transport import TransportError
        self.seq += 1
        msg = self.codec.build(cmd, attrs)
        msg['header']['type'] = self.family
        msg['header']['flags'] = NLM_F_REQUEST | NLM_F_ACK
        msg['header']['sequence_number'] = self.seq
        msg.encode()
        self.sock.send(bytes(msg.data))
        replies = []
        while True:
            got = self._recv(deadline)
            if got is None:
                raise TransportError(errno.ETIMEDOUT, 'no answer to %s before the deadline' % cmd)
            for raw in got:
                typ, seq = struct.unpack_from('=H', raw, 4)[0], struct.unpack_from('=I', raw, 8)[0]
                if typ == NLMSG_ERROR and seq == self.seq:
                    err, extack = _nlmsgerr(raw)
                    if err:
                        raise TransportError(err, extack or os.strerror(err), extack=extack)
                    return replies
                if typ == self.family and seq == self.seq:
                    replies.append(self.codec.decode(raw))
                elif seq == 0:
                    self._keep(raw)

    def status(self, cookie, ifindex, deadline):
        while (cookie, ifindex) not in self.statuses:
            got = self._recv(deadline)
            if got is None:
                return None
            for raw in got:
                if struct.unpack_from('=I', raw, 8)[0] == 0:
                    self._keep(raw)
        return self.statuses[(cookie, ifindex)]

    def close(self):
        self.sock.close()


def event_of(codec, family, raw):
    """The decoded message of RAW (one message of nl80211's FAMILY): {'cmd': NAME, 'attrs': {...}} typed by the
    map (attributes it does not type dropped), or None when the message is of another family or its command
    number is not in the vendored names (a newer kernel's command: no name, no event)."""
    if struct.unpack_from('=H', raw, 4)[0] != family:
        return None
    msg = codec.decode(raw)
    return msg if msg['cmd'] is not None else None


class Events(object):
    """nl80211's named multicast groups, joined on a socket of its own when this opens: one socket for all
    GROUPS, the names of the bound family's mcast (whose ids the kernel assigns at boot); a name the family does
    not have is unsupported and nothing is opened or joined. next(DEADLINE_NS) answers the whole list of the
    next datagram's messages (messages() splits it, a cut tail ends the list), the string 'overrun' when recv()
    failed with ENOBUFS (an unknown number of events lost; the next call still reads), or None when DEADLINE_NS
    passed first. clock() is the injected clock next() waits on (time.monotonic_ns by default), so a caller
    counts its milliseconds from it and never from time.*."""

    def __init__(self, codec, family, groups, mcast, sock=None, clock=time.monotonic_ns):
        self.codec = codec
        self.family = family
        self._clock = clock
        missing = [g for g in groups if g not in mcast]
        if missing:
            raise Rtl8814auError('unsupported', 'nl80211 has no multicast group named %s; its groups are: %s'
                                 % (', '.join(missing), ', '.join(sorted(mcast))),
                                 hint='subscribe to a group this kernel\'s nl80211 has (ops.list shows what holds)')
        s = sock if sock is not None else socket.socket(socket.AF_NETLINK, socket.SOCK_RAW, NETLINK_GENERIC)
        try:
            s.bind((0, 0))
            for g in groups:
                s.setsockopt(SOL_NETLINK, NETLINK_ADD_MEMBERSHIP, mcast[g])
        except Exception:
            s.close()
            raise
        self.sock = s

    def clock(self):
        """Now, in nanoseconds of this subscription's clock."""
        return self._clock()

    def next(self, deadline_ns):
        """The messages of the next datagram, 'overrun' (an ENOBUFS), or None when DEADLINE_NS (nanoseconds of
        this subscription's clock) passed first."""
        while True:
            left = (deadline_ns - self._clock()) / 1e9
            if left <= 0:
                return None
            ready, _, _ = select.select([self.sock], [], [], left)
            if not ready:
                return None
            try:
                data = self.sock.recv(65536)
            except OSError as e:
                if e.errno == errno.ENOBUFS:
                    return 'overrun'  # events were lost; the caller counts them and keeps reading
                raise
            return list(messages(data))

    def close(self):
        self.sock.close()


def transport_error(e):
    """A pyroute2 NetlinkError as a TransportError: its errno, and its message as extack when the kernel sent one
    (pyroute2 carries the extack message in place of strerror)."""
    import os
    from .transport import TransportError
    msg = e.args[1] if len(e.args) > 1 and e.args[1] else os.strerror(e.code)
    return TransportError(e.code, msg, extack=None if msg == os.strerror(e.code) else msg)
