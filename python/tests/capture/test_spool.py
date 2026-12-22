# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The spool: ring blocks written to a file as the kernel filled them, read back, and converted to pcap or
pcapng through the same record writer a capture into a file uses.

Against the fake kernel. A spool reads back to the blocks it was given, writes again to the same bytes, and
converts to exactly the file capture() would have written from the same blocks.
"""
import errno
import os
import shutil
import stat
import struct
import subprocess
import sys
import tempfile
import unittest

import interrupts
from fakekernel import FakeKernel
from rtl8814au import pcap
from rtl8814au._capture import _impl, _py, frame as framemod, ring as ringmod, session, spool
from rtl8814au.errors import CaptureError

OFDM = bytes.fromhex('00001200' '2e480000' '10' '6c' '6414' '4001' 'c9' '00' '0000')
SEC = 1765238400
INFO = {'rtw_api': '1.0+000000000000', 'srcversion': '0123456789ABCDEF0123456'}
ENGINE = (spool.__file__, session.__file__, _py.__file__, ringmod.__file__, framemod.__file__, _impl.__file__)


def frame(i, size=60):
    return OFDM + struct.pack('<I', i) + bytes(size - len(OFDM) - 4)


def arrive(fk, n, start=0, size=60):
    def run():
        for i in range(start, start + n):
            fk.deliver(frame(i, size), sec=SEC, nsec=i)
        fk.tick()
    return run


def records(fmt, numbers, size=60):
    write = pcap.pcap_record if fmt == 'pcap' else pcap.pcapng_record
    return b''.join(write(SEC * 10**9 + i, size, frame(i, size)) for i in numbers)


class Base(unittest.TestCase):
    def setUp(self):
        self.fk = FakeKernel()
        self.dir = tempfile.mkdtemp(prefix='rtl8814au-spool-')
        self.addCleanup(shutil.rmtree, self.dir, True)
        self.path = self.dir + '/a.spool'

    def spooled(self, fk=None, path=None, sizes=(3, 4, 2), store='full', **header):
        """The fake's blocks of `sizes` frames each, through a stream into a spool. Returns the stream's report."""
        fk = self.fk if fk is None else fk
        start = 0
        for n in sizes:
            fk.script.append(arrive(fk, n, start))
            start += n
        cap = self.cap = session._open(fk, store, 65536, 4, 100, fk.clock)
        with cap:
            with spool.create(self.path if path is None else path, snaplen=header.get('snaplen'),
                              ifname=header.get('ifname'), info=header.get('info')) as out:
                for block in cap.blocks(timeout_ms=300):
                    out.write_block(block)
        return cap.close()

    def data(self, path):
        with open(path, 'rb') as f:
            return f.read()


class Spool(Base):
    def test_blocks_go_to_the_file_as_the_kernel_filled_them(self):
        report = self.spooled(ifname='wlan1', info=INFO)
        self.assertEqual((report.frames_returned, report.accounting), (9, 'exact'))
        got = spool.read(self.path)
        self.assertEqual((got.snaplen, got.ifname, got.info, got.ended), (None, 'wlan1', INFO, 'end_of_file'))
        self.assertEqual([seq for seq, _ in got.blocks], [1, 2, 3])
        # each block is the ring's bytes: its own header says how many frames it holds and how long it is
        self.assertEqual([struct.unpack_from('=I', data, 12)[0] for _, data in got.blocks], [3, 4, 2])
        self.assertEqual([struct.unpack_from('=I', data, 20)[0] for _, data in got.blocks], [len(d) for _, d in got.blocks])

    def test_a_spool_read_back_writes_again_to_the_same_bytes(self):
        self.spooled(ifname='wlan1', info=INFO, snaplen=100)
        got = spool.read(self.path)
        again = self.dir + '/again.spool'
        with spool.create(again, snaplen=got.snaplen, ifname=got.ifname, info=got.info) as out:
            for seq, data in got.blocks:
                out.write_bytes(seq, data)
        self.assertEqual(self.data(again), self.data(self.path))

    def test_it_converts_to_the_file_a_capture_writes(self):
        self.spooled(ifname='wlan0', info=INFO)
        for fmt in pcap.FORMATS:
            out = '%s/a.%s' % (self.dir, fmt)
            result = spool.convert(self.path, out, fmt)
            head = pcap.pcap_header() if fmt == 'pcap' else pcap.pcapng_header(pcap.SNAP_ALL, 'wlan0', INFO)
            self.assertEqual(self.data(out), head + records(fmt, range(9)), fmt)
            self.assertEqual((result['frames'], result['bytes'], result['blocks'], result['ended']),
                             (9, len(self.data(out)), 3, 'end_of_file'))

    def test_the_converter_asks_for_the_record_writer_once(self):
        self.spooled()
        calls = []
        real = _impl.record_writer

        def writer():
            calls.append(1)
            return real()
        _impl.record_writer = writer
        try:
            spool.convert(self.path, self.dir + '/a.pcapng')
        finally:
            _impl.record_writer = real
        self.assertEqual(calls, [1])

    def test_a_spool_cut_short_while_it_converts_is_refused_and_the_interpreter_lives(self):
        # Another process cuts the spool after the conversion has read its first block. A conversion that read
        # through a mapping of the file would touch pages past the new end, and SIGBUS would kill the
        # interpreter: so the conversion runs in a child, whose death the test can see.
        script = '\n'.join([
            'import os, sys',
            'sys.path.insert(0, sys.argv[1])',
            'import test_spool',
            'from rtl8814au._capture import _impl, spool',
            'from rtl8814au.errors import CaptureError',
            'case = test_spool.Base("setUp")',
            'case.setUp()',
            'case.spooled(sizes=(3, 4, 2))',
            'real = _impl.record_writer',
            'def writer():',
            '    write = real()',
            '    def cut(fd, data, *rest):',
            '        done = write(fd, data, *rest)',
            '        os.truncate(case.path, 64)',
            '        return done',
            '    return cut',
            '_impl.record_writer = writer',
            'out = case.dir + "/cut.pcapng"',
            'try:',
            '    spool.convert(case.path, out)',
            '    print("converted")',
            'except CaptureError as error:',
            '    print("refused", error.code, os.path.lexists(out))',
            'case.doCleanups()',
        ])
        env = dict(os.environ, PYTHONPATH=os.pathsep.join(p for p in sys.path if p))
        done = subprocess.run([sys.executable, '-c', script, os.path.dirname(os.path.abspath(__file__))], env=env,
                              stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=120)
        self.assertEqual(done.returncode, 0, done.stderr.decode('utf-8', 'replace')[-2000:])
        self.assertEqual(done.stdout.split(), [b'refused', b'invalid_argument', b'False'])

    def test_a_spool_cut_short_ends_with_the_blocks_before(self):
        self.spooled()
        data = self.data(self.path)
        last = len(spool.read(self.path).blocks[-1][1])
        for cut in (1, 16, last + 15):
            with open(self.path, 'wb') as f:
                f.write(data[:-cut])
            got = spool.read(self.path)
            self.assertEqual(([seq for seq, _ in got.blocks], got.ended), ([1, 2], 'file_truncated'), cut)
            result = spool.convert(self.path, '%s/cut-%d.pcapng' % (self.dir, cut))
            self.assertEqual((result['frames'], result['ended']), (7, 'file_truncated'))

    def test_a_block_that_lies_is_refused_and_no_file_is_left(self):
        self.spooled()
        data = bytearray(self.data(self.path))
        first = spool.read(self.path).blocks[0]
        at = data.index(first[1])
        struct.pack_into('=I', data, at + 48, 16)             # the first frame's next offset points into itself
        with open(self.path, 'wb') as f:
            f.write(data)
        out = self.dir + '/bad.pcapng'
        with self.assertRaises(CaptureError) as caught:
            spool.convert(self.path, out)
        self.assertEqual(caught.exception.reason, 'chain')
        self.assertFalse(os.path.lexists(out))

    def test_a_spool_whose_info_text_no_capture_file_can_carry_is_refused(self):
        # the info text is the spool's own bytes: one that describe() would not write (a key with a space, a
        # pair without "=", bytes that are not UTF-8) is refused as the spool's fault, not met later as a ValueError
        # out of the header or carried on as U+FFFD
        for good, bad in ((b'rtw_api=', b'rtw api='), (b'; srcversion=', b'; srcversion '),
                          (b'srcversion=0123', b'srcversion=\xff123')):
            self.spooled(info=INFO)
            data = self.data(self.path)
            self.assertEqual(data.count(good), 1)
            with open(self.path, 'wb') as f:
                f.write(data.replace(good, bad))
            out = self.dir + '/info.pcapng'
            for call in (spool.read, lambda p: spool.convert(p, out)):
                with self.assertRaises(CaptureError) as caught:
                    call(self.path)
                self.assertEqual(caught.exception.code, 'invalid_argument', bad)
                self.assertIn('info text', caught.exception.message)
            self.assertFalse(os.path.lexists(out))
            os.unlink(self.path)

    def test_a_spool_whose_interface_name_create_would_not_take_is_refused(self):
        # read() hands back the ifname create() was given; a NUL or a byte that is not UTF-8 is not one, and would
        # otherwise be carried into the capture file as written (or as U+FFFD)
        for bad in (b'wl\x00n1', b'wl\xffn1'):
            self.spooled(ifname='wlan1', info=INFO)
            data = self.data(self.path)
            self.assertEqual(data.count(b'wlan1'), 1)
            with open(self.path, 'wb') as f:
                f.write(data.replace(b'wlan1', bad))
            out = self.dir + '/name.pcapng'
            for call in (spool.read, lambda p: spool.convert(p, out)):
                with self.assertRaises(CaptureError) as caught:
                    call(self.path)
                self.assertEqual(caught.exception.code, 'invalid_argument', bad)
                self.assertIn('interface name', caught.exception.message)
            self.assertFalse(os.path.lexists(out))
            os.unlink(self.path)

    def test_a_spool_whose_blocks_do_not_rise_is_refused(self):
        # a block repeated (or out of order) would hand its frames out twice; the ring's sequence numbers rise
        self.spooled()
        data = bytearray(self.data(self.path))
        second = spool.read(self.path).blocks[1][1]
        struct.pack_into('=I', data, data.index(second) - 12, 1)     # the second block's record says 1 again
        with open(self.path, 'wb') as f:
            f.write(data)
        out = self.dir + '/again.pcapng'
        for call in (spool.read, lambda p: spool.convert(p, out)):
            with self.assertRaises(CaptureError) as caught:
                call(self.path)
            self.assertEqual(caught.exception.code, 'invalid_argument')
        self.assertFalse(os.path.lexists(out))

    def test_the_writer_refuses_a_block_that_does_not_rise(self):
        self.spooled()
        got = spool.read(self.path)
        again = self.dir + '/again.spool'
        with spool.create(again) as out:
            out.write_bytes(*got.blocks[1])
            for seq, data in (got.blocks[1], got.blocks[0]):
                with self.assertRaises(CaptureError) as caught:
                    out.write_bytes(seq, data)
                self.assertEqual(caught.exception.code, 'invalid_argument')
            out.write_bytes(*got.blocks[2])
        self.assertEqual([seq for seq, _ in spool.read(again).blocks], [2, 3])

    def test_what_is_not_a_spool_is_refused(self):
        with open(self.path, 'wb') as f:
            f.write(pcap.pcapng_header())
        for call in (spool.read, lambda p: spool.convert(p, self.dir + '/x.pcap', 'pcap')):
            with self.assertRaises(CaptureError) as caught:
                call(self.path)
            self.assertEqual(caught.exception.code, 'invalid_argument')

    def test_an_existing_file_is_never_overwritten(self):
        for path in (self.path,):
            with open(path, 'wb') as f:
                f.write(b'mine')
            with self.assertRaises(CaptureError) as caught:
                spool.create(path)
            self.assertEqual(caught.exception.code, 'invalid_argument')
            self.assertEqual(self.data(path), b'mine')
        os.unlink(self.path)
        self.spooled()
        target = self.dir + '/t.pcap'
        with open(target, 'wb') as f:
            f.write(b'theirs')
        with self.assertRaises(CaptureError):
            spool.convert(self.path, target, 'pcap')
        self.assertEqual(self.data(target), b'theirs')

    def test_a_spool_and_its_conversion_are_their_owners_alone_whatever_the_umask(self):
        # both hold other people's frames: no other user may read them, even under a umask of 0
        old = os.umask(0)
        try:
            self.spooled()
            out = self.dir + '/a.pcapng'
            spool.convert(self.path, out)
        finally:
            os.umask(old)
        for path in (self.path, out):
            self.assertEqual(stat.S_IMODE(os.lstat(path).st_mode), 0o600, path)

    def test_a_block_that_was_given_back_cannot_be_written(self):
        self.fk.script.extend([arrive(self.fk, 2), arrive(self.fk, 2, start=2)])
        cap = session._open(self.fk, 'full', 65536, 4, 100, self.fk.clock)
        it = cap.blocks(timeout_ms=300)
        first = next(it)
        next(it)                                        # the first block went back to the kernel
        with spool.create(self.path) as out:
            with self.assertRaises(CaptureError) as caught:
                out.write_block(first)
        self.assertEqual(caught.exception.code, 'invalid_argument')
        self.assertEqual(spool.read(self.path).blocks, [])
        cap.close()

    def test_arguments(self):
        for kw in (dict(path='relative.spool'), dict(snaplen=0), dict(info={'a b': 'x'}), dict(ifname=3),
                   dict(ifname=''), dict(ifname='wl\0n1'), dict(ifname='w' * 256)):
            args = dict(path=self.dir + '/n.spool')
            args.update(kw)
            with self.assertRaises(CaptureError, msg=repr(kw)) as caught:
                spool.create(**args)
            self.assertEqual(caught.exception.code, 'invalid_argument', kw)
            self.assertFalse(os.path.lexists(self.dir + '/n.spool'))
        self.spooled()
        with self.assertRaises(CaptureError) as caught:
            spool.convert(self.path, self.dir + '/y', 'pcapp')
        self.assertEqual(caught.exception.code, 'invalid_argument')


class Failing(Base):
    def test_a_write_that_fails_cuts_the_spool_back_to_its_last_whole_block(self):
        fk = self.fk
        fk.script.extend([arrive(fk, 3), arrive(fk, 4, start=3)])
        cap = session._open(fk, 'full', 65536, 4, 100, fk.clock)
        real = os.writev

        def full(fd, buffers):
            os.write(fd, bytes(buffers[0])[:5])           # a part of the record reaches the file, then:
            raise OSError(errno.ENOSPC, 'No space left on device')
        out = spool.create(self.path)
        it = cap.blocks(timeout_ms=300)
        out.write_block(next(it))
        spool.os.writev = full
        try:
            with self.assertRaises(CaptureError) as caught:
                out.write_block(next(it))
        finally:
            spool.os.writev = real
        self.assertEqual((caught.exception.code, caught.exception.errno), ('kernel', errno.ENOSPC))
        out.close()
        cap.close()
        got = spool.read(self.path)
        self.assertEqual(([seq for seq, _ in got.blocks], got.ended), ([1], 'end_of_file'))

    def test_a_spool_cut_back_takes_its_next_block_at_the_cut(self):
        # a recording that goes on after a failed write (disk space freed) keeps every whole block: the next one
        # is written where the cut left the file, not behind the torn bytes' hole
        fk = self.fk
        fk.script.extend([arrive(fk, 3), arrive(fk, 4, start=3), arrive(fk, 2, start=7)])
        cap = session._open(fk, 'full', 65536, 4, 100, fk.clock)
        real = os.writev

        def full(fd, buffers):
            os.write(fd, bytes(buffers[0])[:5] + b'Z' * 300)      # a part of the record reaches the file, then:
            raise OSError(errno.ENOSPC, 'No space left on device')
        out = spool.create(self.path)
        it = cap.blocks(timeout_ms=300)
        out.write_block(next(it))
        spool.os.writev = full
        try:
            with self.assertRaises(CaptureError):
                out.write_block(next(it))
        finally:
            spool.os.writev = real
        out.write_block(next(it))
        out.close()
        cap.close()
        got = spool.read(self.path)
        self.assertEqual(([seq for seq, _ in got.blocks], got.ended), ([1, 3], 'end_of_file'))


class CutFails(Base):
    def test_a_spool_that_cannot_be_cut_back_takes_no_more_blocks(self):
        fk = self.fk
        fk.script.extend([arrive(fk, 3), arrive(fk, 4, start=3), arrive(fk, 2, start=7)])
        cap = session._open(fk, 'full', 65536, 4, 100, fk.clock)
        it = cap.blocks(timeout_ms=300)
        out = spool.create(self.path)
        out.write_block(next(it))
        real_writev, real_ftruncate = os.writev, os.ftruncate

        def torn(fd, buffers):
            os.write(fd, bytes(buffers[0])[:5])
            raise OSError(errno.EIO, 'Input/output error')

        def refused(fd, size):
            raise OSError(errno.EIO, 'Input/output error')
        spool.os.writev, spool.os.ftruncate = torn, refused
        try:
            with self.assertRaises(CaptureError):
                out.write_block(next(it))
        finally:
            spool.os.writev, spool.os.ftruncate = real_writev, real_ftruncate
        # the torn bytes stay: a block written behind them could never be read back, so none is taken
        with self.assertRaises(CaptureError) as caught:
            out.write_block(next(it))
        self.assertEqual(caught.exception.code, 'kernel')
        self.assertIn('takes no more blocks', caught.exception.message)
        out.close()
        cap.close()
        got = spool.read(self.path)
        self.assertEqual(([seq for seq, _ in got.blocks], got.ended), ([1], 'file_truncated'))

    def test_a_spool_whose_offset_cannot_follow_the_cut_takes_no_more_blocks(self):
        # the file was cut back, but its offset stayed behind the torn bytes: a block written there would sit
        # behind a hole, so none is taken
        fk = self.fk
        fk.script.extend([arrive(fk, 3), arrive(fk, 4, start=3), arrive(fk, 2, start=7)])
        cap = session._open(fk, 'full', 65536, 4, 100, fk.clock)
        it = cap.blocks(timeout_ms=300)
        out = spool.create(self.path)
        out.write_block(next(it))
        real_writev, real_lseek = os.writev, os.lseek

        def torn(fd, buffers):
            os.write(fd, bytes(buffers[0])[:5])
            raise OSError(errno.EIO, 'Input/output error')

        def refused(fd, pos, how):
            raise OSError(errno.EIO, 'Input/output error')
        spool.os.writev, spool.os.lseek = torn, refused
        try:
            with self.assertRaises(CaptureError):
                out.write_block(next(it))
        finally:
            spool.os.writev, spool.os.lseek = real_writev, real_lseek
        with self.assertRaises(CaptureError) as caught:
            out.write_block(next(it))
        self.assertEqual(caught.exception.code, 'kernel')
        self.assertIn('takes no more blocks', caught.exception.message)
        out.close()
        cap.close()
        got = spool.read(self.path)
        self.assertEqual(([seq for seq, _ in got.blocks], got.ended), ([1], 'end_of_file'))


class EveryWayOut(Base):
    """A stream into a spool, then the spool into pcapng, with an interrupt wherever one can arrive. However it
    went: nothing is left open, a spool is whole blocks, and a conversion that did not finish leaves no file."""

    def scenario(self, fk, n):
        spath, opath = '%s/s-%d.spool' % (self.dir, n), '%s/o-%d.pcapng' % (self.dir, n)
        self.cap = None
        try:
            self.spooled(fk, spath)
        except KeyboardInterrupt:
            while self.cap is not None:
                try:
                    self.cap.close()
                    break
                except KeyboardInterrupt:
                    pass
        try:
            spool.convert(spath, opath)
        except (KeyboardInterrupt, CaptureError):
            pass
        return spath, opath

    def test_an_interrupt_wherever_one_can_arrive(self):
        total = interrupts.places(ENGINE, 'arrival', lambda: self.scenario(FakeKernel(), -1))
        self.assertGreater(total, 100)
        for n in range(total):
            fk = FakeKernel()
            with interrupts.Trap(ENGINE, n, 'arrival') as trap:
                spath, opath = self.scenario(fk, n)
            where = 'place %d (%s)' % (n, trap.fired)
            self.assertIsNotNone(trap.fired, where)
            self.assertFalse(fk.mm is not None and fk.alive, where)
            if os.path.lexists(spath):
                got = spool.read(spath)
                self.assertEqual(got.ended, 'end_of_file', where)                 # whole blocks only
                if os.path.lexists(opath):
                    frames = sum(struct.unpack_from('=I', data, 12)[0] for _, data in got.blocks)
                    self.assertEqual(len(pcap.read(opath).frames), frames, where)
            else:
                self.assertFalse(os.path.lexists(opath), where)


if __name__ == '__main__':
    unittest.main()
