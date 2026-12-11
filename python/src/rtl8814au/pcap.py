# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Capture files: pcap and pcapng as this SDK writes them.

Both hold radiotap frames (link type 127) with nanosecond timestamps, in the byte order of the machine that
wrote them, as tcpdump does. A file is its header followed by one record per frame:

    pcap      pcap_header()    + pcap_record() ...       a 24-byte header, a 16-byte record header per frame
    pcapng    pcapng_header()  + pcapng_record() ...     a section header and one interface block, then one
                                                         enhanced packet block per frame

Nothing here reads a clock or asks the host anything: the same frames and the same arguments give the same
bytes. A pcapng file says what wrote it (the section header names this SDK and its version) and, when the
caller knows, which module captured it: the interface block's description carries that as text
(describe() / parse_description()).

A capture writes its records straight from the kernel's ring (rtl8814au._capture); the layouts it uses are the
ones defined here.

read() and parse() go the other way: a pcap file in either byte order with microsecond or nanosecond
timestamps, or a pcapng file, back to its frames (rtl8814au._capture.frame.Frame objects: ts_ns, len, cap_len,
data, and the radiotap fields when asked). A file the SDK wrote reads back to what the writers above take, so
it can be written again to the same bytes.
"""
import struct

from .errors import CaptureError

__all__ = ['LINKTYPE_RADIOTAP', 'LINKTYPE_80211', 'SNAP_ALL', 'FORMATS', 'OTHER_LINKTYPE_CODE', 'pcap_header',
           'pcap_record',
           'pcapng_header', 'pcapng_record', 'describe', 'parse_description', 'read', 'parse', 'FileRead']

LINKTYPE_RADIOTAP = 127                 # LINKTYPE_IEEE802_11_RADIOTAP
LINKTYPE_80211 = 105                    # LINKTYPE_IEEE802_11: 802.11 frames with no radiotap header
SNAP_ALL = 262144                       # the snap length of a file whose frames are not cut (tcpdump's default)
FORMATS = ('pcapng', 'pcap')

# pcap: the file header, then per frame a record header and the stored bytes
_PCAP_MAGIC_NS = 0xa1b23c4d             # timestamps in seconds and nanoseconds
_PCAP_FILE = struct.Struct('=IHHiIII')  # magic, version 2.4, time zone offset, accuracy, snap length, link type
RECORD = struct.Struct('=IIII')         # seconds, nanoseconds, bytes stored, bytes of the frame

# pcapng: every block is type, total length, body, total length again; all of it padded to 32 bits
_SECTION, _INTERFACE, PACKET_BLOCK = 0x0a0d0d0a, 1, 6
_BYTE_ORDER = 0x1a2b3c4d
_SECTION_BODY = struct.Struct('=IHHq')  # byte-order magic, version 1.0, section length (-1: not given)
_INTERFACE_BODY = struct.Struct('=HHI')     # link type, reserved, snap length
PACKET = struct.Struct('=IIIIIII')      # block type, total length, interface, timestamp high and low, bytes
#                                         stored, bytes of the frame; the stored bytes, their padding and the
#                                         total length again follow
PACKET_OVERHEAD = PACKET.size + 4
_U32 = struct.Struct('=I')
_OPTION = struct.Struct('=HH')          # code, length; the value follows, padded
_OPT_END, _SHB_USERAPPL, _IF_NAME, _IF_DESCRIPTION, _IF_TSRESOL, _IF_FILTER = 0, 4, 2, 3, 9, 11
_IF_TSOFFSET = 14                       # seconds added to every timestamp of the interface, signed 64-bit
_NANOSECONDS = b'\x09'                  # if_tsresol: 10^-9 s


def _snap(snaplen):
    if type(snaplen) is not int or snaplen < 1:
        raise ValueError('the snap length must be a whole number of at least 1, not %r' % (snaplen,))
    return snaplen


def pcap_header(snaplen=SNAP_ALL):
    """The 24 bytes a pcap file starts with."""
    return _PCAP_FILE.pack(_PCAP_MAGIC_NS, 2, 4, 0, 0, _snap(snaplen), LINKTYPE_RADIOTAP)


def pcap_record(ts_ns, wire_len, data):
    """One frame as a pcap record: data is what was stored of a frame of wire_len bytes."""
    return RECORD.pack(ts_ns // 1000000000, ts_ns % 1000000000, len(data), wire_len) + bytes(data)


def _block(kind, body):
    total = 12 + len(body)
    return _U32.pack(kind) + _U32.pack(total) + body + _U32.pack(total)


def _options(pairs):
    out = []
    for code, value in pairs:
        out.append(_OPTION.pack(code, len(value)) + value + bytes(-len(value) % 4))
    out.append(_OPTION.pack(_OPT_END, 0))
    return b''.join(out)


def describe(info):
    """The text an interface block's description carries for info, a dict of text to text: "key=value"
    pairs in key order, joined by "; ". A key is letters, digits, "_", "." and "-"; a value has no ";" and no
    control character, so that parse_description() gives the same dict back."""
    parts = []
    for key in sorted(info, key=str):
        value = info[key]
        if (not isinstance(key, str) or not key or not key.isascii()
                or not all(c.isalnum() or c in '_.-' for c in key)):
            raise ValueError('not a key a capture file can carry: %r' % (key,))
        if not isinstance(value, str) or ';' in value or any(ord(c) < 32 or ord(c) == 127 for c in value):
            raise ValueError('not a value a capture file can carry for %s: %r' % (key, value))
        parts.append('%s=%s' % (key, value))
    return '; '.join(parts)


def parse_description(text):
    """The dict describe() was given, from its text."""
    if not text:
        return {}
    return dict(part.partition('=')[::2] for part in text.split('; '))


def pcapng_header(snaplen=SNAP_ALL, ifname=None, info=None, filter=None):
    """What a pcapng file starts with: the section header and its one interface block.

    The section header names this SDK and its version as the writing application. The interface block has the
    link type, the snap length, the interface's name when given, describe(info) as its description when info
    is given (which module captured: its API id, its srcversion, its capture profile), nanosecond timestamps,
    and the filter expression when one ran."""
    from . import __url__, __version__
    snaplen = _snap(snaplen)
    section = _SECTION_BODY.pack(_BYTE_ORDER, 1, 0, -1) + _options(
        [(_SHB_USERAPPL, ('rtl8814au %s (%s)' % (__version__, __url__)).encode())])
    pairs = []
    if ifname is not None:
        pairs.append((_IF_NAME, ifname.encode()))
    if info:
        pairs.append((_IF_DESCRIPTION, describe(info).encode()))
    pairs.append((_IF_TSRESOL, _NANOSECONDS))
    if filter is not None:
        pairs.append((_IF_FILTER, b'\x00' + filter.encode()))                   # 0: the filter is a text
    interface = _INTERFACE_BODY.pack(LINKTYPE_RADIOTAP, 0, snaplen) + _options(pairs)
    return _block(_SECTION, section) + _block(_INTERFACE, interface)


def pcapng_record(ts_ns, wire_len, data):
    """One frame as an enhanced packet block of interface 0, without options."""
    cap = len(data)
    pad = -cap % 4
    total = PACKET_OVERHEAD + cap + pad
    return (PACKET.pack(PACKET_BLOCK, total, 0, ts_ns >> 32, ts_ns & 0xffffffff, cap, wire_len) + bytes(data)
            + bytes(pad) + _U32.pack(total))


# ---- reading ----

# The error code of a file whose link type is not radiotap. A file says nothing about the adapter or the host,
# so it is not a capability that is missing: the file is the wrong argument.
OTHER_LINKTYPE_CODE = 'invalid_argument'
_PCAP_MAGIC_US = 0xa1b2c3d4             # timestamps in seconds and microseconds
_LINKTYPE_MASK = 0xffff                 # pcap: the link type is the low 16 bits; the bits above say FCS lengths,
#                                         which a reader here takes from the radiotap flags only


class FileRead(object):
    """What read() and parse() found in a capture file.

    path        the file's path (None for parse())
    format      "pcap" or "pcapng"
    linktype    the file's link type (127, unless the file was reported rather than refused)
    snaplen     the snap length the file states (of its first interface, for pcapng)
    frames      the frames, in file order: Frame objects whose len is the record's original length and
                cap_len its stored length, uncorrected
    ended       end_of_file, file_truncated (a record runs past the end: the frames before it are here) or
                other_linktype (on_other_linktype="report": no frame is returned)
    about       pcapng only: userappl (the writing application), if_name, if_description, info (the
                description as describe() wrote it, else None) and filter; None where the file says nothing
    """
    __slots__ = ('path', 'format', 'linktype', 'snaplen', 'frames', 'ended', 'about')

    def __init__(self, format, linktype, snaplen, frames, ended, about):
        self.path = None
        self.format = format
        self.linktype = linktype
        self.snaplen = snaplen
        self.frames = frames
        self.ended = ended
        self.about = about

    def __repr__(self):
        return '<FileRead %s %s link type %s, %d frames, %s>' % (self.path, self.format, self.linktype,
                                                               len(self.frames), self.ended)


def _refuse(text):
    return CaptureError('invalid_argument', 'not a capture file this SDK reads: %s' % text)


def _frame(cls, ts_ns, wire_len, data):
    frame = cls()
    frame.ts_ns = ts_ns
    frame.len = wire_len
    frame.cap_len = len(data)
    frame.data = data
    return frame


def _other(linktype, on_other_linktype):
    if on_other_linktype == 'report':
        return True
    if on_other_linktype == 'keep':
        return False        # the frames of any link type are read: the caller decides what it can do with them
    raise CaptureError(OTHER_LINKTYPE_CODE, 'the file has link type %d (not radiotap); this SDK reads radiotap '
                       'captures (link type %d) only' % (linktype, LINKTYPE_RADIOTAP),
                       hint='pass on_other_linktype="report" to learn the link type without an error')


def _read_pcap(data, on_other_linktype, cls):
    for order in '<>':
        magic = struct.unpack_from(order + 'I', data)[0]
        if magic in (_PCAP_MAGIC_NS, _PCAP_MAGIC_US):
            break
    else:
        raise _refuse('it starts with %s' % bytes(data[:4]).hex())
    if len(data) < _PCAP_FILE.size:
        raise _refuse('the file ends inside its %d-byte header' % _PCAP_FILE.size)
    snaplen, linktype = struct.unpack_from(order + 'II', data, 16)
    linktype &= _LINKTYPE_MASK
    if linktype != LINKTYPE_RADIOTAP and _other(linktype, on_other_linktype):
        return FileRead('pcap', linktype, snaplen, [], 'other_linktype', {})
    per = 1 if magic == _PCAP_MAGIC_NS else 1000
    record = struct.Struct(order + 'IIII')
    frames, at, end = [], _PCAP_FILE.size, len(data)
    while at < end:
        if at + record.size > end:
            return FileRead('pcap', linktype, snaplen, frames, 'file_truncated', {})
        sec, frac, incl, orig = record.unpack_from(data, at)
        at += record.size
        if at + incl > end:
            return FileRead('pcap', linktype, snaplen, frames, 'file_truncated', {})
        frames.append(_frame(cls, sec * 1000000000 + frac * per, orig, bytes(data[at:at + incl])))
        at += incl
    return FileRead('pcap', linktype, snaplen, frames, 'end_of_file', {})


def _ns(ticks, tsresol):
    """Nanoseconds of a pcapng timestamp in the units if_tsresol gives: 10^-n, or 2^-n with the top bit set."""
    if tsresol & 0x80:
        return (ticks * 1000000000) >> (tsresol & 0x7f)
    if tsresol <= 9:
        return ticks * 10 ** (9 - tsresol)
    return ticks // 10 ** (tsresol - 9)


def _parse_options(body, order):
    out, at = {}, 0
    head = struct.Struct(order + 'HH')
    while at + head.size <= len(body):
        code, size = head.unpack_from(body, at)
        at += head.size
        if code == _OPT_END:
            break
        out.setdefault(code, bytes(body[at:at + size]))
        at += size + (-size % 4)
    return out


def _text(value):
    return None if value is None else value.decode('utf-8', 'replace')


def _about(about, opts):
    """What the first interface block says, in the terms pcapng_header() takes."""
    description = _text(opts.get(_IF_DESCRIPTION))
    info = None
    if description is not None:
        try:
            info = parse_description(description)
            if describe(info) != description:
                info = None
        except ValueError:
            info = None
    filter = opts.get(_IF_FILTER)
    about.update(if_name=_text(opts.get(_IF_NAME)), if_description=description, info=info,
                 filter=_text(filter[1:]) if filter and filter[:1] == b'\x00' else None)


def _read_pcapng(data, on_other_linktype, cls):
    order = None
    interfaces = []                     # per interface of the current section: (if_tsresol, if_tsoffset ns)
    linktype = snaplen = None
    about = {'userappl': None, 'if_name': None, 'if_description': None, 'info': None, 'filter': None}
    frames, at, end = [], 0, len(data)
    while at < end:
        if at + 12 > end:
            return FileRead('pcapng', linktype, snaplen, frames, 'file_truncated', about)
        if bytes(data[at:at + 4]) == b'\x0a\x0d\x0d\x0a':
            # a section header says the byte order of everything up to the next one
            for order in '<>':
                if struct.unpack_from(order + 'I', data, at + 8)[0] == _BYTE_ORDER:
                    break
            else:
                raise _refuse('the section header at %d has no byte-order mark' % at)
            interfaces = []
        elif order is None:
            raise _refuse('it starts with %s' % bytes(data[:4]).hex())
        kind, total = struct.unpack_from(order + 'II', data, at)
        if total < 12 or total % 4:
            raise _refuse('a block of %d bytes at %d' % (total, at))
        if at + total > end:
            return FileRead('pcapng', linktype, snaplen, frames, 'file_truncated', about)
        if struct.unpack_from(order + 'I', data, at + total - 4)[0] != total:
            raise _refuse('the two lengths of the block at %d differ' % at)
        body = data[at + 8:at + total - 4]
        if kind == _SECTION:
            if len(body) < _SECTION_BODY.size:
                raise _refuse('a section header of %d bytes at %d' % (total, at))
            if about['userappl'] is None:
                about['userappl'] = _text(_parse_options(body[_SECTION_BODY.size:], order).get(_SHB_USERAPPL))
        elif kind == _INTERFACE:
            if len(body) < _INTERFACE_BODY.size:
                raise _refuse('an interface block of %d bytes at %d' % (total, at))
            its_type, _, its_snaplen = struct.unpack_from(order + 'HHI', body)
            if its_type != LINKTYPE_RADIOTAP and _other(its_type, on_other_linktype):
                return FileRead('pcapng', its_type, its_snaplen, [], 'other_linktype', about)
            opts = _parse_options(body[_INTERFACE_BODY.size:], order)
            if linktype is None:
                linktype, snaplen = its_type, its_snaplen
                _about(about, opts)
            offset = opts.get(_IF_TSOFFSET, bytes(8))
            if len(offset) != 8:
                raise _refuse('the interface block at %d has an if_tsoffset of %d bytes' % (at, len(offset)))
            # per interface: its if_tsresol (10^-6 unless it says) and its if_tsoffset in nanoseconds
            interfaces.append(((opts.get(_IF_TSRESOL) or b'\x06')[0],
                               struct.unpack(order + 'q', offset)[0] * 1000000000))
        elif kind == PACKET_BLOCK:
            if len(body) < 20:
                raise _refuse('a packet block of %d bytes at %d' % (total, at))
            ifid, high, low, cap, orig = struct.unpack_from(order + 'IIIII', body)
            if ifid >= len(interfaces):
                raise _refuse('the packet block at %d names interface %d, and the section describes %d'
                              % (at, ifid, len(interfaces)))
            if 20 + cap > len(body):
                raise _refuse('the packet block at %d stores %d bytes in a body of %d' % (at, cap, len(body)))
            tsresol, offset = interfaces[ifid]
            frames.append(_frame(cls, _ns(high << 32 | low, tsresol) + offset, orig, bytes(body[20:20 + cap])))
        elif kind in (2, 3):
            # a packet that the SDK does not read (the obsolete packet block, the simple packet block without a
            # timestamp): stepping over it would lose a frame without a word
            raise _refuse('a packet block of type %d at %d; this SDK reads enhanced packet blocks' % (kind, at))
        # every other block (name resolution, interface statistics, custom) is stepped over
        at += total
    if order is None:
        raise _refuse('the file is empty')
    if linktype is None:
        raise _refuse('the file describes no interface')
    return FileRead('pcapng', linktype, snaplen, frames, 'end_of_file', about)


def parse(data, on_other_linktype='refuse'):
    """The frames of a capture file's bytes (see FileRead).

    The link type must be radiotap (127). Any other is refused with CaptureError(OTHER_LINKTYPE_CODE), with
    on_other_linktype="report" returns no frame and names it, so that a file without radiotap headers never
    reads as frames with empty radiotap fields, or with on_other_linktype="keep" returns the frames as stored,
    whatever the link type (for a caller that reads more than radiotap, like monitor.inject). Records are
    stepped by their stored length only; a record that runs past the end ends the walk (ended "file_truncated").
    A file that is no capture file, or whose blocks contradict each other, is refused with
    CaptureError("invalid_argument")."""
    if on_other_linktype not in ('refuse', 'report', 'keep'):
        raise CaptureError('invalid_argument', 'on_other_linktype must be "refuse", "report" or "keep", not %r'
                           % (on_other_linktype,))
    from ._capture.frame import PyFrame
    whole = memoryview(data)
    try:
        view = whole.cast('B') if whole.format != 'B' or whole.ndim != 1 else whole
    except TypeError:
        whole.release()
        raise CaptureError('invalid_argument', 'the bytes of a capture file must be one contiguous buffer') from None
    try:
        if len(view) < 4:
            raise _refuse('it has %d bytes' % len(view))
        if bytes(view[:4]) == b'\x0a\x0d\x0d\x0a':
            return _read_pcapng(view, on_other_linktype, PyFrame)
        return _read_pcap(view, on_other_linktype, PyFrame)
    finally:
        view.release()
        whole.release()


def read(path, on_other_linktype='refuse'):
    """The frames of the capture file at path: parse() of its bytes, with .path set."""
    try:
        with open(path, 'rb') as f:
            data = f.read()
    except OSError as error:
        text = error.strerror or str(error)
        if isinstance(error, PermissionError):
            raise CaptureError('permission', 'cannot read %s: %s' % (path, text), errno=error.errno) from None
        if isinstance(error, (FileNotFoundError, IsADirectoryError, NotADirectoryError)):
            raise CaptureError('invalid_argument', 'cannot read %s: %s' % (path, text), errno=error.errno) from None
        raise CaptureError('kernel', 'cannot read %s: %s' % (path, text), errno=error.errno) from None
    got = parse(data, on_other_linktype)
    got.path = path
    return got
