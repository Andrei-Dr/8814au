# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The kernel's side of a TPACKET_V3 ring, for the tests: blocks written in the kernel's layout.

Written from the uAPI structures (linux/if_packet.h): a block starts with a 48-byte tpacket_block_desc, each
frame with a 48-byte tpacket3_hdr; the frame's bytes lie tp_mac bytes behind its header; frames are chained by
tp_next_offset, which is 0 in the last one; everything is aligned to 16.
"""
import struct

USER, LOSING, TMO = 1, 4, 32            # TP_STATUS_USER, TP_STATUS_LOSING, TP_STATUS_BLK_TMO
BLOCK_HDR = struct.Struct('=IIIIIIQIIII')   # version, offset_to_priv, status, num_pkts, first, blk_len, seq, ts first, ts last
FRAME_HDR = struct.Struct('=IIIIIIHH')      # next, sec, nsec, snaplen, len, status, mac, net
FIRST = 48


def align16(n):
    return (n + 15) & ~15


def write_block(buf, base, frames, seq=1, status=USER, tp_mac=96):
    """Lay a closed block into buf at base. frames: (stored bytes, wire length, sec, nsec). Returns blk_len."""
    off = FIRST
    for i, (data, wire, sec, nsec) in enumerate(frames):
        slot = align16(tp_mac + len(data))
        nxt = 0 if i == len(frames) - 1 else slot
        FRAME_HDR.pack_into(buf, base + off, nxt, sec, nsec, len(data), wire, 1, tp_mac, tp_mac + 14)
        buf[base + off + tp_mac:base + off + tp_mac + len(data)] = data
        off += slot
    first = frames[0][2:] if frames else (0, 0)
    last = frames[-1][2:] if frames else (0, 0)
    BLOCK_HDR.pack_into(buf, base, 1, 0, status, len(frames), FIRST, off, seq, first[0], first[1], last[0], last[1])
    return off
