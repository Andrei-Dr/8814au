# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The comparison behind equivalence(): the installed C helper against the pure-Python implementation.

Both are given the same inputs and must give the same answers: the same harvest table for a ring block, or
the same refusal, word for word; the same frames; the same bytes in a capture file, with the same counts;
and the same raw record for a radiotap header. The inputs are made here, so the check runs on any box
with nothing but the package: ring blocks as the kernel lays them out, most of them then damaged the way a
block can lie (a length, an offset or a count that is not true), with arguments at and beyond their edges.
They come from a fixed seed, so "input 153" names the same block everywhere. equiv_inputs.txt beside this
file holds every input that ever made the two sides differ; those are run first, on every run.

Nothing here opens a socket or needs a privilege, and compare() does not raise: whatever a helper does with
an input, an exception included, is an answer, and it either equals the Python implementation's or not.
"""
import array
import os
import struct

from . import _py
from .. import radiotap
from .frame import Frame, PyFrame, helper_frame

SEED = 8814
ROUNDS = 2000                   # inputs made per run; RTL8814AU_EQUIV_N in the environment says otherwise
JOBS = ('parser', 'harvest', 'writer')      # the jobs of engine_info() that are compared here

_BLOCK = struct.Struct('=IIIIIIQIIII')      # tpacket_block_desc with tpacket_hdr_v1, as the kernel writes it
_FRAME = struct.Struct('=IIIIIIHH')         # the start of tpacket3_hdr
_FIRST = 48
_U16, _U32 = struct.Struct('=H'), struct.Struct('=I')
_MASK = (1 << 64) - 1

# Radiotap headers as this driver writes them (legacy without signal, OFDM with signal, HT, VHT with chains),
# and stored bytes that are no radiotap header.
_HEADERS = tuple(bytes.fromhex(text) for text in (
    '000012000e48000000028509a00000000000',
    '000012002e480000106c64144001c9000000',
    '00001600' + '5a' * 18, '00002400' + 'a5' * 32, '00004000' + '3c' * 60,
    '0000080000000000',
    # two presence words: a per-chain signal behind a radiotap namespace word, and bit 5 of a continued
    # namespace (field 37, no signal): the no-signal count follows the chain
    '00001400' + '000010a0' + '20080000' + '00' * 8, '00001400' + '00001080' + '20000000' + '00' * 8,
    '01001200', '00000700aabbccdd', '0000ffff00000000', '0000', '',
))
_SIZES = (0, 1, 3, 4, 7, 8, 9, 14, 18, 24, 36, 60, 100, 300)
_MACS = (48, 48, 74, 82, 88, 96, 96, 96, 120)
_VALUES = (0, 1, 7, 8, 16, 47, 48, 49, 96, 144, 1023, 1024, 4095, 4096, 0x7fff, 0xffff)
_KINDS = (_py.PCAP, _py.PCAPNG, _py.PCAP, _py.PCAPNG, _py.PCAP, _py.PCAPNG, 2, -1)
_WINDOWS = ((0, 1 << 62), (0, 1 << 62), (0, 1 << 62), (0, 1), (1, 2), (2, 1000), (0, 0), (5, 0), (-1, 5), (-3, 2),
            (1, -1), (0, -(1 << 62)), (1 << 62, 1 << 62), (-(1 << 62), 1 << 62), (3, 3))


class _Rand(object):
    """A small generator of the same numbers everywhere (xorshift64*): the corpus is a function of the seed."""

    def __init__(self, seed):
        self.state = ((seed + 1) * 0x9E3779B97F4A7C15) & _MASK or 1

    def below(self, n):
        s = self.state
        s ^= s >> 12
        s ^= (s << 25) & _MASK
        s ^= s >> 27
        self.state = s
        return ((s * 0x2545F4914F6CDD1D) & _MASK) % n

    def pick(self, seq):
        return seq[self.below(len(seq))]


def lay_block(buf, base, frames, tp_mac=96):
    """Lay a closed block into buf at base, as the kernel does. frames: (stored bytes, bytes on the
    interface, seconds, nanoseconds). Returns blk_len."""
    off = _FIRST
    for i, (data, wire, sec, nsec) in enumerate(frames):
        slot = (tp_mac + len(data) + 15) & ~15
        nxt = 0 if i == len(frames) - 1 else slot
        _FRAME.pack_into(buf, base + off, nxt, sec, nsec, len(data), wire, 1, tp_mac, tp_mac + 14)
        buf[base + off + tp_mac:base + off + tp_mac + len(data)] = data
        off += slot
    first = frames[0][2:] if frames else (0, 0)
    last = frames[-1][2:] if frames else (0, 0)
    _BLOCK.pack_into(buf, base, 1, 0, 1, len(frames), _FIRST, off, 1, first[0], first[1], last[0], last[1])
    return off


def blocks_of(payloads, block_bytes=4096, tp_mac=96):
    """Inputs that carry the given stored-byte strings as frames, in order, as many per block as fit. For a
    caller that has headers of its own to put through both sides (the driver's own, in the tests)."""
    batch, used = [], _FIRST
    for data in list(payloads) + [None]:
        slot = 0 if data is None else (tp_mac + len(data) + 15) & ~15
        if data is None or used + slot > block_bytes:
            if batch:
                buf = bytearray(block_bytes)
                lay_block(buf, 0, [(d, len(d) + 4, 1765238400, 7 * i) for i, d in enumerate(batch)], tp_mac)
                for kind in (_py.PCAP, _py.PCAPNG):
                    yield bytes(buf), 0, block_bytes, 0, 1 << 62, len(batch), kind, 1 << 62, 1 << 62
            batch, used = [], _FIRST
        if data is not None:
            batch.append(data)
            used += slot


def _made(rng):
    """One input: (ring, base, block_bytes, start, limit, table rows, kind of record, frames to write at
    most, bytes to write at most). The first three are for all, then two for frames(), one for harvest(),
    three for write_records()."""
    size = rng.pick((1024, 1024, 4096))
    count = rng.below(9 if size == 1024 else 24)
    tp_mac = rng.pick(_MACS)
    frames, used = [], _FIRST
    for _ in range(count):
        data = rng.pick(_HEADERS)
        if rng.below(4):
            data = data + bytes([rng.below(256)]) * rng.pick(_SIZES)
        elif rng.below(2):
            data = data[:rng.below(len(data) + 1)]
        slot = (tp_mac + len(data) + 15) & ~15
        if used + slot > size:
            break
        used += slot
        wire = len(data) + rng.pick((0, 0, 0, 4, 1500))
        frames.append((data, wire, 1765238400 + rng.below(3), rng.below(1000000000)))
    block = bytearray(size)
    used = lay_block(block, 0, frames, tp_mac)
    damaged = rng.below(10) < 6
    if damaged:
        for _ in range(rng.pick((1, 1, 2, 3))):
            where = rng.below(13)
            if where >= 10 and frames:              # a lie right at an edge: one frame's place in the block
                frame, off = rng.below(len(frames)), _FIRST
                for data, _, _, _ in frames[:frame]:
                    off += (tp_mac + len(data) + 15) & ~15
                cap = len(frames[frame][0])
                slot = (tp_mac + cap + 15) & ~15
                at, width, value = rng.pick((
                    (20, _U32, off + rng.below(slot + 2)),                  # blk_len ends inside this frame
                    (off, _U32, max(used - off - rng.below(64), 0)),        # the next header begins at the block's end
                    (off, _U32, tp_mac + cap + rng.below(3) - 1),           # the next offset: just the frame's size
                    (off + 24, _U16, max(used - off - cap + rng.below(5) - 2, 0) & 0xffff),     # the bytes end at blk_len
                    (off + 12, _U32, frames[frame][1] + rng.below(3) - 1),  # stored: about what the frame had
                    (off + 12, _U32, max(used - off - tp_mac + rng.below(5) - 2, 0)),
                    (16, _U32, _FIRST + rng.below(3) - 1), (16, _U32, used + rng.below(3) - 1),
                    (12, _U32, (used - _FIRST) // 48 + rng.below(3) - 1)))
                if at + width.size <= size:
                    width.pack_into(block, at, max(value, 0) & ((1 << 8 * width.size) - 1))
                continue
            if where < 3:                           # the block header: frame count, first offset, blk_len
                at, width = rng.pick((12, 16, 20)), _U32
            elif where < 8 and frames:              # one frame's header: next, stored, length, data offset
                frame, off = rng.below(len(frames)), _FIRST
                for data, _, _, _ in frames[:frame]:
                    off += (tp_mac + len(data) + 15) & ~15
                at, width = rng.pick(((off, _U32), (off + 12, _U32), (off + 16, _U32), (off + 24, _U16),
                                      (off + tp_mac, _U16), (off + tp_mac + 2, _U16)))
            else:                                   # anywhere
                at, width = rng.below(size - 4), rng.pick((_U16, _U32))
            value = rng.pick(_VALUES) if rng.below(4) else rng.below(1 << (8 * width.size))
            if rng.below(8) == 0:
                value = (used + rng.below(33) - 16) & 0xffff
            if at + width.size <= size:
                width.pack_into(block, at, value)
    # the block lies between two others: an answer that names a byte outside it is wrong, not only different
    ring = b'\xaa' * size + bytes(block) + b'\xaa' * size
    base, block_bytes = size, size
    if rng.below(12) == 0:
        base = rng.pick((0, size, size, 2 * size, 3 * size - 40, 3 * size, size + 1, -1, -size, 1 << 40))
        # never far beyond the ring: the Python side sizes a table by what a block of block_bytes could hold
        block_bytes = rng.pick((size, size, 0, 47, 48, 49, size - 1, size + 16, 2 * size, 3 * size, -size, 4 * size))
    start, limit = rng.pick(_WINDOWS)
    rows = rng.pick((64, 64, 64, 64, len(frames), max(len(frames) - 1, 0), 0))
    kind = rng.pick(_KINDS)
    most = rng.pick((1 << 62, 1 << 62, 1 << 62, 1 << 62, len(frames), max(len(frames) - 1, 0), 1, 0, -1))
    room = (1 << 62) if rng.below(3) else rng.pick((0, 15, 16, 31, 32, rng.below(used + 400), rng.below(200), -1))
    return ring, base, block_bytes, start, limit, rows, kind, most, room


def corpus(rounds, seed=SEED):
    """(name, input) for the inputs made from the seed. Input i is the same on every box."""
    for i in range(rounds):
        yield 'input %d' % i, _made(_Rand(seed * 1000003 + i))


def _kept_lines(path):
    if path is None:
        path = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'equiv_inputs.txt')
    with open(path, encoding='ascii') as file:
        lines = file.read().splitlines()
    for number, line in enumerate(lines, 1):
        line = line.strip()
        if line and not line.startswith('#'):
            yield number, line


def kept(path=None):
    """(name, input) for every ring block in equiv_inputs.txt: one per line, `base block_bytes start limit
    rows kind most room ring-as-hex`; a line that begins with # is a comment."""
    for number, line in _kept_lines(path):
        if not line.startswith('rtap '):
            yield 'kept input %d' % number, parse(line)


def kept_headers(path=None):
    """(name, (buffer, offset)) for every radiotap header in equiv_inputs.txt: `rtap offset buffer-as-hex`."""
    for number, line in _kept_lines(path):
        if line.startswith('rtap '):
            yield 'kept input %d' % number, parse_header(line)


def header_line(case):
    """A radiotap header input as one line of equiv_inputs.txt."""
    return 'rtap %d %s' % (case[1], bytes(case[0]).hex())


def parse_header(line):
    fields = line.split()
    return (bytes.fromhex(fields[2]) if len(fields) > 2 else b''), int(fields[1])


def _header(rng):
    """One radiotap header that the rule can follow, of a random shape: any of the fields the rule knows in
    the first presence word, then up to four further words (a per-chain signal and antenna, now and then
    other fields), every byte behind the presence words random. Returns (buffer, offset of the header)."""
    words = [0]
    for bit in range(len(radiotap._FIELDS)):
        if rng.below(100) < (55 if bit in radiotap.DECODED else 12):
            words[0] |= 1 << bit
    for _ in range(rng.pick((0, 0, 0, 1, 2, 3, 4))):
        words.append((1 << 5 | 1 << 11) if rng.below(8) else 1 << rng.below(len(radiotap._FIELDS)) | 1 << 5)
    at = 4 + 4 * len(words)
    for word in words:
        for bit in range(len(radiotap._FIELDS)):
            if word >> bit & 1:
                size, align = radiotap._FIELDS[bit]
                at = ((at + align - 1) & -align) + size
    body = bytes([rng.below(256) for _ in range(at - 4 - 4 * len(words))])
    last = len(words) - 1
    head = b''.join([struct.pack('<I', word | (0 if i == last else 0xa0000000)) for i, word in enumerate(words)])
    header = struct.pack('<BBH', 0, 0, at) + head + body
    front = bytes([0xee]) * rng.pick((0, 0, 1, 3, 96))
    return front + header + bytes([0x77]) * rng.pick((0, 0, 4, 40)), len(front)


def headers(rounds, seed=SEED):
    """(name, (buffer, offset)) for the radiotap headers made from the seed."""
    for i in range(rounds):
        yield 'header %d' % i, _header(_Rand(seed * 7919 + i))


def recorded(mod, case):
    """The raw record of the header at case = (buffer, offset): through the helper mod's apply, or through
    the layout's own unpack for mod None. The layout is the rule's, made for this header alone."""
    buf, off = case
    try:
        layout = radiotap._Layout(buf, off)
    except radiotap.RadiotapError as error:
        return 'refused', error.reason              # by the rule, before either side reads a value
    try:
        if mod is None:
            record = layout.record(buf, off)
        else:
            record = mod.apply(layout.packed, buf, off, layout.it_len)
        return type(record), [(type(value), value) for value in record]
    except Exception as error:
        return _said(error)


def header_differs(mod, case):
    """Do the helper's apply and the Python unpack read this header differently?"""
    return recorded(mod, case) != recorded(None, case)


def compare_headers(mod, cases):
    """Run every (name, (buffer, offset)) of cases through apply and through the Python unpack. Returns as
    compare() does."""
    inputs = differences = 0
    first = None
    for name, case in cases:
        inputs += 1
        if header_differs(mod, case):
            differences += 1
            if first is None:
                first = name, header_line(case)
    return inputs, differences, first


def line_of(case):
    """An input as one line of equiv_inputs.txt."""
    ring, base, block_bytes, start, limit, rows, kind, most, room = case
    return '%d %d %d %d %d %d %d %d %s' % (base, block_bytes, start, limit, rows, kind, most, room, bytes(ring).hex())


def parse(line):
    fields = line.split()
    ring = bytes.fromhex(fields[8]) if len(fields) > 8 else b''
    return (ring,) + tuple(int(field) for field in fields[:8])


class Sink(object):
    """Where the two record writers write: a pipe, read back whole after each. No file system is needed.
    Neither end blocks, so an input whose records were more than a pipe holds ends in the same error on both
    sides and never in a wait. (The inputs made here stay far below that.)"""

    def __init__(self):
        self.r, self.w = os.pipe()
        os.set_blocking(self.r, False)
        os.set_blocking(self.w, False)

    def take(self):
        chunks = []
        while True:
            try:
                chunk = os.read(self.r, 65536)
            except BlockingIOError:
                chunk = b''
            if not chunk:
                return b''.join(chunks)
            chunks.append(chunk)

    def close(self):
        os.close(self.r)
        os.close(self.w)


def _said(error):
    return type(error).__name__, getattr(error, 'reason', None), str(error)


def _harvested(harvest, case):
    ring, base, block_bytes, _, _, rows = case[:6]
    table = array.array('I', b'\xee' * (4 * _py.WORDS * rows))
    try:
        answer = harvest(ring, base, block_bytes, table)
    except Exception as error:
        answer = _said(error)
    return answer, table.tobytes()              # the rows written before a refusal count too


def _framed(frames, cls, case):
    ring, base, block_bytes, start, limit = case[:5]
    try:
        made = frames(ring, base, block_bytes, start, limit, cls)
        return [(isinstance(frame, Frame), type(frame.data), frame.ts_ns, frame.len, frame.cap_len, frame.data)
                for frame in made]
    except Exception as error:
        return _said(error)


def _written(write, case, sink):
    ring, base, block_bytes = case[:3]
    kind, most, room = case[6:]
    try:
        answer = write(sink.w, ring, base, block_bytes, kind, most, room)
        answer = (type(answer), tuple(answer)) if isinstance(answer, tuple) else answer
    except Exception as error:
        answer = _said(error)
    return answer, sink.take()                  # what reached the file counts, also before a refusal


def answers(mod, case, sink, jobs=JOBS):
    """What the helper mod, or the Python implementation for mod None, answers to one ring block, job by job
    (the parser job has inputs of its own: compare_headers)."""
    out = []
    if 'harvest' in jobs:
        if mod is None:
            out += [_harvested(_py.harvest, case), _framed(_py.frames, PyFrame, case)]
        else:
            out += [_harvested(mod.harvest, case), _framed(mod.frames, helper_frame(mod.FrameBase), case)]
    if 'writer' in jobs:
        out.append(_written(_py.write_records if mod is None else mod.write_records, case, sink))
    return out


def differs(mod, case, sink, jobs=JOBS):
    """Do the helper and the Python implementation answer this input differently, in the jobs given? A
    helper that cannot even be asked differs."""
    want = answers(None, case, sink, jobs)
    try:
        return answers(mod, case, sink, jobs) != want
    except Exception:
        sink.take()
        return True


def _compared(mod, cases, sink, jobs):
    inputs = differences = 0
    first = None
    for name, case in cases:
        inputs += 1
        if differs(mod, case, sink, jobs):
            differences += 1
            if first is None:
                first = name, line_of(case)
    return inputs, differences, first


def compare(mod, cases, jobs=JOBS):
    """Run every (name, input) of cases through both sides, in the jobs given. Returns (inputs, differences,
    the first difference as (name, line) or None)."""
    sink = Sink()
    try:
        return _compared(mod, cases, sink, jobs)        # the loop itself is not inside this block
    finally:
        sink.close()


def rounds_wanted():
    try:
        return max(int(os.environ.get('RTL8814AU_EQUIV_N', '')), 1)
    except ValueError:
        return ROUNDS


def run(mod, jobs, rounds=None):
    """equivalence()'s result for the helper mod, which does the given jobs of engine_info()."""
    unknown = [job for job in jobs if job not in JOBS]
    if unknown or not jobs:
        # a helper this version cannot check is not vouched for
        what = 'does jobs this version of the SDK cannot compare (%s)' % ', '.join(unknown) if unknown else \
            'does none of the jobs this version of the SDK knows'
        return {'status': 'fail', 'inputs': 0, 'differences': 0, 'first': None,
                'verdict': 'capture broken: the installed C helper %s' % what}
    rounds = rounds_wanted() if rounds is None else rounds
    try:
        seen = compare(mod, kept(), jobs)
        made = compare(mod, corpus(rounds), jobs)
        if 'parser' in jobs:
            for part in (compare_headers(mod, kept_headers()), compare_headers(mod, headers(rounds))):
                made = made[0] + part[0], made[1] + part[1], made[2] or part[2]
    except Exception as error:                  # the inputs could not be made or read: nothing was shown
        return {'status': 'fail', 'inputs': 0, 'differences': 0, 'first': None,
                'verdict': 'capture broken: the C helper could not be compared with the Python '
                           'implementation (%s: %s)' % (type(error).__name__, error)}
    inputs, differences = seen[0] + made[0], seen[1] + made[1]
    first = seen[2] or made[2]
    if differences:
        return {'status': 'fail', 'inputs': inputs, 'differences': differences, 'first': first[1],
                'verdict': 'capture broken: the C and Python parsers disagree on %d inputs (first: %s)'
                           % (differences, first[0])}
    return {'status': 'pass', 'inputs': inputs, 'differences': 0, 'first': None,
            'verdict': 'the C helper and the Python implementation agree on %d inputs' % inputs}
