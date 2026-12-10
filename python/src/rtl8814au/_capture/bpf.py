# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The capture filter: classic BPF programs, assembled here and run by the kernel on every frame.

The kernel runs the socket's filter before it counts or copies a frame, and the program's return value is the
number of bytes it stores. So the cut happens in the kernel: a capture that wants only the radiotap header
never has a frame body copied out of the driver's buffer.

Every program has the same parts:

    guard   the frame comes from a radiotap interface and is not one we sent, else REJECT
    shape   at least 8 bytes, radiotap version 0, 8 <= it_len <= the frame's length, else KEEP ALL
    accept  return the bytes to store

A program that stores a plain byte count of every frame has no shape part: it reads no byte of the frame.

Two rules hold for every program. No load can fall outside the frame: the kernel ends a program with 0 on
such a load, which would make the frame vanish uncounted, so the length is tested before the first load. And a
frame whose header the filter cannot follow is kept whole, never dropped: the reader then reports it as
malformed.
"""
import array
import struct

from ..errors import CaptureError

__all__ = ['SNAP_ALL', 'DROP_ALL', 'assemble', 'encode', 'fprog', 'capture_program', 'shape_program']

SNAP_ALL = 262144                       # more than any frame: "store all of it"

# instruction codes (linux/filter.h, linux/bpf_common.h)
_LDH_ABS, _LDB_ABS, _LD_LEN, _LD_MEM = 0x28, 0x30, 0x80, 0x60
_ST, _TAX = 0x02, 0x07
_LSH_K, _OR_X = 0x64, 0x4c
_JEQ_K, _JGE_K, _JGE_X = 0x15, 0x35, 0x3d
_RET_K, _RET_A = 0x06, 0x16
_RETURNS = (_RET_K, _RET_A)
# loads at SKF_AD_OFF and up read facts about the packet instead of its bytes
_AD_OFF = 0xfffff000
_AD_PKTTYPE, _AD_HATYPE = _AD_OFF + 4, _AD_OFF + 28
_PACKET_OUTGOING = 4

_INSN = struct.Struct('=HBBI')          # struct sock_filter: code, jt, jf, k

# the one instruction that stores nothing: attached first when a capture closes
DROP_ALL = ((_RET_K, 0, 0, 0),)


def assemble(lines):
    """Lines are instructions (code, jt, jf, k) or labels (name,). A jump target may be a label; it becomes
    the distance from the next instruction. Jumps go forward only and at most 255 instructions far."""
    at, labels = 0, {}
    for line in lines:
        if len(line) == 1:
            if line[0] in labels:
                raise ValueError('label %r is defined twice' % (line[0],))
            labels[line[0]] = at
        else:
            at += 1
    out = []
    for line in lines:
        if len(line) == 1:
            continue
        code, jt, jf, k = line
        here = len(out) + 1
        hops = []
        for target in (jt, jf):
            if isinstance(target, str):
                if target not in labels:
                    raise ValueError('no label %r' % (target,))
                target = labels[target] - here
                if not 0 <= target <= 255:
                    raise ValueError('a jump of %d instructions at instruction %d (0 to 255 forward only)'
                                     % (target, here - 1))
            hops.append(target)
        out.append((code, hops[0], hops[1], k))
    if not out or out[-1][0] not in _RETURNS:
        raise ValueError('a program must end in a return')
    return tuple(out)


def encode(insns):
    """The program as the kernel's array of struct sock_filter."""
    return b''.join(_INSN.pack(*insn) for insn in insns)


def fprog(insns):
    """(struct sock_fprog as bytes, the array it points at). The caller hands the first to SO_ATTACH_FILTER
    and keeps the second alive until that call has returned."""
    keep = array.array('B', encode(insns))
    return struct.pack('HP', len(insns), keep.buffer_info()[0]), keep


def _shape(store):
    if type(store) is int:
        # A byte count, as `tcpdump -s N`: the kernel stores min(the frame's length, N) of every frame. No
        # byte of the frame is looked at, so nothing can be misread and no frame is treated differently.
        if not 1 <= store <= 0xffffffff:
            raise CaptureError('invalid_argument',
                               'a byte count to store must be 1 to %d, not %d' % (0xffffffff, store))
        return [(_RET_K, 0, 0, store), ('reject',), (_RET_K, 0, 0, 0)]
    if store == 'radiotap':
        accept = [(_LD_MEM, 0, 0, 0), (_RET_A, 0, 0, 0)]                # the header's own length
    elif store == 'full':
        accept = [(_RET_K, 0, 0, SNAP_ALL)]
    else:
        raise CaptureError('invalid_argument', 'store must be "radiotap", "full" or a byte count, not %r'
                           % (store,))
    return [
        (_LD_LEN, 0, 0, 0),
        (_JGE_K, 0, 'keep_all', 8),                                     # before any load from the frame
        (_LDB_ABS, 0, 0, 0),
        (_JEQ_K, 0, 'keep_all', 0),                                     # radiotap version
        (_LDB_ABS, 0, 0, 3),
        (_LSH_K, 0, 0, 8),
        (_TAX, 0, 0, 0),
        (_LDB_ABS, 0, 0, 2),
        (_OR_X, 0, 0, 0),                                               # A = it_len (classic BPF loads are big-endian)
        (_JGE_K, 0, 'keep_all', 8),
        (_ST, 0, 0, 0),                                                 # M[0] = it_len
        (_TAX, 0, 0, 0),
        (_LD_LEN, 0, 0, 0),
        (_JGE_X, 0, 'keep_all', 0),                                     # the header lies inside the frame
    ] + accept + [
        ('reject',),
        (_RET_K, 0, 0, 0),
        ('keep_all',),
        (_RET_K, 0, 0, SNAP_ALL),
    ]


def shape_program(store):
    """The program without its guard. The guard needs a device, so on a socket that has none (the socket pair
    the tests judge programs on) it would end every run; this is the part such a socket can run."""
    return assemble(_shape(store))


def capture_program(linktype, store):
    """The filter of a capture on an interface of this link type. store: "radiotap" keeps the radiotap header
    of each frame, "full" the whole frame, a whole number that many bytes of every frame."""
    guard = [
        (_LDH_ABS, 0, 0, _AD_HATYPE),
        (_JEQ_K, 0, 'reject', linktype),                                # an interface that left monitor mode delivers nothing
        (_LDB_ABS, 0, 0, _AD_PKTTYPE),
        (_JEQ_K, 'reject', 0, _PACKET_OUTGOING),                        # kernels without PACKET_IGNORE_OUTGOING
    ]
    return assemble(guard + _shape(store))
