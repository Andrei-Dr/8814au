# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The per-frame jobs of the capture engine in pure Python: always there, and what the C helper is checked
against.

harvest() turns one closed block of a TPACKET_V3 ring into a table of its frames. It trusts nothing the block
says: every length and offset is checked against the block before it is used, the frame count bounds the
loop, and a block that lies is refused with RingCorrupt instead of being read past its end or walked forever.

frames() makes the frame objects of a block. It walks nothing itself: harvest() is the one walk.
"""
import array
import struct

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


def harvest(ring, base, block_bytes, table):
    """Fill table (an array of unsigned 32-bit words, WORDS per frame) for the block at ring[base:] and
    return the number of frames. Raises RingCorrupt for a block that is inconsistent, ValueError for a table
    too small for the block's frames."""
    if base < 0 or base + block_bytes > len(ring) or block_bytes < _BLOCK_HDR:
        raise RingCorrupt('block_len', 'a block of %d bytes at %d in a ring of %d' % (block_bytes, base, len(ring)))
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
    does, and then makes no frame at all."""
    if base < 0 or base + _BLOCK_HDR > len(ring):
        raise RingCorrupt('block_len', 'a block at %d in a ring of %d' % (base, len(ring)))
    count = _BLOCK.unpack_from(ring, base)[3]
    if count > block_bytes // _FRAME_HDR:
        raise RingCorrupt('chain', '%d frames in a block of %d bytes' % (count, block_bytes))
    table = array.array('I', bytes(4 * WORDS * count))
    harvest(ring, base, block_bytes, table)
    out = []
    new, add = cls.__new__, out.append
    # Both views end with this block of code, also when it raises: a view left alive would pin the ring.
    with memoryview(ring) as view, memoryview(table) as rows:
        with rows.cast('B') as raw:
            for at, cap, wire, sec, nsec, _, _, _ in _ROW.iter_unpack(raw[4 * WORDS * start:4 * WORDS * (start + limit)]):
                frame = new(cls)
                frame.ts_ns = sec * 1000000000 + nsec
                frame.len = wire
                frame.cap_len = cap
                frame.data = view[at:at + cap].tobytes()
                add(frame)
    return out
