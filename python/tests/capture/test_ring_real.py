# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The engine on a real packet ring: the kernel is the other side, on the loopback interface.

The loopback interface has link type 772, which the backend takes as a parameter, and a frame sent on it comes
back to every packet socket. So the open sequence, the filter's cut, the counters, the freeze, the close and
the identity stored == returned + unread are all judged by the kernel here. Needs Linux and CAP_NET_RAW.

Where tcpdump is installed, the same traffic is captured by both at once and compared record by record.
"""
import errno
import os
import resource
import shutil
import signal
import socket
import struct
import subprocess
import tempfile
import time
import unittest

import interrupts
from onlinux import packet_socket
from rtl8814au._capture import _impl, _py, backend as backendmod, bpf, ring as ringmod, session
from rtl8814au._capture.backend import PacketBackend
from rtl8814au._capture.frame import PyFrame
from rtl8814au._capture.ring import Ring

LO = 772                                    # ARPHRD_LOOPBACK
OFDM = bytes.fromhex('00001200' '2e480000' '10' '6c' '6414' '4001' 'c9' '00' '0000')
MAGIC = b'rtl8814au-capture-test'


def frame(i, size=96):
    body = bytes.fromhex('80000000' 'ffffffffffff' '020000000002' '020000000002' '0000') + MAGIC + struct.pack('<I', i)
    return OFDM + body + bytes(max(size - len(OFDM) - len(body), 0))


def number(data):
    at = data.find(MAGIC)
    return struct.unpack_from('<I', data, at + len(MAGIC))[0] if at >= 0 else None


def sender():
    sock = socket.socket(socket.AF_PACKET, socket.SOCK_RAW)
    sock.bind(('lo', 0))
    return sock


def open_ring(store='full', block_bytes=65536, blocks=4, retire_ms=10, linktype=LO):
    return Ring(PacketBackend('lo', linktype=LO), block_bytes=block_bytes, blocks=blocks, retire_ms=retire_ms,
                program=bpf.capture_program(linktype, store))


def read(ring, want, wait_ms=2000):
    """Frames until `want` of ours have come or nothing more comes within wait_ms."""
    out = []
    deadline = time.monotonic() + wait_ms / 1000.0
    while len(out) < want and time.monotonic() < deadline:
        block = ring.next(50)
        if block is not None:
            out += [f for f in _py.frames(block._lease, block.base, ring.block_bytes, 0, block.frames, PyFrame)
                    if number(f.data) is not None or len(f.data) < 60]
    return out


def flood(seconds=300):
    """A child that sends frames on the loopback interface until it is killed. Returns its pid. It also ends by
    itself: when the process that started it is gone, and after `seconds` in any case, so a test run that dies
    cannot leave a flood behind."""
    parent = os.getpid()
    pid = os.fork()
    if pid:
        return pid
    try:
        sock = sender()
        deadline = time.monotonic() + seconds
        i = 0
        while True:
            sock.send(frame(i))
            i += 1
            if not i & 1023 and (os.getppid() != parent or time.monotonic() > deadline):
                break
    finally:
        os._exit(0)


def reap(pid):
    os.kill(pid, signal.SIGKILL)
    os.waitpid(pid, 0)


def fds():
    return len(os.listdir('/proc/self/fd'))


def maps():
    with open('/proc/self/maps') as f:
        return sum(1 for _ in f)


def rss_kb():
    with open('/proc/self/status') as f:
        for line in f:
            if line.startswith('VmRSS:'):
                return int(line.split()[1])


class Real(unittest.TestCase):
    tx = None

    def send(self, n, start=0, size=96):
        # the sending socket is opened by the first test that sends, not in setUp: a test that must skip
        # (no packet socket here) has to be able to skip before anything is opened
        if self.tx is None:
            self.tx = sender()
            self.addCleanup(self.tx.close)
        for i in range(start, start + n):
            self.tx.send(frame(i, size))

    @packet_socket
    def test_frames_arrive_whole_and_in_order(self):
        ring = open_ring('full')
        self.addCleanup(ring.close, drain=False)
        self.send(200)
        got = read(ring, 200)
        self.assertEqual([f.data for f in got], [frame(i) for i in range(200)])
        self.assertTrue(all(f.len == f.cap_len == 96 for f in got))
        self.assertEqual(got[7].rtap['signal_dbm'], -55)
        self.assertGreater(got[1].ts_ns, got[0].ts_ns - 1)
        self.assertLess(abs(got[0].ts_ns - time.time_ns()), 5 * 10**9)             # the kernel's wall clock
        ring.close()
        self.assertEqual((ring.kernel_stored, ring.frames_returned, ring.frames_unread, ring.kernel_dropped,
                          ring.accounting), (200, 200, 0, 0, 'exact'))

    @packet_socket
    def test_the_kernel_cuts_to_the_radiotap_header(self):
        ring = open_ring('radiotap')
        self.addCleanup(ring.close, drain=False)
        self.send(20, size=300)
        self.tx.send(b'\x01' + frame(99)[1:])           # a header the filter cannot follow is kept whole
        got = read(ring, 21)
        self.assertEqual([(f.cap_len, f.len) for f in got[:20]], [(18, 300)] * 20)
        self.assertEqual([f.data for f in got[:20]], [OFDM] * 20)
        self.assertEqual((got[20].cap_len, got[20].len, got[20].rtap_error), (96, 96, 'version'))

    @packet_socket
    def test_an_interface_of_another_link_type_delivers_nothing(self):
        # the filter's guard: a program for link type 803 on this interface stores no frame at all
        ring = open_ring('full', linktype=803)
        self.addCleanup(ring.close, drain=False)
        self.send(50)
        self.assertEqual(read(ring, 1, wait_ms=200), [])
        ring.close()
        self.assertEqual((ring.kernel_stored, ring.kernel_dropped, ring.accounting), (0, 0, 'exact'))

    @packet_socket
    def test_a_ring_nobody_reads_drops_and_says_so(self):
        ring = open_ring('full', block_bytes=4096, blocks=2)
        self.addCleanup(ring.close, drain=False)
        self.send(500)
        time.sleep(0.05)
        ring.close()
        self.assertEqual(ring.kernel_stored + ring.kernel_dropped, 500)
        self.assertGreater(ring.kernel_dropped, 300)
        self.assertGreaterEqual(ring.ring_freezes, 1)
        self.assertEqual((ring.frames_returned, ring.frames_unread, ring.accounting),
                         (0, ring.kernel_stored, 'exact'))

    @packet_socket
    def test_an_interrupt_around_a_statistics_read_loses_no_count(self):
        # The kernel clears its counters when they are read. Wherever an interrupt arrives in that read, what
        # the kernel answered is counted: sent == stored + dropped, by the kernel's own numbers.
        files = (ringmod.__file__, backendmod.__file__, _impl.__file__)

        def run(n):
            ring = open_ring('full', block_bytes=4096, blocks=2)
            self.addCleanup(ring.close, drain=False)
            self.send(300)
            time.sleep(0.02)
            with interrupts.Trap(files, n, 'arrival') as trap:
                try:
                    ring.stats()
                except KeyboardInterrupt:
                    pass
            self.send(50, start=300)
            time.sleep(0.02)
            ring.close()
            return ring, trap
        ring, trap = run(-1)
        self.assertGreaterEqual(trap.count, 5)
        self.assertGreater(ring.kernel_dropped, 100)            # there was something to lose
        for n in range(trap.count):
            ring, trap = run(n)
            self.assertIsNotNone(trap.fired, n)
            self.assertEqual((ring.kernel_stored + ring.kernel_dropped, ring.accounting), (350, 'exact'), trap.fired)
            self.assertEqual(ring.kernel_stored, ring.frames_returned + ring.frames_unread, trap.fired)

    @packet_socket
    def test_a_reader_that_falls_behind_and_catches_up(self):
        ring = open_ring('full', block_bytes=4096, blocks=2)
        self.addCleanup(ring.close, drain=False)
        seen = []
        for burst in range(5):
            self.send(120, start=1000 * burst)
            seen += [number(f.data) for f in read(ring, 1000, wait_ms=100)]
        ring.close()
        self.assertEqual(seen, sorted(seen))                                        # what was stored, in order
        self.assertEqual(len(seen), ring.frames_returned)
        self.assertEqual(ring.kernel_stored + ring.kernel_dropped, 600)
        self.assertEqual(ring.kernel_stored, ring.frames_returned + ring.frames_unread)
        self.assertEqual(ring.accounting, 'exact')
        self.assertGreater(ring.kernel_dropped, 0)

    @packet_socket
    def test_two_captures_each_get_every_frame(self):
        a, b = open_ring('full'), open_ring('radiotap')
        self.addCleanup(a.close, drain=False)
        self.addCleanup(b.close, drain=False)
        self.send(60)
        self.assertEqual([number(f.data) for f in read(a, 60)], list(range(60)))
        self.assertEqual(len(read(b, 60)), 60)
        a.close()
        b.close()
        self.assertEqual((a.kernel_stored, b.kernel_stored, a.accounting, b.accounting), (60, 60, 'exact', 'exact'))

    @packet_socket
    def test_open_and_close_many_times_leaves_nothing(self):
        self.send(0)                            # the sending socket is this test's own: open before counting
        for _ in range(50):
            open_ring().close()
        before = fds(), maps(), rss_kb()
        for i in range(int(os.environ.get('RTL8814AU_OPEN_CLOSE_N', '2000'))):
            ring = open_ring()
            if i % 100 == 0:
                self.send(10)
                read(ring, 10, wait_ms=100)
            ring.close()
            self.assertEqual(ring.accounting, 'exact')
        after = fds(), maps(), rss_kb()
        self.assertEqual(after[:2], before[:2])
        self.assertLess(after[2] - before[2], 1024, (before, after))                # kB

    @packet_socket
    def test_every_close_under_a_flood_counts_exactly(self):
        pid = flood()
        self.addCleanup(reap, pid)
        time.sleep(0.05)
        inexact = []
        stored = 0
        rounds = int(os.environ.get('RTL8814AU_CLOSE_UNDER_FLOOD_N', '200'))
        for i in range(rounds):
            ring = open_ring('full', block_bytes=16384, blocks=4, retire_ms=5)
            for _ in range(i % 4):
                ring.next(20)
            ring.close()
            stored += ring.kernel_stored
            if ring.accounting != 'exact' or ring.kernel_stored != ring.frames_returned + ring.frames_unread:
                inexact.append((i, ring.kernel_stored, ring.frames_returned, ring.frames_unread))
        self.assertEqual(inexact, [])
        self.assertGreater(stored, rounds)                      # the flood was running: there was something to count

    @packet_socket
    def test_sample_against_the_kernel(self):
        pid = flood()
        self.addCleanup(reap, pid)
        result = session._sample(PacketBackend('lo', linktype=LO), 100, 3000, False, time.monotonic_ns)
        report = result.capture
        self.assertEqual((len(result.frames), report.ended, report.accounting), (100, 'max_frames', 'exact'))
        self.assertEqual(report.kernel_stored, report.frames_returned + report.frames_unread)
        self.assertEqual({(f.cap_len, f.len) for f in result.frames}, {(18, 96)})
        self.assertEqual((report.cut, report.malformed, report.snaplen), (100, 0, 'radiotap'))
        with_payload = session._sample(PacketBackend('lo', linktype=LO), 50, 3000, True, time.monotonic_ns)
        numbers = [number(f.data) for f in with_payload.frames]
        self.assertEqual(numbers, list(range(numbers[0], numbers[0] + 50)))         # consecutive: none lost inside
        doc = with_payload.to_json()
        self.assertEqual(doc['frames'][0]['rtap_raw'], OFDM.hex())
        self.assertEqual(doc['capture']['accounting'], 'exact')

    @packet_socket
    def test_sample_on_a_silent_interface_times_out(self):
        t0 = time.monotonic()
        result = session._sample(PacketBackend('lo', linktype=LO), 10, 300, False, time.monotonic_ns)
        self.assertEqual((result.frames, result.capture.ended, result.capture.accounting), ([], 'timeout', 'exact'))
        self.assertLess(time.monotonic() - t0, 0.6)

    @packet_socket
    def test_refusals_from_the_real_interface_table(self):
        for name, code in (('nosuchif0', 'not_found'), ('lo', 'wrong_state')):
            with self.assertRaises(Exception) as caught:
                session.sample(name, 1, 100)
            self.assertEqual(caught.exception.code, code, name)


class Down(unittest.TestCase):
    """An interface that goes down, or away, under a capture. Needs CAP_NET_ADMIN to make one."""

    @packet_socket
    def test_the_capture_ends_and_holds_nothing_up(self):
        try:
            from pyroute2 import IPRoute
            ipr = IPRoute()
            ipr.link('add', ifname='rtlcap0', kind='dummy')
        except Exception as error:
            if os.environ.get('RTL8814AU_REQUIRE_NET_ADMIN') == '1':
                self.fail('cannot create a dummy interface: %r' % (error,))
            self.skipTest('needs CAP_NET_ADMIN and pyroute2: %r' % (error,))
        index = ipr.link_lookup(ifname='rtlcap0')[0]
        gone = []
        try:
            ipr.link('set', index=index, state='up')
            ring = Ring(PacketBackend('rtlcap0', linktype=1), block_bytes=4096, blocks=2, retire_ms=10,
                        program=bpf.capture_program(1, 'full'))
            self.addCleanup(ring.close, drain=False)
            ring.next(60)
            self.assertIsNone(ring.ended)
            ipr.link('set', index=index, state='down')
            self.assertIsNone(ring.next(1000))
            self.assertEqual(ring.ended, 'iface_down')
            ipr.link('del', index=index)                        # an open capture does not hold the interface
            gone.append(1)
            self.assertEqual(ipr.link_lookup(ifname='rtlcap0'), [])
            ring.close()
            self.assertEqual(ring.accounting, 'exact')
        finally:
            if not gone:
                ipr.link('del', index=index)
            ipr.close()


def pcap_records(path):
    with open(path, 'rb') as f:
        data = f.read()
    magic, = struct.unpack_from('<I', data, 0)
    assert magic in (0xa1b2c3d4, 0xa1b23c4d), hex(magic)
    out, at = [], 24
    while at + 16 <= len(data):
        sec, frac, incl, orig = struct.unpack_from('<IIII', data, at)
        out.append((sec * 10**9 + frac * (1 if magic == 0xa1b23c4d else 1000), orig, data[at + 16:at + 16 + incl]))
        at += 16 + incl
    assert at == len(data), 'the file does not end on a record boundary'
    return out


class AgainstTcpdump(unittest.TestCase):
    """The same traffic through tcpdump and through the engine at once. Valid only when neither dropped."""

    @packet_socket
    def test_same_frames_same_bytes_same_lengths(self):
        tcpdump = shutil.which('tcpdump')
        if tcpdump is None:
            if os.environ.get('RTL8814AU_REQUIRE_TCPDUMP') == '1':
                self.fail('tcpdump is not installed, and RTL8814AU_REQUIRE_TCPDUMP=1 forbids skipping')
            self.skipTest('tcpdump is not installed')
        tmp = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, tmp)
        path, errors = tmp + '/tcpdump.pcap', tmp + '/tcpdump.err'
        version = subprocess.run([tcpdump, '--version'], capture_output=True, text=True)
        self.assertEqual(version.returncode, 0, version.stderr)
        n = int(os.environ.get('RTL8814AU_DIFF_N', '5000'))
        with open(errors, 'w') as err:
            # -Z: as root, tcpdump would otherwise change user before it opens the file it writes
            proc = subprocess.Popen([tcpdump, '-i', 'lo', '-w', path, '-B', '8192', '-s', '0', '-n',
                                     '--time-stamp-precision=nano'] + (['-Z', 'root'] if os.geteuid() == 0 else []),
                                    stderr=err)
        try:
            deadline = time.monotonic() + 10
            while 'listening on' not in open(errors).read():
                self.assertIsNone(proc.poll(), 'tcpdump died: ' + open(errors).read())
                self.assertLess(time.monotonic(), deadline, 'tcpdump never started: ' + open(errors).read())
                time.sleep(0.02)
            time.sleep(0.2)
            ring = open_ring('full', block_bytes=262144, blocks=16)
            self.addCleanup(ring.close, drain=False)
            tx = sender()
            self.addCleanup(tx.close)
            ours = []
            for start in range(0, n, 250):
                for i in range(start, min(start + 250, n)):
                    tx.send(frame(i, size=60 + i % 1400))
                ours += read(ring, min(250, n - start), wait_ms=500)
            ours += read(ring, 1, wait_ms=100)
            ring.close()
            # tcpdump reads its own ring block by block, and a block that is not full reaches it only when
            # libpcap's timer closes it (1 s for tcpdump). Stopped earlier, it leaves those frames unwritten.
            time.sleep(1.5)
            self.assertIsNone(proc.poll(), 'tcpdump died: ' + open(errors).read())
        finally:
            proc.send_signal(signal.SIGINT)
            rc = proc.wait(10)
        said = open(errors).read()
        self.assertEqual(rc, 0, said)
        # else the comparison is void, not failed ("10 packets dropped" must not pass for "0 packets dropped")
        self.assertRegex(said, r'(?m)^0 packets dropped by kernel', said)
        self.assertEqual((ring.kernel_dropped, ring.accounting), (0, 'exact'))
        theirs = [r for r in pcap_records(path) if number(r[2]) is not None]
        print('tcpdump differential: %s | frames %d = %d, bytes %d = %d'
              % (version.stdout.replace('\n', ' | ').strip() or version.stderr.replace('\n', ' | ').strip(),
                 len(ours), len(theirs), sum(f.cap_len for f in ours), sum(len(r[2]) for r in theirs)))
        self.assertEqual(len(ours), n)
        self.assertEqual(len(theirs), n)
        self.assertEqual([f.data for f in ours], [r[2] for r in theirs])
        self.assertEqual([f.len for f in ours], [r[1] for r in theirs])
        self.assertEqual(sum(f.cap_len for f in ours), sum(len(r[2]) for r in theirs))
        # Each socket stamps a frame when it reaches that socket, a few microseconds apart.
        worst = max(abs(f.ts_ns - r[0]) for f, r in zip(ours, theirs))
        self.assertLess(worst, 50 * 10**6, worst)


if __name__ == '__main__':
    unittest.main()
