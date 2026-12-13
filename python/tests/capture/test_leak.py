# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Leaks: a capture that runs for a long time, or is opened and closed many times, must not grow.

Frames go through the engine and are dropped again; afterwards nothing the engine allocated may still be there
(tracemalloc, by the engine's own files), no reference cycle may have been made (the collector, switched off
during the run, finds nothing), the process must not have grown, and no descriptor may be left.

RTL8814AU_LEAK_N sets the number of frames (default 100,000; the gate runs 1,000,000).
"""
import gc
import os
import resource
import shutil
import sys
import tempfile
import time
import tracemalloc
import unittest

import fakekernel
from onlinux import LINUX, packet_socket
from rtl8814au import pcap, radiotap
from rtl8814au._capture import _impl, _py, backend, bpf, frame, ring as ringmod, session
from rtl8814au._capture.frame import PyFrame
from rtl8814au._capture.ring import Ring

N = int(os.environ.get('RTL8814AU_LEAK_N', '100000'))
ENGINE = [tracemalloc.Filter(True, module.__file__)
          for module in (_py, _impl, backend, bpf, frame, ringmod, session, radiotap, pcap)]
OFDM = bytes.fromhex('00001200' '2e480000' '10' '6c' '6414' '4001' 'c9' '00' '0000')
BODY = bytes(78)


def rss_kb():
    if LINUX:
        with open('/proc/self/status') as f:
            for line in f:
                if line.startswith('VmRSS:'):
                    return int(line.split()[1])
    peak = resource.getrusage(resource.RUSAGE_SELF).ru_maxrss      # the peak: it can show growth, never hide it
    return peak // 1024 if sys.platform == 'darwin' else peak


def fds():
    return len(os.listdir('/proc/self/fd' if LINUX else '/dev/fd'))


class Watch(object):
    """Run `step(i)` warm-up + n times with the collector off, and say what was left behind."""

    def __init__(self, test, step, rounds, warm):
        for i in range(warm):
            step(i)
        gc.collect()
        gc.disable()
        try:
            tracemalloc.start(1)
            before = tracemalloc.take_snapshot().filter_traces(ENGINE)
            rss0, fds0 = rss_kb(), fds()
            for i in range(rounds):
                step(warm + i)
            after = tracemalloc.take_snapshot().filter_traces(ENGINE)
            self.rss_kb, self.fds = rss_kb() - rss0, fds() - fds0
            tracemalloc.stop()
            self.cycles = gc.collect()
        finally:
            gc.enable()
            tracemalloc.stop()
        grown = [d for d in after.compare_to(before, 'lineno') if d.size_diff > 0]
        self.bytes = sum(d.size_diff for d in grown)
        self.top = ['%s +%d B in %d blocks' % (d.traceback, d.size_diff, d.count_diff) for d in grown[:5]]
        test.assertEqual(self.cycles, 0, 'the run left reference cycles behind')
        # The engine's own allocations. What stays is bounded and does not depend on the length of the run:
        # the interpreter keeps freed dicts, lists and floats on free lists under the line that first made
        # them (about 12 kB here). A leak of one small object per frame or per capture is far above this.
        test.assertLess(self.bytes, 32768, self.top)
        test.assertLess(self.rss_kb, 1024, 'the process grew')
        test.assertEqual(self.fds, 0, 'descriptors were left open')


class Fake(unittest.TestCase):
    def test_frames_through_a_ring(self):
        fk = fakekernel.FakeKernel()
        ring = Ring(fk, block_bytes=65536, blocks=4, retire_ms=25, program=bpf.capture_program(803, 'full'),
                    clock=fk.clock)
        self.addCleanup(ring.close)
        per_block = 300
        seen = [0]

        def block(i):
            for _ in range(per_block):
                fk.deliver(OFDM + BODY)
            fk.tick()
            leased = ring.next(10)
            frames = _py.frames(leased._lease, leased.base, ring.block_bytes, 0, leased.frames, PyFrame)
            seen[0] += len(frames)
            frames[0].rtap['signal_dbm']                           # the lazy path, on some of them
            frames[1].to_json(payload=True)
            leased.view()
            if i % 50 == 0:
                ring.stats()
        watch = Watch(self, block, N // per_block, warm=20)
        ring.close()
        self.assertEqual(ring.accounting, 'exact')
        self.assertEqual(ring.frames_returned, seen[0])
        print('leak, fake ring: %d frames in %d blocks | engine +%d B, cycles %d, rss +%d kB, fds +%d'
              % (seen[0], ring.blocks_seen, watch.bytes, watch.cycles, watch.rss_kb, watch.fds))

    def test_frames_through_the_file_writer(self):
        fk = fakekernel.FakeKernel()
        ring = Ring(fk, block_bytes=65536, blocks=4, retire_ms=25, program=bpf.capture_program(803, 'full'),
                    clock=fk.clock)
        self.addCleanup(ring.close)
        null = os.open(os.devnull, os.O_WRONLY)
        self.addCleanup(os.close, null)
        per_block = 300
        seen = [0, 0]

        def block(i):
            for _ in range(per_block):
                fk.deliver(OFDM + BODY)
            fk.tick()
            leased = ring.next(10)
            n, size = _py.write_records(null, leased._lease, leased.base, ring.block_bytes, i % 2, 1 << 62,
                                        1 << 62)[:2]
            seen[0] += n
            seen[1] += size
            if i % 50 == 0:
                ring.stats()
        watch = Watch(self, block, N // per_block, warm=20)
        ring.close()
        self.assertEqual(ring.accounting, 'exact')
        self.assertEqual(ring.frames_returned, seen[0])
        print('leak, file writer: %d frames, %d bytes of records in %d blocks | engine +%d B, cycles %d, rss +%d kB, '
              'fds +%d' % (seen[0], seen[1], ring.blocks_seen, watch.bytes, watch.cycles, watch.rss_kb, watch.fds))

    def test_captures_into_files_opened_and_closed(self):
        tmp = tempfile.mkdtemp(prefix='rtl8814au-leak-')
        self.addCleanup(shutil.rmtree, tmp, True)
        info = {'rtw_api': '1.0+000000000000', 'srcversion': '0123456789ABCDEF0123456'}

        def one(i):
            fk = fakekernel.FakeKernel()
            fk.script.append(lambda: [fk.deliver(OFDM + BODY) for _ in range(40)] and fk.tick())
            path = '%s/%d' % (tmp, i)
            result = session._capture(fk, path, ('pcapng', 'pcap')[i % 2], None, None, 16, None, info, fk.clock)
            assert result.frames_written == 16 and result.capture.accounting == 'exact'
            result.to_json()
            os.unlink(path)
        watch = Watch(self, one, max(N // 50, 200), warm=50)
        print('leak, fake captures into files: %d captures | engine +%d B, cycles %d, rss +%d kB, fds +%d'
              % (max(N // 50, 200), watch.bytes, watch.cycles, watch.rss_kb, watch.fds))

    def test_samples_opened_and_closed(self):
        def one(i):
            fk = fakekernel.FakeKernel()
            fk.script.append(lambda: [fk.deliver(OFDM, 96) for _ in range(40)] and fk.tick())
            result = session._sample(fk, 16, 1000, False, fk.clock)
            assert len(result.frames) == 16 and result.capture.accounting == 'exact'
            result.to_json()
        rounds = max(N // 50, 2000)
        watch = Watch(self, one, rounds, warm=50)
        self.assertEqual(len(ringmod._LIVE), 0)                    # no closed capture is still on the fork list
        print('leak, fake samples: %d samples | engine +%d B, cycles %d, rss +%d kB, fds +%d'
              % (rounds, watch.bytes, watch.cycles, watch.rss_kb, watch.fds))

    def test_captures_that_fail_to_open(self):
        class NoMemory(fakekernel.FakeKernel):
            def open(self, *args):
                raise OSError(12, 'no memory for the ring')

        def one(i):
            try:
                session._sample(NoMemory(), 16, 1000, False, time.monotonic_ns)
            except Exception as error:
                assert error.errno == 12
        Watch(self, one, 500, warm=20)


class Real(unittest.TestCase):
    @packet_socket
    def test_frames_through_the_kernels_ring(self):
        import test_ring_real as real
        pid = real.flood()
        self.addCleanup(real.reap, pid)
        ring = real.open_ring('full', block_bytes=262144, blocks=16, retire_ms=20)
        self.addCleanup(ring.close, drain=False)
        seen = [0]

        def block(i):
            leased = None
            while leased is None:
                leased = ring.next(1000)
            frames = _py.frames(leased._lease, leased.base, ring.block_bytes, 0, leased.frames, PyFrame)
            seen[0] += len(frames)
            frames[0].rtap['signal_dbm']
        t0 = time.monotonic()
        blocks = 0
        for _ in range(20):
            block(0)
        per_block = max(seen[0] // 20, 1)
        watch = Watch(self, block, max(N // per_block, 50), warm=20)
        ring.close()
        self.assertEqual(ring.accounting, 'exact')
        self.assertEqual(ring.kernel_stored, ring.frames_returned + ring.frames_unread)
        print('leak, real ring: %d frames in %d blocks, %.1f s, dropped %d | engine +%d B, cycles %d, rss +%d kB, '
              'fds +%d' % (seen[0], ring.blocks_seen, time.monotonic() - t0, ring.kernel_dropped, watch.bytes,
                           watch.cycles, watch.rss_kb, watch.fds))

    @packet_socket
    def test_real_samples_opened_and_closed(self):
        import test_ring_real as real
        pid = real.flood()
        self.addCleanup(real.reap, pid)

        def one(i):
            result = session._sample(real.PacketBackend('lo', linktype=real.LO), 16, 2000, False, time.monotonic_ns)
            assert len(result.frames) == 16 and result.capture.accounting == 'exact', result.capture
        watch = Watch(self, one, 500, warm=50)
        print('leak, real samples: 500 samples | engine +%d B, cycles %d, rss +%d kB, fds +%d'
              % (watch.bytes, watch.cycles, watch.rss_kb, watch.fds))


if __name__ == '__main__':
    unittest.main()
