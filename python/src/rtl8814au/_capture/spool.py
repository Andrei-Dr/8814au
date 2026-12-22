# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The spool: blocks of the ring written to a file as the kernel filled them, without looking at a frame.

The cheapest way to keep a capture: per block one write of the bytes the kernel already laid out, no work per
frame. read() gives the blocks back; convert() turns a spool into a pcap or pcapng file through the same record
writer a capture into a file uses, so the file is the one capture() would have written from those blocks.

    with _capture.open('wlan1') as cap, spool.create('/data/a.spool', ifname='wlan1') as out:
        for block in cap.blocks():
            out.write_block(block)
    spool.convert('/data/a.spool', '/data/a.pcapng')

A spool file: a header (magic, byte-order mark, version, its own length, the snap length and link type its
frames have in a capture file, the interface name, the info text), padded to 16 bytes; then per block a 16-byte
record header (the block's length, its sequence number, 8 reserved bytes), the block's bytes as the ring held
them, padding to 16. Everything in the byte order of the machine that wrote it (the ring's own): a spool is
converted on a machine of the same byte order.
"""
import os
import struct

from . import _impl, _py
from .session import _exists, _file_error, _new_file, _quietly, _whole
from .. import pcap
from ..errors import CaptureError

__all__ = ['create', 'read', 'convert', 'SpoolWriter', 'SpoolRead']

_MAGIC = b'RTL8814S'
_VERSION = 1
_BYTE_ORDER = 0x1a2b3c4d
_HEAD = struct.Struct('=8sIHHIIHH')     # magic, byte-order mark, version, header length, snap length, link type,
#                                         interface name length, info text length; the two texts follow
_RECORD = struct.Struct('=IIQ')         # block length, sequence number, reserved
_ALIGN = 16
_BLOCK_HDR = 48                         # struct tpacket_block_desc
_NO_LIMIT = 1 << 62


def _pad(n):
    return -n % _ALIGN


def _absolute(name, path):
    if not isinstance(path, str) or not os.path.isabs(path) or '\0' in path:
        raise CaptureError('invalid_argument', '%s must be an absolute path, not %r' % (name, path))


def _make(path, made):
    """A new file at path (mode "x": never one that exists), landed in the list made inside the call that
    makes it: the caller's handler around this call knows the file from the instruction it exists."""
    if os.path.lexists(path):
        raise _exists(path)
    try:
        _new_file(made, path)
    except OSError as error:
        raise _file_error(error, path) from None


def _send(fd, data):
    _py._send(fd, [memoryview(data)], len(data))


def _an_ifname(ifname):
    """Whether ifname is an interface name create() takes (and so one read() may hand back)."""
    return isinstance(ifname, str) and 0 < len(ifname) <= 255 and '\0' not in ifname


def create(path, snaplen=None, ifname=None, info=None):
    """A new spool file at path (absolute; an existing file is never overwritten). snaplen, ifname and info are
    what a capture file converted from it will say: the snap length (None: whole frames), the interface name
    and the info text of capture() (text to text)."""
    _absolute('path', path)
    if snaplen is not None:
        _whole('snaplen', snaplen, 1)
    if ifname is not None and not _an_ifname(ifname):
        raise CaptureError('invalid_argument', 'ifname must be an interface name, not %r' % (ifname,))
    text = ''
    if info is not None:
        try:
            if not isinstance(info, dict):
                raise ValueError('info must be a dict of text to text, not %r' % (info,))
            text = pcap.describe(info)
        except ValueError as error:
            raise CaptureError('invalid_argument', str(error)) from None
    name, text = (ifname or '').encode(), text.encode()
    if len(text) > 0xffff:
        raise CaptureError('invalid_argument', 'info is %d bytes of text; a spool holds at most 65535' % len(text))
    size = _HEAD.size + len(name) + len(text)
    header = (_HEAD.pack(_MAGIC, _BYTE_ORDER, _VERSION, size + _pad(size), snaplen or 0, pcap.LINKTYPE_RADIOTAP,
                         len(name), len(text)) + name + text + bytes(_pad(size)))
    made = []
    try:
        _make(path, made)
        _send(made[0].fileno(), header)
        return SpoolWriter(made[0])
    except BaseException as error:
        if made:                        # the file is this call's own and holds no block: take it away
            _quietly(made[0].close)
            _quietly(os.unlink, path)
        if isinstance(error, OSError):
            raise _file_error(error, path) from None
        raise


class SpoolWriter(object):
    """A spool being written: write_block() per block, then close() (or use it in a `with` block). Sequence
    numbers rise from block to block, as the ring's do; a block that does not is refused (invalid_argument)."""

    def __init__(self, f):
        self._f = f
        # the bytes that are whole blocks (and the header), and the sequence number of the last block: one store
        self._end = (os.lseek(f.fileno(), 0, os.SEEK_END), None)
        self._broken = None             # why the spool takes no more blocks

    def __enter__(self):
        return self

    def __exit__(self, kind, error, trace):
        self.close()

    def write_block(self, block):
        """Append one block of a capture (a Block that blocks() lent) as the ring holds it. A block that was
        given back already is refused: its bytes are the kernel's again."""
        try:
            block._lease[0:0]
        except ValueError:
            raise CaptureError('invalid_argument', 'block %d was given back; its bytes can no longer be read'
                               % block.seq) from None
        self._record(block.seq, block._lease, block.base, block.used)

    def write_bytes(self, seq, data):
        """Append one block given as its bytes (a block of a spool that was read back)."""
        self._record(seq, memoryview(data), 0, len(data))

    def _record(self, seq, buf, base, used):
        if used < _BLOCK_HDR:
            raise CaptureError('invalid_argument', 'a block of %d bytes; a ring block has at least its %d-byte '
                               'header' % (used, _BLOCK_HDR))
        if self._f.closed:
            raise CaptureError('invalid_argument', 'the spool is closed')
        fd = self._f.fileno()
        if self._broken is not None:
            raise CaptureError('kernel', 'the spool takes no more blocks: %s' % self._broken)
        size, last = self._end
        if last is not None and seq <= last:
            raise CaptureError('invalid_argument', "block %d after block %d: a spool's blocks rise, as the ring's do"
                               % (seq, last))
        total = _RECORD.size + used + _pad(used)
        # The slice of the ring lives in this list only, and the list is emptied on every way out: a traceback
        # keeps the locals of the frames it passed through, and a slice left in one would pin the ring.
        iov = []
        try:
            iov.append(memoryview(_RECORD.pack(used, seq, 0)))
            iov.append(buf[base:base + used])
            iov.append(memoryview(bytes(_pad(used))))
            # the total is counted, not summed over the list: a name bound to the slice in a frame that a
            # traceback keeps would pin the ring
            _py._send(fd, iov, total)
        except BaseException as error:
            del iov[:]
            # A block whose write did not finish is cut off again: the spool holds whole blocks only, and the
            # file's offset goes back to the cut, where the next block is written (left at the torn end, the next
            # block would land behind a hole of NULs). Until both are done the spool takes no block (an interrupt
            # or a failure in either leaves it so), since a block written behind torn bytes could never be read back.
            self._broken = 'a write did not finish and the spool could not be cut back to its last whole block'
            try:
                os.ftruncate(fd, size)
                os.lseek(fd, size, os.SEEK_SET)
                self._broken = None
            except OSError:
                pass
            if isinstance(error, OSError):
                raise CaptureError('kernel', 'writing the spool failed: %s; it holds the blocks written before'
                                   % (error.strerror or error), errno=error.errno) from None
            raise
        finally:
            del iov[:]
        self._end = (size + total, seq)

    def close(self):
        self._f.close()


class SpoolRead(object):
    """What read() found: snaplen, ifname and info as create() was given them, blocks as (sequence number,
    the block's bytes), and ended: end_of_file, or file_truncated when the last block runs past the end."""
    __slots__ = ('snaplen', 'ifname', 'info', 'blocks', 'ended')

    def __init__(self, snaplen, ifname, info, blocks, ended):
        self.snaplen = snaplen
        self.ifname = ifname
        self.info = info
        self.blocks = blocks
        self.ended = ended


def _refuse(text):
    return CaptureError('invalid_argument', 'not a spool this SDK reads: %s' % text)


def _parse(buf):
    """(snaplen, ifname, info, [(sequence number, offset, length)], ended) of a spool's bytes."""
    return _parse_from(lambda at, n: bytes(buf[at:at + n]), len(buf))


def _parse_from(get, end):
    """_parse() of a spool of end bytes that get(offset, n) reads n bytes of."""
    head = get(0, min(_HEAD.size, end))
    if len(head) < _HEAD.size or head[:len(_MAGIC)] != _MAGIC:
        raise _refuse('it starts with %s' % head[:8].hex())
    _, order, version, size, snaplen, _, name, text = _HEAD.unpack(head)
    if order != _BYTE_ORDER:
        raise _refuse('it was written on a machine of the other byte order')
    if version != _VERSION:
        raise _refuse('version %d (this SDK reads %d)' % (version, _VERSION))
    if size > end or size < _HEAD.size + name + text or size % _ALIGN:
        raise _refuse('a header of %d bytes' % size)
    texts = get(_HEAD.size, name + text)
    ifname = None
    if name:
        try:
            ifname = texts[:name].decode('utf-8')
        except ValueError:
            pass
        if not _an_ifname(ifname):
            raise _refuse('an interface name create() would not take: %r' % texts[:min(name, 80)])
    info = None
    if text:
        # the writer put describe(info) here; text it would not write is not a spool this SDK wrote, and would
        # otherwise surface later as a ValueError out of pcapng_header()
        try:
            description = texts[name:].decode('utf-8')
            info = pcap.parse_description(description)
            if pcap.describe(info) != description:
                raise ValueError(description)
        except ValueError:
            raise _refuse('an info text a capture file cannot carry: %r' % texts[name:name + 80]) from None
    blocks = []
    ended = _walk(get, size, end, blocks)
    return snaplen or None, ifname, info, blocks, ended


def _walk(get, at, end, blocks):
    while at < end:
        if at + _RECORD.size > end:
            return 'file_truncated'
        used, seq, _ = _RECORD.unpack(get(at, _RECORD.size))
        if used < _BLOCK_HDR:
            raise _refuse('a block of %d bytes at %d' % (used, at))
        nxt = at + _RECORD.size + used + _pad(used)
        if nxt > end:
            return 'file_truncated'
        if blocks and seq <= blocks[-1][0]:
            # the ring's sequence numbers rise: a block repeated or out of order would hand frames out twice
            raise _refuse('block %d at %d follows block %d' % (seq, at, blocks[-1][0]))
        blocks.append((seq, at + _RECORD.size, used))
        at = nxt
    return 'end_of_file'


def _load(path):
    _absolute('path', path)
    try:
        with open(path, 'rb') as f:
            return f.read()
    except OSError as error:
        raise CaptureError('permission' if isinstance(error, PermissionError) else 'invalid_argument',
                           'cannot read %s: %s' % (path, error.strerror or error), errno=error.errno) from None


def read(path):
    """The blocks of the spool at path (SpoolRead), held in memory: convert() maps a large spool instead."""
    data = _load(path)
    snaplen, ifname, info, blocks, ended = _parse(data)
    return SpoolRead(snaplen, ifname, info, [(seq, data[at:at + used]) for seq, at, used in blocks], ended)


def convert(path, out, format='pcapng'):
    """Write the frames of the spool at path into the new capture file out (absolute; never overwritten) as
    format, "pcapng" or "pcap", through the record writer of a capture into a file. Returns {path, format,
    frames, bytes, blocks, cut, malformed, ended}; ended says whether the spool ended whole or cut short. A block
    that is inconsistent raises CaptureError (its reason says how) and leaves no file at out, as does any
    failure or interrupt before the file is whole."""
    _absolute('out', out)
    if format not in pcap.FORMATS:
        raise CaptureError('invalid_argument', 'format must be one of %s, not %r' % (', '.join(pcap.FORMATS), format))
    _absolute('path', path)
    # The spool is read a block at a time, not held whole: a spool of gigabytes converts in the memory of one
    # block. Read, not mapped: a mapped spool that another process cuts short meanwhile ends the interpreter
    # with SIGBUS where a read comes back short and says so.
    src = []
    try:
        try:
            _impl.land(src, open, path, 'rb')
            size = os.fstat(src[0].fileno()).st_size
        except OSError as error:
            raise _unreadable(path, error) from None
        if size == 0:
            raise _refuse('the file is empty')
        return _convert_file(src[0].fileno(), size, path, out, format)
    finally:
        if src:
            src[0].close()


def _unreadable(path, error):
    return CaptureError('permission' if isinstance(error, PermissionError) else 'invalid_argument',
                        'cannot read %s: %s' % (path, error.strerror or error), errno=error.errno)


def _reader(fd, path):
    """get(offset, n) of the spool open at fd: n bytes from offset, or CaptureError when the file holds fewer
    there now than it held when the conversion began (it was cut short meanwhile)."""
    def get(at, n):
        parts, got = [], 0
        try:
            while got < n:                      # one read may return less than asked (Linux: 2 GiB at most)
                part = os.pread(fd, n - got, at + got)
                if not part:
                    break
                parts.append(part)
                got += len(part)
        except OSError as error:
            raise _unreadable(path, error) from None
        data = parts[0] if len(parts) == 1 else b''.join(parts)
        if len(data) < n:
            raise CaptureError('invalid_argument', '%s was cut short while it was converted: %d bytes at %d, '
                               'where %d were' % (path, len(data), at, n))
        return data
    return get


def _convert_file(src, end, path, out, format):
    get = _reader(src, path)
    snaplen, ifname, info, blocks, ended = _parse_from(get, end)
    stored = pcap.SNAP_ALL if snaplen is None else snaplen
    if format == 'pcap':
        kind, header = _py.PCAP, pcap.pcap_header(stored)
    else:
        kind, header = _py.PCAPNG, pcap.pcapng_header(stored, ifname, info)
    write = _impl.record_writer()               # asked once per file
    made = []
    done = False
    try:
        _make(out, made)
        fd = made[0].fileno()
        _send(fd, header)
        totals = _convert(fd, get, blocks, write, kind, [len(header), 0, 0, 0])
        made[0].close()
        done = True
    except BaseException as error:
        if made and not done:
            _quietly(made[0].close)
            _quietly(os.unlink, out)
        if isinstance(error, OSError) and not isinstance(error, CaptureError):
            raise CaptureError('kernel', 'writing %s failed: %s' % (out, error.strerror or error),
                               errno=error.errno) from None
        raise
    size, frames, cut, malformed = totals
    return {'path': out, 'format': format, 'frames': frames, 'bytes': size, 'blocks': len(blocks), 'cut': cut,
            'malformed': malformed, 'ended': ended}


def _convert(fd, get, blocks, write, kind, totals):
    # The loop of convert(), a function of its own: a loop is never put directly inside a block that cleans up.
    for _, at, used in blocks:
        n, nbytes, cut, malformed = write(fd, get(at, used), 0, used, kind, _NO_LIMIT, _NO_LIMIT)[:4]
        totals = [totals[0] + nbytes, totals[1] + n, totals[2] + cut, totals[3] + malformed]
    return totals
