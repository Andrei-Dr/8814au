# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The per-frame jobs of the capture engine in pure Python: always there, and what the C helper is checked
against.

harvest() turns one closed block of a TPACKET_V3 ring into a table of its frames. It trusts nothing the block
says: every length and offset is checked against the block before it is used, the frame count bounds the
loop, and a block that lies is refused with RingCorrupt instead of being read past its end or walked forever.

frames() makes the frame objects of a block, and write_records() writes its frames to a file as pcap or
pcapng records. Neither walks anything itself: harvest() is the one walk.
"""
import array
import os
import struct

from .. import pcap
from ..errors import CaptureError

# One row per frame in the harvest table, WORDS unsigned 32-bit values:
#   0 offset of the frame's bytes from the start of the ring    4 tp_nsec
#   1 bytes stored (cap_len)                                    5 tp_status
#   2 bytes on the interface (len)                              6 shape word: it_len if the stored bytes begin
#   3 tp_sec                                                      with a radiotap header of that length, else 0
#                                                               7 reserved, 0
WORDS = 8

# linux/if_packet.h: struct tpacket_block_desc (48 bytes) and the start of struct tpacket3_hdr (48 bytes)
_BLOCK = struct.Struct('=IIIIII')           # version, offset_to_priv, block_status, num_pkts, offset_to_first_pkt, blk_len
_FRAME = struct.Struct('=IIIIIIH')          # tp_next_offset, tp_sec, tp_nsec, tp_snaplen, tp_len, tp_status, tp_mac
_BLOCK_HDR = 48
_FRAME_HDR = 48
_IT_LEN = struct.Struct('<H')
_ROW = struct.Struct('=8I')                # one table row, written in place
_CLOSING = struct.Struct('=I')              # the length that closes a pcapng block

# The radiotap presence bits the signal count reads (include/net/ieee80211_radiotap.h): the dBm antenna signal
# (field 5), the A-MPDU status (field 20), and the three that say what the next presence word is.
_P_SIGNAL = 1 << 5
_P_AMPDU = 1 << 20
_P_RADIOTAP_NS = 1 << 29
_P_VENDOR_NS = 1 << 30
_P_EXT = 1 << 31
_P_WORDS = 16                               # presence words read at most; a longer chain is not judged
NO_SIGNAL_NONE, NO_SIGNAL_AMPDU, NO_SIGNAL_UNKNOWN = 0, 1, 2


def no_signal(view, at, cap, wire):
    """How the frame whose stored bytes are view[at:at + cap] (wire bytes on the air) stands on signal, read from
    the presence words of its radiotap header alone (no field is decoded): NO_SIGNAL_AMPDU when no word of the
    radiotap namespace names a dBm antenna signal and the first names an A-MPDU status, NO_SIGNAL_UNKNOWN when
    neither, NO_SIGNAL_NONE when one names a signal or the header cannot be judged: not all of it stored, not a
    radiotap header (the malformed count's test), or a presence chain that leaves the header or runs past
    _P_WORDS words. A word behind one with bit 29 starts the radiotap namespace again (another antenna: its bit
    5 is a per-chain signal); behind one with bit 30 it is a vendor's; behind one with neither it goes on
    numbering the same namespace, where bit 5 is field 37, no signal. The C helper does the same
    (cap_no_signal())."""
    if cap < 8:
        return NO_SIGNAL_NONE
    it_len = view[at + 2] | view[at + 3] << 8
    if view[at] or it_len < 8 or it_len > wire or it_len > cap:
        return NO_SIGNAL_NONE
    first = None
    radiotap = True                         # the namespace of the word read now
    base = 0                                # the field number of its bit 0
    off = at + 4
    for _ in range(_P_WORDS):
        if off + 4 > at + it_len:
            return NO_SIGNAL_NONE
        word = view[off] | view[off + 1] << 8 | view[off + 2] << 16 | view[off + 3] << 24
        off += 4
        if first is None:
            first = word
        if radiotap and base == 0 and word & _P_SIGNAL:
            return NO_SIGNAL_NONE
        if not word & _P_EXT:
            return NO_SIGNAL_AMPDU if first & _P_AMPDU else NO_SIGNAL_UNKNOWN
        if word & _P_RADIOTAP_NS:
            radiotap, base = True, 0
        elif word & _P_VENDOR_NS:
            radiotap, base = False, 0
        else:
            base += 32
    return NO_SIGNAL_NONE


class RingCorrupt(CaptureError):
    """A ring block whose own header or frame chain is inconsistent. reason is one of: block_len, first_offset,
    chain, frame_header, frame_data, frame_lengths, sequence."""

    def __init__(self, reason, detail):
        CaptureError.__init__(self, 'kernel', 'ring block is inconsistent (%s): %s' % (reason, detail))
        self.reason = reason


def check_block(count, first, used, block_bytes):
    """What a block header must satisfy before anything else in the block is believed."""
    if used > block_bytes:
        raise RingCorrupt('block_len', 'blk_len %d in a block of %d bytes' % (used, block_bytes))
    if first < _BLOCK_HDR or first > used:
        raise RingCorrupt('first_offset', 'first frame at %d, block header %d, blk_len %d' % (first, _BLOCK_HDR, used))
    if count > (used - first) // _FRAME_HDR:
        raise RingCorrupt('chain', '%d frames in %d bytes' % (count, used - first))


def _in_ring(ring, base, block_bytes):
    """The first check of every walk: the whole block lies in the ring. frames() and write_records() make it
    before they size anything by the count the block's header claims."""
    if base < 0 or base + block_bytes > len(ring) or block_bytes < _BLOCK_HDR:
        raise RingCorrupt('block_len', 'a block of %d bytes at %d in a ring of %d' % (block_bytes, base, len(ring)))


def _at_least_zero(name, value):
    if value < 0:
        raise ValueError('%s must be 0 or more, not %d' % (name, value))


def harvest(ring, base, block_bytes, table):
    """Fill table (an array of unsigned 32-bit words, WORDS per frame) for the block at ring[base:] and
    return the number of frames. Raises RingCorrupt for a block that is inconsistent, ValueError for a table
    too small for the block's frames."""
    _in_ring(ring, base, block_bytes)
    _, _, _, count, first, used = _BLOCK.unpack_from(ring, base)
    check_block(count, first, used, block_bytes)
    if table.itemsize != 4 or len(table) < WORDS * count:
        raise ValueError('the table holds %d words, %d frames need %d' % (len(table), count, WORDS * count))
    unpack, pack = _FRAME.unpack_from, _ROW.pack_into
    off = first
    row = 0
    for i in range(count):
        if off + _FRAME_HDR > used:
            raise RingCorrupt('frame_header', 'frame %d of %d at %d, blk_len %d' % (i, count, off, used))
        nxt, sec, nsec, cap, wire, status, mac = unpack(ring, base + off)
        if mac < _FRAME_HDR or off + mac + cap > used:
            raise RingCorrupt('frame_data', 'frame %d: %d bytes at %d + %d, blk_len %d' % (i, cap, off, mac, used))
        if cap > wire:
            raise RingCorrupt('frame_lengths', 'frame %d: %d bytes stored of %d' % (i, cap, wire))
        data = base + off + mac
        shape = 0
        if cap >= 8 and not ring[data]:
            it_len = _IT_LEN.unpack_from(ring, data + 2)[0]
            if 8 <= it_len <= cap:
                shape = it_len
        pack(table, row, data, cap, wire, sec, nsec, status, shape, 0)
        row += 4 * WORDS
        if i + 1 < count:
            if nxt < mac + cap:
                raise RingCorrupt('chain', 'frame %d of %d: next offset %d, the frame takes %d' % (i, count, nxt, mac + cap))
            off += nxt
    return count


def frames(ring, base, block_bytes, start, limit, cls):
    """Frames start to start + limit of the block at ring[base:], as instances of cls. Each owns a copy of its
    stored bytes, so it stays valid when the block goes back to the kernel. Raises RingCorrupt as harvest()
    does, and then makes no frame at all. Raises ValueError for a start or limit below zero."""
    _at_least_zero('start', start)
    _at_least_zero('limit', limit)
    _in_ring(ring, base, block_bytes)
    count = _BLOCK.unpack_from(ring, base)[3]
    if count > block_bytes // _FRAME_HDR:
        raise RingCorrupt('chain', '%d frames in a block of %d bytes' % (count, block_bytes))
    table = array.array('I', bytes(4 * WORDS * count))
    harvest(ring, base, block_bytes, table)
    out = []
    # Both views end with this block of code, also when it raises: a view left alive would pin the ring. The loop
    # is a function of its own because no loop sits directly in a block that cleans up (an interrupt at a loop's
    # closing jump there can skip the release).
    with memoryview(ring) as view, memoryview(table) as rows:
        with rows.cast('B') as raw:
            _make(out.append, cls, view, raw[4 * WORDS * start:4 * WORDS * (start + limit)])
    return out


def _make(add, cls, view, rows):
    """frames()' loop: hands add an instance of cls for each harvest row in rows, its bytes copied out of view."""
    new = cls.__new__
    for at, cap, wire, sec, nsec, _, _, _ in _ROW.iter_unpack(rows):
        frame = new(cls)
        frame.ts_ns = sec * 1000000000 + nsec
        frame.len = wire
        frame.cap_len = cap
        frame.data = view[at:at + cap].tobytes()
        add(frame)


PCAP, PCAPNG = 0, 1                         # the kinds of record write_records() writes

try:
    _IOV_MAX = os.sysconf('SC_IOV_MAX')     # buffers one writev call takes
except (AttributeError, ValueError, OSError):
    _IOV_MAX = 16
if _IOV_MAX < 16:
    _IOV_MAX = 16                           # POSIX guarantees this many
_PACKET_ROOM = (pcap.PACKET_OVERHEAD + 3 + 3) & ~3      # scratch bytes per pcapng record: its head, up to 3
#                                                         bytes of padding and the closing length


def _send(fd, iov, total):
    """Write every buffer of iov, total bytes in all, and empty the list. A write call that takes only a
    part is followed by one for the rest."""
    while iov:
        sent = os.writev(fd, iov)
        if sent >= total:
            break
        total -= sent
        done = 0
        while sent >= iov[done].nbytes:
            sent -= iov[done].nbytes
            done += 1
        del iov[:done]
        if sent:
            iov[0] = iov[0][sent:]
    del iov[:]


def write_records(fd, ring, base, block_bytes, kind, limit, room):
    """Write the frames of the block at ring[base:] to the file descriptor fd as records of kind (PCAP or
    PCAPNG), from the block's first frame on: at most limit frames, and at most room bytes, stopping before
    the record that would cross it. Returns (frames written, bytes written, cut, malformed, no_signal,
    no_signal_ampdu), the last four counted over the frames written: cut = fewer bytes were stored than the frame
    had; malformed = the stored bytes do not begin a radiotap header (version not 0, it_len below 8 or beyond the
    frame's own length), judged only where at least 4 bytes were stored; no_signal = frames whose radiotap header
    names no signal field, no_signal_ampdu = those of them that carry an A-MPDU status (no_signal()).

    The frame bytes go from the ring to the file without a copy in between (writev); only the record headers
    are laid out here. Raises ValueError for a limit below zero, RingCorrupt as harvest() does, before a byte
    is written, and OSError when a write fails: how much of the block reached the file is then unknown, and
    the caller cuts the file back to where it was. No view of the ring outlives the call, however it ends."""
    if kind != PCAP and kind != PCAPNG:
        raise ValueError('kind must be PCAP or PCAPNG, not %r' % (kind,))
    _at_least_zero('limit', limit)
    _in_ring(ring, base, block_bytes)
    count = _BLOCK.unpack_from(ring, base)[3]
    if count > block_bytes // _FRAME_HDR:
        raise RingCorrupt('chain', '%d frames in a block of %d bytes' % (count, block_bytes))
    table = array.array('I', bytes(4 * WORDS * count))
    harvest(ring, base, block_bytes, table)
    n = min(count, limit)
    heads = bytearray((pcap.RECORD.size if kind == PCAP else _PACKET_ROOM) * n)
    # Every slice of the ring made here is in this one list, and the list is emptied on every way out: an
    # exception's traceback keeps the locals of the functions it passed through alive, and a slice left in one
    # would pin the ring.
    iov = []
    try:
        with memoryview(ring) as view, memoryview(heads) as head, memoryview(table) as rows:
            with rows.cast('B') as raw:
                return _records(fd, kind, view, heads, head, raw[:4 * WORDS * n], room, iov)
    finally:
        del iov[:]


def _records(fd, kind, view, heads, head, rows, room, iov):
    # The loop of write_records(), a function of its own: CPython 3.12 to 3.14 leave the closing jump of a loop
    # whose body ends in an `if` outside the handlers of the blocks around it, and an interrupt that arrives
    # there would pass the release of the views and the clearing of iov by. Here no block is around the loop;
    # the caller's blocks are around this call.
    step = pcap.RECORD.size if kind == PCAP else _PACKET_ROOM
    record, packet, closing = pcap.RECORD.pack_into, pcap.PACKET.pack_into, _CLOSING.pack_into
    overhead, block_type = pcap.PACKET_OVERHEAD, pcap.PACKET_BLOCK
    frames = written = pending = cut = malformed = quiet = quiet_ampdu = 0
    at_head = 0
    for at, cap, wire, sec, nsec, _, shape, _ in _ROW.iter_unpack(rows):
        if kind == PCAP:
            size = 16 + cap
            if written + pending + size > room:
                break
            record(heads, at_head, sec, nsec, cap, wire)
            iov.append(head[at_head:at_head + 16])
            if cap:
                iov.append(view[at:at + cap])
        else:
            pad = -cap & 3
            size = overhead + cap + pad
            if written + pending + size > room:
                break
            ts = sec * 1000000000 + nsec
            packet(heads, at_head, block_type, size, 0, ts >> 32, ts & 0xffffffff, cap, wire)
            closing(heads, at_head + 28 + pad, size)
            iov.append(head[at_head:at_head + 28])
            if cap:
                iov.append(view[at:at + cap])
            iov.append(head[at_head + 28:at_head + 32 + pad])
        at_head += step
        pending += size
        frames += 1
        if cap < wire:
            cut += 1
        if not shape and cap >= 4:
            it_len = view[at + 2] | view[at + 3] << 8
            if view[at] or it_len < 8 or it_len > wire:
                malformed += 1
        how = no_signal(view, at, cap, wire)
        if how:
            quiet += 1
            if how == NO_SIGNAL_AMPDU:
                quiet_ampdu += 1
        if len(iov) + 3 > _IOV_MAX:
            _send(fd, iov, pending)
            written += pending
            pending = 0
    if iov:
        _send(fd, iov, pending)
        written += pending
    return frames, written, cut, malformed, quiet, quiet_ampdu
