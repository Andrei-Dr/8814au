# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""sample(): a bounded read of frames, and the report that says what the kernel stored, what was returned and
what was left. Against the fake kernel; the same call on a real ring is test_ring_real.py."""
import errno
import itertools
import struct
import unittest

import interrupts
from fakekernel import FakeKernel
from rtl8814au import _capture, _schema, manifest
from rtl8814au._capture import _impl, _py, bpf, frame as framemod, ring as ringmod, session
from rtl8814au._capture.frame import Frame
from rtl8814au.errors import CaptureError

OFDM = bytes.fromhex('00001200' '2e480000' '10' '6c' '6414' '4001' 'c9' '00' '0000')
BODY = bytes.fromhex('80000000' 'ffffffffffff' '020000000002' '020000000002' '0000') + bytes(16)


def cut(tag=0):
    """A frame as the kernel stores it for payload=False: the radiotap header, the rest cut off."""
    return OFDM[:14] + bytes([200 + tag]) + OFDM[15:], len(OFDM) + len(BODY)


def arrive(fk, n, close=True, start=0):
    def run():
        for i in range(start, start + n):
            data, wire = cut(i)
            fk.deliver(data, wire, sec=1765238400, nsec=i)
        if close:
            fk.tick()
    return run


class Sample(unittest.TestCase):
    def setUp(self):
        self.fk = FakeKernel()
        m = manifest.load()
        self.schema, self.components = m.methods['monitor.sample']['result']['schema'], m.schemas

    def run_sample(self, max_frames=16, timeout_ms=2000, payload=False):
        return session._sample(self.fk, max_frames, timeout_ms, payload, self.fk.clock)

    def valid(self, result):
        doc = result.to_json()
        self.assertEqual(_schema.validate(doc, self.schema, self.components), [])
        return doc

    def test_frames_up_to_the_limit(self):
        self.fk.script.extend([arrive(self.fk, 5), arrive(self.fk, 7, start=5), arrive(self.fk, 9, close=False)])
        result = self.run_sample(max_frames=8)
        self.assertEqual(len(result.frames), 8)
        self.assertTrue(all(isinstance(f, Frame) for f in result.frames))
        self.assertEqual([f.rtap['signal_dbm'] for f in result.frames], [-56 + i for i in range(8)])
        self.assertEqual([f.ts_ns for f in result.frames], [1765238400 * 10**9 + i for i in range(8)])
        report = result.capture
        self.assertEqual((report.ended, report.frames_returned, report.frames_unread, report.kernel_stored),
                         ('max_frames', 8, 4, 12))
        self.assertEqual((report.accounting, report.kernel_dropped, report.ring_freezes), ('exact', 0, 0))
        self.assertEqual((report.cut, report.malformed), (8, 0))
        self.assertFalse(self.fk.alive)

    def test_the_document_is_the_catalogs(self):
        self.fk.script.append(arrive(self.fk, 3))
        doc = self.valid(self.run_sample(max_frames=3))
        self.assertEqual(doc['capture'], {
            'ended': 'max_frames', 'duration_ms': 0, 'frames_returned': 3, 'frames_unread': 0,
            'kernel_stored': 3, 'kernel_dropped': 0, 'ring_freezes': 0, 'cut': 3, 'malformed': 0, 'netdev_rx_dropped_delta': 0,
            'no_signal': {'frames': 0, 'ampdu': 0, 'unknown': 0},
            'mac_received': None, 'mac_fifo_dropped': None, 'mac_reads': None, 'completeness': None,
            'completeness_unavailable': self.fk.mac_window[1],
            'accounting': 'exact', 'filter': None, 'snaplen': 'radiotap',
            'ring': {'block_bytes': 65536, 'blocks': 4, 'retire_ms': 25}, 'engine': _capture.engine_info()})
        self.assertEqual(sorted(doc['frames'][0]), ['cap_len', 'len', 'rtap', 'ts_ns', 'ts_source'])
        self.assertEqual((doc['frames'][0]['len'], doc['frames'][0]['cap_len']), (len(OFDM) + len(BODY), 18))
        self.assertEqual(doc['frames'][2]['rtap']['signal_dbm'], -54)

    def test_the_deadline_is_for_the_whole_sample(self):
        self.fk.script.extend([arrive(self.fk, 2), lambda: 'idle', arrive(self.fk, 1, start=2)])
        t0 = self.fk.now_ns
        result = self.run_sample(max_frames=10, timeout_ms=700)
        self.assertEqual(self.fk.now_ns - t0, 700 * 1000000)    # one idle slice of 250 ms, then 450 to the deadline
        report = result.capture
        self.assertEqual((report.ended, report.frames_returned, report.duration_ms), ('timeout', 3, 700))
        self.assertEqual(report.accounting, 'exact')
        self.valid(result)

    def test_a_silent_channel(self):
        result = self.run_sample(timeout_ms=300)
        self.assertEqual((result.frames, result.capture.ended, result.capture.kernel_stored), ([], 'timeout', 0))
        self.assertEqual(self.valid(result)['frames'], [])

    def test_without_the_payload_the_kernel_cuts_to_the_header(self):
        self.run_sample(timeout_ms=1)
        self.assertEqual(self.fk.calls[0], 'open')
        self.assertEqual(self.fk.program, bpf.capture_program(803, 'radiotap'))
        self.assertEqual((self.fk.block_bytes, self.fk.blocks, self.fk.retire_ms), (65536, 4, 25))

    def test_with_the_payload(self):
        self.fk.script.append(lambda: (self.fk.deliver(OFDM + BODY), self.fk.tick()) and None)
        result = self.run_sample(max_frames=1, payload=True)
        self.assertEqual(self.fk.program, bpf.capture_program(803, 'full'))
        doc = self.valid(result)
        self.assertEqual((doc['frames'][0]['rtap_raw'], doc['frames'][0]['dot11'], doc['frames'][0]['fcs_len']),
                         (OFDM.hex(), BODY.hex(), 4))
        self.assertEqual((doc['capture']['snaplen'], doc['capture']['cut']), ('full', 0))

    def test_frames_whose_header_cannot_be_followed_are_delivered_and_counted(self):
        def traffic():
            self.fk.deliver(*cut())
            self.fk.deliver(b'\x01' + OFDM[1:], 58)                                 # fails the shape check
            self.fk.deliver(bytes.fromhex('00000c00' '00000040' '00000000'), 40)    # passes it, fails the rule
            self.fk.tick()
        self.fk.script.append(traffic)
        result = self.run_sample(max_frames=3)
        self.assertEqual([f.rtap_error for f in result.frames], [None, 'version', 'vendor_namespace'])
        self.assertEqual(result.capture.malformed, 2)
        doc = self.valid(result)
        self.assertEqual([f.get('rtap_error') for f in doc['frames']], [None, 'version', 'vendor_namespace'])

    def test_the_interface_went_down(self):
        self.fk.script.extend([arrive(self.fk, 2), lambda: setattr(self.fk, 'error', errno.ENETDOWN)])
        result = self.run_sample(max_frames=10)
        self.assertEqual((result.capture.ended, result.capture.frames_returned), ('iface_down', 2))
        self.valid(result)

    def test_an_interrupt_closes_the_capture_and_goes_on_up(self):
        self.fk.fail[1] = KeyboardInterrupt()
        with self.assertRaises(KeyboardInterrupt):
            self.run_sample()
        self.assertFalse(self.fk.alive)
        self.assertEqual(self.fk.calls, ['open', 'poll', 'attach', 'close'])       # the fast path: no count

    def test_a_socket_error_is_a_capture_error(self):
        self.fk.fail[1] = OSError(errno.ENOBUFS, 'injected')
        with self.assertRaises(CaptureError) as caught:
            self.run_sample()
        self.assertEqual((caught.exception.code, caught.exception.errno), ('kernel', errno.ENOBUFS))
        self.assertFalse(self.fk.alive)

    def test_an_error_while_closing_is_a_capture_error_too(self):
        self.fk.script.append(arrive(self.fk, 1))
        self.fk.fail[2] = OSError(errno.EIO, 'attach refused')                      # the first step of the close
        with self.assertRaises(CaptureError) as caught:
            self.run_sample(max_frames=1)
        self.assertEqual((caught.exception.code, caught.exception.errno), ('kernel', errno.EIO))
        self.assertFalse(self.fk.alive)

    def test_a_block_that_lies_ends_the_sample_with_its_reason(self):
        def lie():
            arrive(self.fk, 2)()
            struct.pack_into('=I', self.fk.mm, 48, 16)          # a next offset into its own frame
        self.fk.script.append(lie)
        with self.assertRaises(CaptureError) as caught:
            self.run_sample()
        self.assertEqual(caught.exception.reason, 'chain')
        self.assertFalse(self.fk.alive)


class EveryWayOut(unittest.TestCase):
    """One sample, interrupted wherever CPython lets an interrupt in (interrupts.py says where that is). The
    interrupt goes up, and the capture is closed by then: not later, when the exception is forgotten."""
    ENGINE = (session.__file__, _py.__file__, ringmod.__file__, framemod.__file__, _impl.__file__)

    def scenario(self, fk):
        fk.script.extend([arrive(fk, 5), lambda: 'idle', arrive(fk, 7, start=5), arrive(fk, 9, start=12)])
        # the clock is C code, as time.monotonic_ns is: a call into it is a place an interrupt can arrive
        return session._sample(fk, 16, 2000, False, itertools.count(10**9, 10**6).__next__)

    def test_the_scenario_itself(self):
        fk = FakeKernel()
        result = self.scenario(fk)
        self.assertEqual((len(result.frames), result.capture.ended, result.capture.accounting),
                         (16, 'max_frames', 'exact'))
        self.assertFalse(fk.alive)

    def test_an_interrupt_wherever_one_can_arrive(self):
        total = interrupts.places(self.ENGINE, 'arrival', lambda: self.scenario(FakeKernel()))
        self.assertGreater(total, 100)
        for n in range(total):
            fk = FakeKernel()
            kept = None
            with interrupts.Trap(self.ENGINE, n, 'arrival') as trap:
                try:
                    self.scenario(fk)
                except KeyboardInterrupt as error:
                    kept = error                # with its traceback: nothing is freed behind the test's back
            self.assertIsNotNone(kept, 'place %d (%s): the interrupt did not come out' % (n, trap.fired))
            self.assertFalse(fk.mm is not None and fk.alive, 'place %d (%s)' % (n, trap.fired))


class Arguments(unittest.TestCase):
    def test_what_is_refused_before_anything_opens(self):
        for kw in (dict(max_frames=0), dict(timeout_ms=0), dict(max_frames=-3), dict(max_frames=True),
                   dict(timeout_ms=1.5), dict(ifname='')):
            args = dict(ifname='wlan0', max_frames=16, timeout_ms=2000)
            args.update(kw)
            with self.assertRaises(CaptureError) as caught:
                _capture.sample(**args)
            self.assertEqual(caught.exception.code, 'invalid_argument', kw)

    def test_the_package_offers_it(self):
        self.assertIs(_capture.sample, session.sample)
        self.assertIn('sample', _capture.__all__)


if __name__ == '__main__':
    unittest.main()
