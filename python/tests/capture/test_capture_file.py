# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""capture(): frames from the ring into a new pcap or pcapng file until a bound is reached.

Against the fake kernel, so every bound, every refusal and every way out can be staged. What must hold however
a capture ends: the file holds whole records and exactly the frames the result counts, nothing is left open,
and a capture that was refused leaves no file. The same call on a real ring, beside tcpdump, is
test_capture_real.py.
"""
import errno
import itertools
import os
import shutil
import stat
import struct
import tempfile
import unittest

import capdiff
import interrupts
from fakekernel import FakeKernel
from rtl8814au import _capture, _schema, manifest, pcap
from rtl8814au._capture import _impl, _py, bpf, frame as framemod, ring as ringmod, session
from rtl8814au.errors import CaptureError

OFDM = bytes.fromhex('00001200' '2e480000' '10' '6c' '6414' '4001' 'c9' '00' '0000')
BODY = bytes.fromhex('80000000' 'ffffffffffff' '020000000002' '020000000002' '0000')
SEC = 1765238400
INFO = {'rtw_api': '1.0+6145f1643d3b', 'srcversion': '0123456789ABCDEF0123456'}
RECORD = {'pcap': pcap.pcap_record, 'pcapng': pcap.pcapng_record}
ENGINE = (session.__file__, _py.__file__, ringmod.__file__, framemod.__file__, _impl.__file__)


def frame(i, size=60):
    return OFDM + BODY + struct.pack('<I', i) + bytes(size - len(OFDM) - len(BODY) - 4)


def arrive(fk, n, start=0, close=True, size=60, wire=None):
    """n numbered frames reach the socket; then the retire timer closes their block."""
    def run():
        for i in range(start, start + n):
            fk.deliver(frame(i, size), wire, sec=SEC, nsec=i)
        if close:
            fk.tick()
    return run


def records(fmt, numbers, size=60, wire=None):
    return b''.join(RECORD[fmt](SEC * 10**9 + i, size if wire is None else wire, frame(i, size)) for i in numbers)


def header(fmt, snaplen=262144, info=None):
    return pcap.pcap_header(snaplen) if fmt == 'pcap' else pcap.pcapng_header(snaplen, 'wlan0', info)


def whole_records(fmt, data):
    """How many records follow the header in data, or None when the file does not end on a record boundary."""
    at = len(header(fmt))
    if data[:at] != header(fmt):
        return None
    n = 0
    while at < len(data):
        if fmt == 'pcap':
            if at + 16 > len(data):
                return None
            at += 16 + struct.unpack_from('=I', data, at + 8)[0]
        else:
            if at + 12 > len(data):
                return None
            kind, total = struct.unpack_from('=II', data, at)
            if kind != 6 or total % 4 or at + total > len(data):
                return None
            at += total
        n += 1
    return n if at == len(data) else None


def fds():
    return len(os.listdir('/dev/fd'))


class Base(unittest.TestCase):
    def setUp(self):
        self.fk = FakeKernel()
        self.dir = tempfile.mkdtemp(prefix='rtl8814au-capture-')
        self.addCleanup(shutil.rmtree, self.dir, True)
        self.path = self.dir + '/out.cap'
        m = manifest.load()
        self.schema, self.components = m.methods['monitor.capture']['result']['schema'], m.schemas

    def run_capture(self, fk=None, path=None, format='pcapng', snaplen=None, duration_ms=None, max_frames=None,
                    max_bytes=None, info=None, clock=None):
        fk = self.fk if fk is None else fk
        return session._capture(fk, self.path if path is None else path, format, snaplen, duration_ms, max_frames,
                                max_bytes, info, fk.clock if clock is None else clock)

    def returns(self, **kw):
        """run_capture() where it must return: an interrupt that comes out of it fails the test instead of
        ending the test run."""
        try:
            return self.run_capture(**kw)
        except KeyboardInterrupt as error:
            self.fail('the interrupt went up: %r' % (error,))

    def data(self, path=None):
        with open(self.path if path is None else path, 'rb') as f:
            return f.read()

    def valid(self, result):
        doc = result.to_json()
        self.assertEqual(_schema.validate(doc, self.schema, self.components), [])
        return doc

    def consistent(self, result, fmt='pcapng'):
        """The file is what the result says it is, and the report adds up."""
        data = self.data()
        self.assertEqual(result.bytes_written, len(data))
        self.assertEqual(whole_records(fmt, data), result.frames_written)
        report = result.capture
        self.assertEqual(report.frames_returned, result.frames_written)
        self.assertEqual(report.kernel_stored, report.frames_returned + report.frames_unread)
        self.assertFalse(self.fk.alive)


class Capture(Base):
    def test_frames_go_to_a_new_pcapng_file(self):
        self.fk.script.extend([arrive(self.fk, 5), arrive(self.fk, 7, start=5), arrive(self.fk, 4, start=12)])
        result = self.run_capture(max_frames=14, info=INFO)
        self.assertEqual(self.data(), header('pcapng', info=INFO) + records('pcapng', range(14)))
        self.assertEqual((result.path, result.format, result.frames_written), (self.path, 'pcapng', 14))
        report = result.capture
        self.assertEqual((report.ended, report.frames_returned, report.frames_unread, report.kernel_stored,
                          report.accounting, report.cut, report.malformed, report.snaplen, report.filter),
                         ('max_frames', 14, 2, 16, 'exact', 0, 0, 'full', None))
        self.assertEqual(self.data()[:len(header('pcapng', info=INFO))], header('pcapng', info=INFO))
        self.assertEqual(result.bytes_written, len(self.data()))
        self.assertFalse(self.fk.alive)
        self.assertEqual(stat.S_IMODE(os.stat(self.path).st_mode) & 0o111, 0)      # a plain data file

    def test_the_document_is_the_catalogs(self):
        self.fk.script.append(arrive(self.fk, 3))
        self.fk.mac_window = ({'received': 4, 'fifo_dropped': 1, 'reads': 2}, None)
        doc = self.valid(self.run_capture(max_frames=3))
        size = len(header('pcapng')) + len(records('pcapng', range(3)))
        self.assertEqual(doc, {'path': self.path, 'format': 'pcapng', 'frames_written': 3, 'bytes_written': size,
                               'capture': {
            'ended': 'max_frames', 'duration_ms': 0, 'frames_returned': 3, 'frames_unread': 0,
            'kernel_stored': 3, 'kernel_dropped': 0, 'ring_freezes': 0, 'cut': 0, 'malformed': 0, 'netdev_rx_dropped_delta': 0,
            'no_signal': {'frames': 0, 'ampdu': 0, 'unknown': 0},
            'mac_received': 4, 'mac_fifo_dropped': 1, 'mac_reads': 2, 'completeness': 0.75,
            'completeness_unavailable': None,
            'accounting': 'exact', 'filter': None, 'snaplen': 'full',
            'ring': {'block_bytes': 262144, 'blocks': 16, 'retire_ms': 100}, 'engine': _capture.engine_info()}})

    def test_a_pcap_file(self):
        self.fk.script.append(arrive(self.fk, 6))
        result = self.run_capture(format='pcap', max_frames=6, info=INFO)       # pcap has no place for the info
        self.assertEqual(self.data(), header('pcap') + records('pcap', range(6)))
        self.assertEqual(result.format, 'pcap')
        self.consistent(result, 'pcap')
        self.valid(result)

    def test_the_whole_frame_is_stored_unless_a_snap_length_is_given(self):
        self.run_capture(duration_ms=1)
        self.assertEqual(self.fk.program, bpf.capture_program(803, 'full'))
        self.assertEqual((self.fk.block_bytes, self.fk.blocks, self.fk.retire_ms), (262144, 16, 100))

    def test_a_snap_length_is_cut_in_the_kernel_and_named_everywhere(self):
        for fmt in ('pcap', 'pcapng'):
            fk = FakeKernel()
            path = '%s/snap.%s' % (self.dir, fmt)
            # what the kernel hands over under `ret #40`: 40 bytes of frames that had 60
            fk.script.append(lambda fk=fk: [fk.deliver(frame(i)[:40], 60, sec=SEC, nsec=i) for i in range(4)] and fk.tick())
            result = self.run_capture(fk, path, format=fmt, snaplen=40, max_frames=4)
            self.assertEqual(fk.program, bpf.capture_program(803, 40))
            want = b''.join(RECORD[fmt](SEC * 10**9 + i, 60, frame(i)[:40]) for i in range(4))
            self.assertEqual(self.data(path), (pcap.pcap_header(40) if fmt == 'pcap' else
                                               pcap.pcapng_header(40, 'wlan0')) + want)
            self.assertEqual((result.capture.snaplen, result.capture.cut, result.capture.malformed), (40, 4, 0))
            self.assertEqual(self.valid(result)['capture']['snaplen'], 40)

    def test_the_files_read_back_through_the_sdks_reader_as_the_tests_own_readers_see_them(self):
        # capdiff's readers are a second pair of eyes, written apart from pcap.py: both must see the same file
        for fmt in pcap.FORMATS:
            for snaplen in (None, 40):
                fk = FakeKernel()
                path = '%s/back-%s-%s' % (self.dir, fmt, snaplen)
                data = [frame(i, 60 + i) for i in range(6)]
                fk.script.append(lambda fk=fk, data=data, snaplen=snaplen:
                                 [fk.deliver(d[:snaplen], len(d), sec=SEC, nsec=i) for i, d in enumerate(data)]
                                 and fk.tick())
                self.run_capture(fk, path, format=fmt, snaplen=snaplen, max_frames=6, info=INFO)
                ours, theirs = pcap.read(path), capdiff.read(path)
                self.assertEqual((ours.format, ours.linktype, ours.snaplen, ours.ended),
                                 (theirs['format'], theirs['linktype'], theirs['snaplen'], 'end_of_file'))
                self.assertEqual([(f.ts_ns, f.len, f.data) for f in ours.frames], theirs['records'])
                self.assertEqual(len(ours.frames), 6)
                if fmt == 'pcapng':
                    self.assertEqual((ours.about['userappl'], ours.about['if_name'], ours.about['if_description']),
                                     (theirs['about']['userappl'], theirs['about']['if_name'],
                                      theirs['about']['if_description']))
                    self.assertEqual(ours.about['info'], INFO)

    def test_frames_that_are_not_radiotap_are_written_and_counted(self):
        def traffic():
            self.fk.deliver(frame(0))
            self.fk.deliver(b'\x01' + frame(1)[1:])
            self.fk.tick()
        self.fk.script.append(traffic)
        result = self.run_capture(max_frames=2)
        self.assertEqual((result.frames_written, result.capture.malformed), (2, 1))
        self.consistent(result)


class Bounds(Base):
    def test_max_frames_is_exact_inside_a_block(self):
        self.fk.script.append(arrive(self.fk, 5))
        result = self.run_capture(max_frames=3)
        self.assertEqual(self.data(), header('pcapng') + records('pcapng', range(3)))
        self.assertEqual((result.capture.ended, result.capture.frames_unread, result.capture.accounting),
                         ('max_frames', 2, 'exact'))
        self.consistent(result)

    def test_max_frames_reached_with_the_last_frame_of_a_block(self):
        self.fk.script.extend([arrive(self.fk, 2), arrive(self.fk, 2, start=2), arrive(self.fk, 2, start=4)])
        result = self.run_capture(max_frames=4)
        self.assertEqual(self.data(), header('pcapng') + records('pcapng', range(4)))
        self.assertEqual((result.capture.ended, result.capture.frames_returned), ('max_frames', 4))
        self.consistent(result)

    def test_max_bytes_bounds_the_file_and_the_crossing_record_is_not_written(self):
        for fmt in ('pcap', 'pcapng'):
            one = len(records(fmt, [0], size=1000))
            head = len(header(fmt))
            for max_bytes, frames in ((4096, (4096 - head) // one), (head + 6 * one, 6), (head + 6 * one - 1, 5)):
                fk = self.fk = FakeKernel()
                path = '%s/bytes-%s-%d' % (self.dir, fmt, max_bytes)
                fk.script.extend([arrive(fk, 4, size=1000), arrive(fk, 4, start=4, size=1000)])
                result = self.run_capture(fk, path, format=fmt, max_bytes=max_bytes)
                self.assertEqual(self.data(path), header(fmt) + records(fmt, range(frames), size=1000), (fmt, max_bytes))
                self.assertEqual((result.capture.ended, result.frames_written), ('max_bytes', frames))
                self.assertLessEqual(result.bytes_written, max_bytes)
                # the second block arrived only if the first one fitted whole
                stored = 8 if frames >= 4 else 4
                self.assertEqual((result.capture.kernel_stored, result.capture.frames_unread,
                                  result.capture.accounting), (stored, stored - frames, 'exact'), (fmt, max_bytes))

    def test_the_bound_reached_first_ends_the_capture(self):
        one = len(records('pcapng', [0]))
        self.fk.script.append(arrive(self.fk, 9))
        result = self.run_capture(max_frames=7, max_bytes=max(4096, len(header('pcapng')) + 1000 * one))
        self.assertEqual((result.capture.ended, result.frames_written), ('max_frames', 7))

    def test_a_duration_on_a_silent_channel(self):
        t0 = self.fk.now_ns
        result = self.run_capture(duration_ms=700)
        self.assertEqual(self.fk.now_ns - t0, 700 * 1000000)
        self.assertEqual((result.capture.ended, result.capture.duration_ms, result.frames_written),
                         ('duration', 700, 0))
        self.assertEqual(self.data(), header('pcapng'))
        self.consistent(result)
        self.valid(result)

    def test_a_duration_with_traffic(self):
        self.fk.script.extend([arrive(self.fk, 3), lambda: 'idle', arrive(self.fk, 2, start=3)])
        result = self.run_capture(duration_ms=600)
        self.assertEqual(self.data(), header('pcapng') + records('pcapng', range(5)))
        self.assertEqual((result.capture.ended, result.capture.accounting), ('duration', 'exact'))
        self.consistent(result)

    def test_without_a_duration_it_waits_for_its_other_bound(self):
        self.fk.script.extend([lambda: 'idle'] * 9 + [arrive(self.fk, 2)])
        result = self.run_capture(max_frames=2)
        self.assertEqual((result.capture.ended, result.frames_written), ('max_frames', 2))
        self.assertGreaterEqual(result.capture.duration_ms, 9 * 250)

    def test_the_interface_went_down(self):
        self.fk.script.extend([arrive(self.fk, 2), lambda: setattr(self.fk, 'error', errno.ENETDOWN)])
        result = self.run_capture(duration_ms=5000)
        self.assertEqual((result.capture.ended, result.frames_written), ('iface_down', 2))
        self.assertEqual(self.data(), header('pcapng') + records('pcapng', range(2)))
        self.consistent(result)
        self.valid(result)


class Refused(Base):
    def test_arguments_are_refused_before_anything_opens(self):
        good = dict(ifname='wlan0', path=self.path, max_frames=1)
        for kw in (dict(path='relative.pcapng'), dict(path=None), dict(path=b'/tmp/x'), dict(path='/tmp/a\0b'),
                   dict(format='pcapp'),
                   dict(max_frames=None), dict(max_frames=0), dict(max_frames=True), dict(duration_ms=0),
                   dict(duration_ms=1.5), dict(max_bytes=4095), dict(snaplen=0), dict(snaplen=-4),
                   dict(snaplen=1 << 32), dict(info={'a': 1}), dict(info={'a b': 'x'}), dict(info=['a']),
                   dict(ifname='')):
            args = dict(good)
            args.update(kw)
            with self.assertRaises(CaptureError, msg=repr(kw)) as caught:
                _capture.capture(**args)
            self.assertEqual(caught.exception.code, 'invalid_argument', kw)
            self.assertFalse(os.path.lexists(self.path), kw)

    def test_at_least_one_bound(self):
        with self.assertRaises(CaptureError) as caught:
            _capture.capture('wlan0', self.path)
        self.assertEqual(caught.exception.code, 'invalid_argument')
        self.assertIn('at least one of', caught.exception.message)

    def test_an_existing_file_is_never_overwritten(self):
        with open(self.path, 'wb') as f:
            f.write(b'mine')
        with self.assertRaises(CaptureError) as caught:
            self.run_capture(max_frames=1)
        self.assertEqual(caught.exception.code, 'invalid_argument')
        self.assertIn('exists', caught.exception.message)
        self.assertEqual(self.fk.calls, [])                     # refused before a socket was opened
        self.assertEqual(self.data(), b'mine')
        os.unlink(self.path)
        os.symlink('/nonexistent/target', self.path)            # a dangling link is something at that path too
        with self.assertRaises(CaptureError):
            self.run_capture(max_frames=1)
        self.assertEqual(self.fk.calls, [])

    def test_a_file_that_appears_while_the_capture_opens_is_not_overwritten_either(self):
        real = os.path.lexists

        def appears(path):
            with open(path, 'wb') as f:
                f.write(b'theirs')
            return False
        session.os.path.lexists = appears
        try:
            with self.assertRaises(CaptureError) as caught:
                self.run_capture(max_frames=1)
        finally:
            session.os.path.lexists = real
        self.assertEqual(caught.exception.code, 'invalid_argument')
        self.assertEqual(self.data(), b'theirs')
        self.assertFalse(self.fk.alive)

    def test_the_file_is_its_owners_alone_whatever_the_umask(self):
        # it holds other people's frames: no other user may read it, even under a umask of 0 (a capture runs as
        # root, so a file of mode 0644 would hand every local user the payloads)
        self.fk.script.append(arrive(self.fk, 2))
        old = os.umask(0)
        try:
            self.run_capture(max_frames=2)
        finally:
            os.umask(old)
        self.assertEqual(stat.S_IMODE(os.lstat(self.path).st_mode), 0o600)

    def test_a_link_that_appears_while_the_capture_opens_is_not_followed(self):
        real = os.path.lexists
        target = self.dir + '/target'

        def appears(path):
            os.symlink(target, path)
            return False
        session.os.path.lexists = appears
        try:
            with self.assertRaises(CaptureError) as caught:
                self.run_capture(max_frames=1)
        finally:
            session.os.path.lexists = real
        self.assertEqual(caught.exception.code, 'invalid_argument')
        self.assertFalse(os.path.lexists(target))               # nothing was made through the link
        self.assertTrue(os.path.islink(self.path))
        self.assertFalse(self.fk.alive)

    def test_a_directory_that_is_not_there(self):
        with self.assertRaises(CaptureError) as caught:
            self.run_capture(path=self.dir + '/no/such/dir/out.pcapng', max_frames=1)
        self.assertEqual(caught.exception.code, 'invalid_argument')
        self.assertFalse(self.fk.alive)

    def test_a_file_that_cannot_be_created(self):
        # the kernel's refusal, by its errno: not allowed here, a read-only file system, anything else
        for refusal, code in ((errno.EACCES, 'permission'), (errno.EPERM, 'permission'), (errno.EROFS, 'permission'),
                              (errno.EIO, 'kernel'), (errno.ENOSPC, 'kernel')):
            fk = self.fk = FakeKernel()

            def refuse(path, flags, refusal=refusal):    # the opener: the call that asks the kernel
                raise OSError(refusal, os.strerror(refusal), path)
            real, session._PRIVATE = session._PRIVATE, refuse
            try:
                with self.assertRaises(CaptureError) as caught:
                    self.run_capture(max_frames=1)
            finally:
                session._PRIVATE = real
            self.assertEqual((caught.exception.code, caught.exception.errno), (code, refusal))
            self.assertFalse(fk.alive)
            self.assertFalse(os.path.lexists(self.path))

    def test_a_header_larger_than_max_bytes(self):
        info = dict(('key%d' % i, 'v' * 60) for i in range(80))
        with self.assertRaises(CaptureError) as caught:
            self.run_capture(max_bytes=4096, info=info)
        self.assertEqual(caught.exception.code, 'invalid_argument')
        self.assertEqual(self.fk.calls, [])
        self.assertFalse(os.path.lexists(self.path))

    def test_a_capture_that_cannot_open_leaves_no_file(self):
        self.fk.fail[0] = OSError(errno.ENOMEM, 'injected')
        with self.assertRaises(CaptureError) as caught:
            self.run_capture(max_frames=1)
        self.assertEqual((caught.exception.code, caught.exception.errno), ('kernel', errno.ENOMEM))
        self.assertFalse(os.path.lexists(self.path))

    def test_a_header_that_cannot_be_written_leaves_no_file(self):
        real = os.write

        def full(fd, data):
            raise OSError(errno.ENOSPC, 'injected')
        session.os.write = full
        try:
            with self.assertRaises(CaptureError) as caught:
                self.run_capture(max_frames=1)
        finally:
            session.os.write = real
        self.assertEqual((caught.exception.code, caught.exception.errno), ('kernel', errno.ENOSPC))
        self.assertFalse(os.path.lexists(self.path))
        self.assertFalse(self.fk.alive)

    def test_the_package_offers_it(self):
        self.assertIs(_capture.capture, session.capture)
        self.assertIn('capture', _capture.__all__)


def second_block_fails(test, fail):
    """The record writer a capture is handed, whichever implementation serves it, with its second call (the
    second block) ending in fail(fd) instead of writing."""
    real = _impl.record_writer
    calls = []

    def hand_out():
        write = real()

        def breaking(fd, *args):
            calls.append(1)
            if len(calls) == 1:
                return write(fd, *args)
            return fail(fd)
        return breaking
    _impl.record_writer = hand_out
    test.addCleanup(setattr, _impl, 'record_writer', real)


class Failing(Base):
    def test_a_write_that_fails_ends_the_capture_with_the_file_whole(self):
        self.fk.script.extend([arrive(self.fk, 3), arrive(self.fk, 3, start=3)])

        def full(fd):
            os.write(fd, records('pcapng', range(3, 4))[:5])    # a part of a record reaches the file, then:
            raise OSError(errno.ENOSPC, 'No space left on device')
        second_block_fails(self, full)
        with self.assertRaises(CaptureError) as caught:
            self.run_capture(max_frames=100)
        error = caught.exception
        self.assertEqual((error.code, error.errno), ('kernel', errno.ENOSPC))
        self.assertIn('3 frames', error.message)
        self.assertEqual(self.data(), header('pcapng') + records('pcapng', range(3)))
        self.assertFalse(self.fk.alive)

    def test_a_socket_error_ends_it_with_the_file_whole(self):
        self.fk.script.append(arrive(self.fk, 2))
        self.fk.fail[2] = OSError(errno.ENOBUFS, 'injected')    # the wait after the first block
        with self.assertRaises(CaptureError) as caught:
            self.run_capture(max_frames=100)
        self.assertEqual((caught.exception.code, caught.exception.errno), ('kernel', errno.ENOBUFS))
        self.assertEqual(self.data(), header('pcapng') + records('pcapng', range(2)))
        self.assertFalse(self.fk.alive)

    def test_a_block_that_lies_ends_it_with_its_reason(self):
        def lie():
            arrive(self.fk, 2)()
            struct.pack_into('=I', self.fk.mm, 48, 16)
        self.fk.script.append(lie)
        with self.assertRaises(CaptureError) as caught:
            self.run_capture(max_frames=5)
        self.assertEqual(caught.exception.reason, 'chain')
        self.assertEqual(self.data(), header('pcapng'))
        self.assertFalse(self.fk.alive)


class Interrupted(Base):
    def test_an_interrupt_ends_the_capture_and_it_returns(self):
        self.fk.script.extend([arrive(self.fk, 3), arrive(self.fk, 2, start=3)])
        self.fk.fail[3] = KeyboardInterrupt()                   # while it waits for the third block
        result = self.returns(max_frames=100)
        self.assertEqual((result.capture.ended, result.frames_written), ('interrupted', 5))
        self.assertEqual(self.data(), header('pcapng') + records('pcapng', range(5)))
        self.assertEqual(result.capture.accounting, 'exact')
        self.consistent(result)
        self.valid(result)

    def test_an_interrupt_inside_a_write_cuts_the_file_back_to_its_last_whole_block(self):
        self.fk.script.extend([arrive(self.fk, 3), arrive(self.fk, 4, start=3)])

        def interrupted(fd):
            os.write(fd, records('pcapng', range(3, 4))[:35])   # a record's head and 7 of its bytes, then:
            raise KeyboardInterrupt()
        second_block_fails(self, interrupted)
        result = self.returns(max_frames=100)
        self.assertEqual(self.data(), header('pcapng') + records('pcapng', range(3)))
        self.assertEqual((result.capture.ended, result.frames_written, result.capture.frames_unread,
                          result.capture.accounting), ('interrupted', 3, 4, 'exact'))
        self.consistent(result)

    def test_an_interrupt_before_the_file_exists_goes_up_and_leaves_nothing(self):
        self.fk.fail[0] = KeyboardInterrupt()
        with self.assertRaises(KeyboardInterrupt):
            self.run_capture(max_frames=1)
        self.assertFalse(os.path.lexists(self.path))

    def test_a_second_interrupt_while_it_closes_goes_up_with_everything_closed(self):
        self.fk.script.append(arrive(self.fk, 3))
        self.fk.fail[2] = KeyboardInterrupt('first')            # the wait after the first block
        self.fk.fail[3] = KeyboardInterrupt('second')           # the first step of the close
        with self.assertRaises(KeyboardInterrupt) as caught:
            self.run_capture(max_frames=100)
        self.assertEqual(caught.exception.args, ('second',))
        self.assertEqual(self.data(), header('pcapng') + records('pcapng', range(3)))
        self.assertFalse(self.fk.alive)


class EveryWayOut(Base):
    """One capture of three blocks, interrupted at every call into the kernel, at every line of the engine,
    and at every place where an interrupt can arrive in it (interrupts.py says which those are)."""

    c_clock = False

    def scenario(self, fk, path):
        fk.script.extend([arrive(fk, 3), arrive(fk, 4, start=3), lambda: 'idle', arrive(fk, 2, start=7)])
        # with c_clock the clock is C code, as time.monotonic_ns is: a call into it is one more place an
        # interrupt can arrive
        clock = itertools.count(10**9, 10**6).__next__ if self.c_clock else None
        return self.run_capture(fk, path, max_frames=9, duration_ms=60000 if self.c_clock else None, clock=clock)

    def check(self, fk, path, outcome, where):
        self.assertFalse(fk.mm is not None and fk.alive, where)
        if isinstance(outcome, BaseException):
            self.assertIsInstance(outcome, KeyboardInterrupt, where)
            if os.path.lexists(path):                           # it went up while closing: the file is whole
                self.assertIsNotNone(whole_records('pcapng', self.data(path)), where)
            return
        data = self.data(path)
        self.assertEqual(whole_records('pcapng', data), outcome.frames_written, where)
        self.assertEqual(outcome.bytes_written, len(data), where)
        self.assertEqual(data, header('pcapng') + records('pcapng', range(outcome.frames_written)), where)
        report = outcome.capture
        self.assertEqual(report.frames_returned, outcome.frames_written, where)
        self.assertIn(report.ended, ('interrupted', 'max_frames'), where)
        # wherever the interrupt came: no count was lost, so the report adds up and says so
        self.assertEqual(report.accounting, 'exact', where)
        self.assertEqual(report.kernel_stored, report.frames_returned + report.frames_unread, where)

    def attempt(self, fk, path):
        try:
            return self.scenario(fk, path)
        except BaseException as error:
            return error

    def test_the_scenario_itself(self):
        result = self.scenario(self.fk, self.path)
        self.assertEqual((result.capture.ended, result.frames_written, result.capture.accounting),
                         ('max_frames', 9, 'exact'))
        self.assertEqual(self.fk.calls, ['open', 'poll', 'poll', 'poll', 'lost', 'poll', 'attach', 'stats',
                                         'rx_dropped', 'mac_rx', 'close'])

    def test_an_interrupt_at_every_call_into_the_kernel(self):
        before = fds()
        for k in range(10):
            for when in ('fail', 'fail_after'):
                fk = FakeKernel()
                getattr(fk, when)[k] = KeyboardInterrupt()
                path = '%s/call-%d-%s' % (self.dir, k, when)
                self.check(fk, path, self.attempt(fk, path), '%s at call %d' % (when, k))
        self.assertEqual(fds(), before)

    def sweep(self, where, least):
        total = interrupts.places(ENGINE, where, lambda: self.scenario(FakeKernel(), self.dir + '/count'))
        self.assertGreater(total, least)
        before = fds()
        returned = raised = 0
        for n in range(total):
            fk = FakeKernel()
            path = '%s/at-%d' % (self.dir, n)
            with interrupts.Trap(ENGINE, n, where) as trap:
                outcome = self.attempt(fk, path)
            self.assertIsNotNone(trap.fired, n)
            self.check(fk, path, outcome, 'place %d (%s)' % (n, trap.fired))
            if isinstance(outcome, BaseException):
                raised += 1
            else:
                returned += 1
            if os.path.lexists(path):
                os.unlink(path)
            del outcome
        self.assertEqual(fds(), before)
        self.assertGreater(returned, least // 4)                # inside the capture: it ends, and returns
        self.assertGreater(raised, 20)                          # before the file and during the close: it goes up

    def test_an_interrupt_at_every_line_of_the_engine(self):
        self.sweep('line', 300)

    # (the C helper's writer is one call where the Python writer is many: fewer places, about 150 against 200)
    def test_an_interrupt_wherever_one_can_arrive(self):
        self.sweep('arrival', 120)

    def test_an_interrupt_wherever_one_can_arrive_with_a_clock_in_c(self):
        self.c_clock = True
        self.sweep('arrival', 120)


if __name__ == '__main__':
    unittest.main()
