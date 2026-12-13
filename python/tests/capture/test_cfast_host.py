# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The C core of the capture helper under the address and undefined-behavior sanitizers.

The core has no Python in it, so it is built here as a plain program (cfast_host.c), as strict C99 with every
warning an error, and run over the same inputs equivalence() uses. Each ring is allocated at exactly its
size, and each block is also run alone, cut out of its ring: a read one byte outside it stops the run. What
the program prints for every input is held against the Python implementation, so this is a second comparison
of the two, made without the Python binding in between.

    RTL8814AU_REQUIRE_SANITIZERS=1   no compiler, or sanitizers that do not start, fail instead of skipping
"""
import array
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import time
import unittest
import zlib

import bounded
from rtl8814au import radiotap
from rtl8814au._capture import _equiv, _py
from rtl8814au._capture.frame import PyFrame

HERE = os.path.dirname(os.path.abspath(__file__))
# the helper's sources: two directories up in the repository; one up where the tests lie in one flat directory
CORE = [d for d in (os.path.join(HERE, up, 'src', 'rtl8814au', '_capture', '_cfast')
                    for up in (os.path.join(os.pardir, os.pardir), os.pardir)) if os.path.isdir(d)][0]
FLAGS = ['-std=c99', '-pedantic', '-Wall', '-Wextra', '-Werror', '-Wconversion', '-Wshadow', '-g', '-O1',
         '-fno-omit-frame-pointer', '-fsanitize=address,undefined', '-fno-sanitize-recover=all']
ENV = dict(os.environ, ASAN_OPTIONS='detect_leaks=0:abort_on_error=0', UBSAN_OPTIONS='print_stacktrace=1')
PROBE = 'int main(void) { return 0; }\n'


RUN_SECONDS = 900               # no run of the program may wait for ever (a gate must end)
OUTPUT_CAP = 64 << 20           # nor fill the test's memory: the most kept of a stream (the inputs print ~4 MiB)
STARTS = 3                      # tries of a run whose sanitizer runtime faulted before the program began


def run(cmd, seconds):
    """The finished compiler, its stderr after its stdout, or None when it did not end in time."""
    ran = bounded.run(cmd, seconds, OUTPUT_CAP)
    if ran.stopped == 'time':
        return None
    return subprocess.CompletedProcess(cmd, ran.returncode, ran.stdout + ran.stderr)


def started(cmd):
    """Did this sanitized program start, run and end, promptly?"""
    ran = bounded.run(cmd, 20, 1 << 16, env=ENV)
    return ran.stopped is None and ran.returncode == 0


def runtime_fault(ran):
    """Did the sanitizer runtime fail before the program began? Its own SEGV handler faulting again prints
    "AddressSanitizer:DEADLYSIGNAL" without end and never a report; a shadow that collides with a mapping
    aborts with "ASan cannot proceed correctly". Both come from an address layout the runtime cannot use
    (an older runtime under a kernel's random layout), not from the program: a finding in the program prints
    an "ERROR: AddressSanitizer" report."""
    if b'ERROR: AddressSanitizer:' in ran.stderr:
        return False
    return b'AddressSanitizer:DEADLYSIGNAL' in ran.stderr or b'ASan cannot proceed correctly' in ran.stderr


def unavailable(test, why):
    if os.environ.get('RTL8814AU_REQUIRE_SANITIZERS') == '1':
        test.fail('%s, and RTL8814AU_REQUIRE_SANITIZERS=1 forbids skipping this run' % why)
    test.skipTest(why)


def expected(case, sink):
    """The three lines cfast_host prints for an input, from the Python implementation."""
    ring, base, block_bytes, _, _, rows, kind, most, room = case
    table = array.array('I', b'\xee' * (4 * _py.WORDS * rows))
    try:
        count, reason, said = _py.harvest(ring, base, block_bytes, table), '-', ''
    except _py.RingCorrupt as error:
        count, reason, said = -1, error.reason, str(error).split('): ', 1)[1]
    except ValueError as error:
        count, reason, said = -1, '', str(error)
    lines = ['H %d %s %08x | %s' % (count, reason, zlib.crc32(table.tobytes()), said)]
    try:
        frames = _py.frames(ring, base, block_bytes, 0, 1 << 62, PyFrame)
    except _py.RingCorrupt as error:
        lines.append('W -1 %s 00000000 | %s' % (error.reason, str(error).split('): ', 1)[1]))
    else:
        table = array.array('I', bytes(4 * _py.WORDS * len(frames)))
        _py.harvest(ring, base, block_bytes, table)
        crc = 0
        for i, frame in enumerate(frames):
            at, cap, wire, sec, nsec = table[i * _py.WORDS:i * _py.WORDS + 5]
            crc = zlib.crc32(struct.pack('<QIIII', at, cap, wire, sec, nsec) + frame.data, crc)
        lines.append('W %d - %08x | ' % (len(frames), crc))
    try:
        counts = _py.write_records(sink.w, ring, base, block_bytes, kind, most, room)
        lines.append('R %d %d %d %d %d %d %08x' % (counts + (zlib.crc32(sink.take()),)))
    except _py.RingCorrupt as error:
        lines.append('R -1 %s | %s' % (error.reason, str(error).split('): ', 1)[1]))
    except ValueError as error:
        lines.append('R ! %s' % str(error).split()[0])
    return [line.rstrip() for line in lines]


def alone(case):
    """The input's block cut out of its ring, when it has one that lies inside it: the block and nothing
    around it."""
    ring, base, block_bytes = case[:3]
    if base < 0 or block_bytes < 48 or base + block_bytes > len(ring):
        return None
    return (ring[base:base + block_bytes], 0, block_bytes) + case[3:]


FLOOD = 'import sys\nwhile True:\n    sys.stderr.write("==1==AddressSanitizer:DEADLYSIGNAL\\n")\n'


class Bounds(unittest.TestCase):
    """What a run of the program may cost the test: its time and the memory its output takes, both bounded,
    whatever the program does (it is a child here that floods, hangs or ends)."""

    def test_a_program_that_prints_without_end_is_stopped_at_the_cap(self):
        began = time.monotonic()
        ran = bounded.run([sys.executable, '-c', FLOOD], 120, 1 << 20)
        self.assertLess(time.monotonic() - began, 60)
        self.assertEqual(ran.stopped, 'output')
        self.assertEqual(len(ran.stderr), 1 << 20)
        self.assertIsNotNone(ran.returncode)                    # killed and reaped
        self.assertTrue(runtime_fault(ran))

    def test_a_program_that_never_ends_is_stopped_at_the_deadline(self):
        began = time.monotonic()
        ran = bounded.run([sys.executable, '-c', 'import time; time.sleep(600)'], 1, 1 << 20)
        self.assertLess(time.monotonic() - began, 30)
        self.assertEqual((ran.stopped, ran.stdout, ran.stderr), ('time', b'', b''))

    def test_a_program_that_ends_gives_all_it_printed(self):
        code = 'import os, sys\nos.write(1, b"x" * 300000)\nos.write(2, b"e")\nsys.exit(3)\n'
        ran = bounded.run([sys.executable, '-c', code], 120, 1 << 20)
        self.assertEqual((ran.stopped, ran.returncode, len(ran.stdout), ran.stderr), (None, 3, 300000, b'e'))

    def test_a_report_of_the_program_is_never_taken_for_a_runtime_that_did_not_start(self):
        report = (b'AddressSanitizer:DEADLYSIGNAL\n=================================================================\n'
                  b'==7==ERROR: AddressSanitizer: SEGV on unknown address 0x000000000000\n')
        self.assertFalse(runtime_fault(bounded.Ran(1, b'', report, None)))
        self.assertTrue(runtime_fault(bounded.Ran(1, b'', b'==7==Shadow memory range interleaves with an existing '
                                                  b'memory mapping. ASan cannot proceed correctly. ABORTING.\n', None)))
        self.assertFalse(runtime_fault(bounded.Ran(0, b'H 1\n', b'', None)))


class UnderTheSanitizers(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.mkdtemp(prefix='rtl8814au-cfast-host-')
        cls.addClassCleanup(shutil.rmtree, cls.tmp, True)
        cls.why = cls.program = None
        cls.fixed = False
        cc = os.environ.get('CC', 'cc').split()
        if shutil.which(cc[0]) is None:
            cls.why = 'no C compiler (%s)' % cc[0]
            return
        # Do sanitized programs start here at all? An old sanitizer runtime can fail, or spin for good, under
        # a kernel's random address layout. So: where the layout can be fixed (setarch -R) that way is taken
        # whenever it works; a start that fails or does not end in time counts as "they do not start"; and no
        # run below can wait for ever (a run that times out is a failure of that run).
        probe = os.path.join(cls.tmp, 'probe')
        with open(probe + '.c', 'w') as f:
            f.write(PROBE)
        built = run(cc + FLAGS + ['-o', probe, probe + '.c'], 120)
        if built is None or built.returncode != 0:
            cls.why = 'the compiler cannot build with the sanitizers: %s' % (
                'no answer in time' if built is None else built.stdout.decode('utf-8', 'replace')[-300:])
            return
        setarch = shutil.which('setarch')
        fixed = [setarch, os.uname().machine, '-R'] if setarch else None
        cls.launch = None
        for launch in ([fixed] if fixed else []) + [[]]:
            if all(started(launch + [probe]) for _ in range(3)):
                cls.launch = launch
                break
        cls.fixed = bool(cls.launch)            # the address layout is fixed (setarch -R): one start, no retry
        if cls.launch is None:
            cls.why = 'sanitized programs do not start on this system'
            return
        program = os.path.join(cls.tmp, 'cfast_host')
        built = run(cc + FLAGS + ['-I' + CORE, '-o', program, os.path.join(HERE, 'cfast_host.c'),
                                  os.path.join(CORE, 'core.c')], 300)
        # with the sanitizers there, the core must build: as C99, without a warning
        assert built is not None and built.returncode == 0, built and built.stdout.decode('utf-8', 'replace')[-2000:]
        cls.program = program

    def run_program(self, path):
        """The program over the file at path, bounded in time and output (bounded.run), and passed: it ended
        by itself, with 0 and nothing on stderr. Under a random address layout an older sanitizer runtime can
        fault before the program begins (runtime_fault): that start is tried again, STARTS times in all, and
        is then "sanitizers that do not start here", not a finding in the program."""
        for _ in range(1 if self.fixed else STARTS):
            done = bounded.run(self.launch + [self.program, path], RUN_SECONDS, OUTPUT_CAP, env=ENV)
            if self.fixed or not runtime_fault(done):
                break
        else:
            unavailable(self, 'the sanitizer runtime faulted before the program began in %d of %d starts under '
                        'a random address layout (setarch -R is not allowed here): %s' % (
                            STARTS, STARTS, done.stderr[:200].decode('utf-8', 'replace')))
        said = done.stderr.decode('utf-8', 'replace')[-3000:]
        self.assertIsNone(done.stopped, 'the run was stopped (%s): %s' % (done.stopped, said))
        self.assertEqual(done.returncode, 0, said)
        self.assertEqual(done.stderr, b'')
        return done

    def run_inputs(self, cases):
        if self.program is None:
            unavailable(self, self.why)
        path = os.path.join(self.tmp, 'inputs.txt')
        with open(path, 'w', encoding='ascii') as f:
            f.write('# a comment line, and an empty one\n\n')
            f.write(''.join(_equiv.line_of(case) + '\n' for case in cases))
        done = self.run_program(path)
        got = [line.rstrip() for line in done.stdout.decode('ascii').splitlines()]
        self.assertEqual(len(got), 3 * len(cases))
        sink = _equiv.Sink()
        self.addCleanup(sink.close)
        for i, case in enumerate(cases):
            self.assertEqual(got[3 * i:3 * i + 3], expected(case, sink), 'input %d: %s' % (i, _equiv.line_of(case)[:200]))

    def test_the_packages_inputs_in_their_rings_and_alone(self):
        rounds = int(os.environ.get('RTL8814AU_FUZZ_N', '6000'))
        cases = [case for _, case in _equiv.kept()] + [case for _, case in _equiv.corpus(rounds)]
        cut = [c for c in (alone(case) for case in cases) if c is not None]
        self.assertGreater(len(cut), rounds // 2)
        self.run_inputs(cases + cut)

    def run_lines(self, lines):
        if self.program is None:
            unavailable(self, self.why)
        path = os.path.join(self.tmp, 'headers.txt')
        with open(path, 'w', encoding='ascii') as f:
            f.write(''.join(line + '\n' for line in lines))
        done = self.run_program(path)
        got = done.stdout.decode('ascii').splitlines()
        self.assertEqual(len(got), len(lines))
        return got

    def test_radiotap_values_are_read_where_the_layout_says_and_never_outside_the_header(self):
        rounds = int(os.environ.get('RTL8814AU_FUZZ_N', '6000')) // 2
        lines, want, loose = [], [], []
        rng = _equiv._Rand(312)
        for _, (buf, off) in _equiv.headers(rounds):
            layout = radiotap._Layout(buf, off)
            packed = layout.packed
            # the header alone, at its exact size: a read behind it_len stops the run
            header = buf[off:off + layout.it_len]
            lines.append('A %s 0 %d %s' % (packed.hex(), len(header), header.hex()))
            want.append('A ' + ' '.join('-' if v is None else str(v) for v in layout.record(header, 0)))
            # one byte short: a value that reaches the last byte is refused, and nothing is read there
            lines.append('A %s 0 %d %s' % (packed.hex(), len(header) - 1, header[:-1].hex()))
            reaches_end = any(at + radiotap._SIZE[code] == layout.it_len for _, at, code in layout.table)
            want.append('A ! beyond' if reaches_end else want[-1])
            # a table that lies (a byte of it changed), and bytes that are no table: any answer, never a crash
            lie = bytearray(packed)
            lie[rng.below(len(lie))] = rng.below(256)
            loose.append('A %s 0 %d %s' % (bytes(lie).hex(), len(header), header.hex()))
            loose.append('A %s %d %d %s' % (bytes(lie[:rng.below(len(lie) + 1)]).hex() or '-', rng.below(4),
                                            rng.below(len(header) + 2), header.hex()))
        self.assertGreater(want.count('A ! beyond'), rounds // 4)
        self.assertEqual(self.run_lines(lines), want)
        got = self.run_lines(loose)
        self.assertTrue(all(line.startswith('A') for line in got))
        self.assertGreater(sum(1 for line in got if line.startswith('A !')), rounds // 4)

    def test_edges_of_the_arguments(self):
        block = bytearray(1024)
        _equiv.lay_block(block, 0, [(b'\x00\x00\x08\x00' + bytes(4), 8, 1, 2), (b'', 0, 3, 4)], 48)
        full = bytearray(1024)
        frames, room = [], 1024 - 48
        while room >= 48:                           # frames with no bytes, up to the block's last byte
            frames.append((b'', 0, 5, 6))
            room -= 48
        _equiv.lay_block(full, 0, frames, 48)
        ring = bytes(block)
        cases = [(ring, 0, 1024, 0, 1, 64), (ring, 0, 1024, 0, 1, 2), (ring, 0, 1024, 0, 1, 1), (ring, 0, 1024, 0, 1, 0),
                 (b'', 0, 1024, 0, 1, 4), (b'', 0, 0, 0, 1, 0), (ring[:47], 0, 47, 0, 1, 4), (ring[:48], 0, 48, 0, 1, 4),
                 (ring, 1, 1023, 0, 1, 4), (ring, 1024, 1024, 0, 1, 4), (ring, 1024 - 48, 48, 0, 1, 4),
                 (ring, -(1 << 62), 1 << 62, 0, 1, 4), (ring, 1 << 62, 1 << 62, 0, 1, 4),
                 (ring, 0, -(1 << 62), 0, 1, 4), (ring, 0, -1, 0, 1, 4), (ring, 0, -48, 0, 1, 4), (ring, 0, -49, 0, 1, 4),
                 (bytes(full), 0, 1024, 0, 1, len(frames)), (bytes(full), 0, 1024, 0, 1, len(frames) - 1)]
        # a block without frames and a size below zero: "no block of that size holds even no frame"
        empty = bytearray(1024)
        _equiv.lay_block(empty, 0, [], 48)
        cases += [(bytes(empty), 0, size, 0, 1, 4) for size in (1024, 48, 47, 1, 0, -1, -47, -48, -49, -1024)]
        # each with both kinds of record, whole; then the writer's own edges on the two good blocks
        cases = [case + (kind, 1 << 62, 1 << 62) for case in cases for kind in (_py.PCAP, _py.PCAPNG)]
        for good in (ring, bytes(full)):
            for kind in (_py.PCAP, _py.PCAPNG, 2, -1, 1 << 40):
                for most in (0, 1, 2, 3, 1 << 62, -1):
                    for room in (-(1 << 62), -1, 0, 15, 16, 23, 24, 31, 32, 39, 40, 41, 76, 1 << 62):
                        cases.append((good, 0, 1024, 0, 1, 4, kind, most, room))
        self.run_inputs(cases)


if __name__ == '__main__':
    unittest.main()
