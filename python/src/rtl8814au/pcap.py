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
"""
import struct

__all__ = ['LINKTYPE_RADIOTAP', 'SNAP_ALL', 'FORMATS', 'pcap_header', 'pcap_record', 'pcapng_header',
           'pcapng_record', 'describe', 'parse_description']

LINKTYPE_RADIOTAP = 127                 # LINKTYPE_IEEE802_11_RADIOTAP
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
