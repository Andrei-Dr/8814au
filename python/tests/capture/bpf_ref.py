# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""A classic BPF interpreter for the tests: it knows only the instructions the SDK's compiler may emit.

Stricter than the kernel on purpose. The kernel ends a program with 0 when a load falls outside the frame,
which would make that frame vanish uncounted; here such a load raises Fault, so a test that runs a program
over many frames proves that no load can fall outside one. Any other instruction raises Fault too.
"""

ANC = 0xfffff000                # SKF_AD_OFF: loads from here on read facts about the packet, not its bytes
ANC_PKTTYPE = ANC + 4
ANC_HATYPE = ANC + 28
MASK = 0xffffffff


class Fault(Exception):
    pass


def run(insns, frame, hatype=None, pkttype=0):
    """The program's return value for this frame. hatype None = a packet without a device: the kernel ends
    the program with 0 at a load of the device's type."""
    a = x = 0
    mem = [0] * 16
    pc = 0
    for _ in range(len(insns) + 1):         # no backward jumps exist, so this many steps always suffice
        if pc >= len(insns):
            raise Fault('ran off the end of the program')
        code, jt, jf, k = insns[pc]
        pc += 1
        if code in (0x28, 0x30) and k >= ANC:           # ldh / ldb of an ancillary value
            if k == ANC_HATYPE:
                if hatype is None:
                    return 0
                a = hatype
            elif k == ANC_PKTTYPE:
                a = pkttype
            else:
                raise Fault('ancillary load %#x' % k)
        elif code == 0x30:                              # ldb [k]
            if k >= len(frame):
                raise Fault('ldb [%d] in a frame of %d bytes' % (k, len(frame)))
            a = frame[k]
        elif code == 0x80:                              # ld len
            a = len(frame)
        elif code == 0x64:                              # lsh #k
            a = (a << k) & MASK
        elif code == 0x4c:                              # or x
            a |= x
        elif code == 0x04:                              # add #k
            a = (a + k) & MASK
        elif code == 0x07:                              # tax
            x = a
        elif code == 0x87:                              # txa
            a = x
        elif code == 0x02:                              # st M[k]
            mem[k] = a
        elif code == 0x60:                              # ld M[k]
            a = mem[k]
        elif code == 0x61:                              # ldx M[k]
            x = mem[k]
        elif code == 0x15:                              # jeq #k
            pc += jt if a == k else jf
        elif code == 0x35:                              # jge #k
            pc += jt if a >= k else jf
        elif code == 0x3d:                              # jge x
            pc += jt if a >= x else jf
        elif code == 0x05:                              # ja
            pc += k
        elif code == 0x06:                              # ret #k
            return k
        elif code == 0x16:                              # ret a
            return a
        else:
            raise Fault('instruction %#04x is not one the compiler may emit' % code)
    raise Fault('the program did not end')
