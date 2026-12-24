# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The monitor.sample cases judge frames as the catalog shapes them (Rtap keys, rtap null with rtap_error), over a
scripted call, so they are proven before the op exists in the SDK."""
import argparse
import unittest
import zlib

from rtl8814au.conformance.cases import iface_set_monitor_flags as flags_cases
from rtl8814au.conformance.cases import monitor_sample as cases
from rtl8814au.conformance.check import Ctx, Fail

BEACON = bytes.fromhex('80000000ffffffffffff020000000002020000000002' + '1000') + b'\0' * 12


def rtap(**kw):
    r = dict.fromkeys(('ampdu_ref', 'antenna', 'band', 'chains', 'fcs_included', 'fcs_ok', 'flags', 'frag', 'freq',
                       'it_len', 'mcs', 'modulation', 'rate_kbps', 'rx_flags', 'signal_dbm', 'vht', 'wep', 'vendor',
                       'quality'))
    r.update(freq=2437, flags=0x10, fcs_included=True, fcs_ok=True, it_len=18, band='2ghz', rx_flags=0)
    r.update(kw)
    return r


def frame(rt, dot11=None, fcs=None):
    body = dot11 if dot11 is not None else BEACON
    crc = zlib.crc32(body).to_bytes(4, 'little') if fcs is None else fcs
    raw = bytes([0, 0, 18, 0]) + b'\0' * 14
    n = len(raw) + len(body) + 4
    return {'ts_ns': 1, 'ts_source': 'kernel-rx', 'len': n, 'cap_len': n, 'rtap': rt,
            'rtap_raw': raw.hex(), 'dot11': (body + crc).hex(), 'fcs_len': 4}


class FS(object):
    def read(self, path):
        return 'CapEff:\t000001ffffffffff\n' if path == '/proc/self/status' else None

    def listdir(self, path):
        return None

    def realpath(self, path):
        return None


def cut_to_header(f):
    """FRAME as a sample with payload=false returns it: the radiotap header only, no payload keys."""
    g = dict((k, v) for k, v in f.items() if k not in ('rtap_raw', 'dot11', 'fcs_len'))
    if g['rtap'] is not None:
        g['cap_len'] = min(g['len'], g['rtap']['it_len'])
    return g


def report(frames, payload, **over):
    """The CaptureReport an honest engine gives for FRAMES; OVER replaces fields."""
    c = {'ended': 'max_frames', 'duration_ms': 120, 'frames_returned': len(frames), 'frames_unread': 0,
         'kernel_stored': len(frames), 'kernel_dropped': 0, 'ring_freezes': 0,
         'cut': 0 if payload else sum(1 for f in frames if f['cap_len'] < f['len']),
         'malformed': sum(1 for f in frames if f['rtap'] is None), 'accounting': 'exact', 'filter': None,
         'snaplen': 'full' if payload else 'radiotap', 'ring': {'block_bytes': 65536, 'blocks': 4, 'retire_ms': 20},
         'engine': {}}
    c.update(over)
    return c


class Script(object):
    """A call that answers each op from a table; monitor.sample answers FRAMES (cut to their headers unless payload
    is asked for) with the report an honest engine gives, CAPTURE fields replaced."""

    def __init__(self, frames, rx=None, capture=None):
        self.frames = frames
        self.rx = rx or {'always': ['freq', 'flags'], 'conditional': [], 'never': ['vht']}
        self.capture = capture or {}

    def __call__(self, op, args, **kw):
        payload = bool(args.get('payload'))
        frames = self.frames if payload else [cut_to_header(f) for f in self.frames]
        res = {'iface.info': {'ifname': 'wlan0', 'iftype': 'monitor', 'up': True, 'freq': 2437, 'width': 20},
               'adapter.capabilities': {'bands': {'2ghz': {'freqs': [2412, 2437], 'disabled': [], 'widths': [20, 40],
                                                          'flags': {}}}},
               'link.set_state': {}, 'iface.set_channel': {}, 'iface.set_type': {},
               'monitor.profile': {'radiotap_rx': self.rx},
               'monitor.sample': {'frames': frames, 'capture': report(frames, payload, **self.capture)}}[op]
        return {'ok': True, 'op': op, 'result': res, 'changed': False, 'previous': {}, 'warnings': []}


def ctx(frames, **kw):
    return Ctx(Script(frames, **kw), FS(), argparse.Namespace(ifname='wlan0'), cases.OP)


class SampleCases(unittest.TestCase):
    def test_good_frames_pass(self):
        for fn in (cases.case_payload, cases.case_declared_fields_and_only_those):
            fn(ctx([frame(rtap()), frame(rtap(signal_dbm=-40))]))

    def test_a_zero_signal_is_a_value_the_header_never_carried(self):
        with self.assertRaisesRegex(Fail, r"0 for absent \['signal_dbm'\]"):
            cases.case_declared_fields_and_only_those(ctx([frame(rtap(signal_dbm=0))]))

    def test_an_unreadable_header_fails_and_names_the_reader_error(self):
        f = frame(None)
        f['rtap_error'] = 'length'
        for fn in (cases.case_payload, cases.case_declared_fields_and_only_those):
            with self.assertRaisesRegex(Fail, r'1 of 2 frames have no readable radiotap \(first: length'):
                fn(ctx([frame(rtap()), f]))

    def test_every_sample_accounts_for_itself(self):
        """The CaptureReport of each sample: exact accounting, kernel_stored = returned + unread, returned = the
        frames given, malformed = the frames without radiotap (each with a one-word rtap_error), and with payload
        off every frame with a body cut to its radiotap header and counted in cut."""
        good = [frame(rtap()), frame(rtap(signal_dbm=-40))]
        cases.case_frame_shape(ctx(good))
        for over, why in (({'accounting': 'inexact'}, 'accounting inexact'),
                          ({'kernel_stored': 3}, 'kernel_stored 3 != frames_returned 2 \\+ frames_unread 0'),
                          ({'frames_returned': 5, 'kernel_stored': 5}, 'frames_returned 5, 2 frames given'),
                          ({'malformed': 1}, 'malformed 1, 0 frames without radiotap'),
                          ({'cut': 0}, 'cut 0, 2 frames cut to their radiotap header')):
            with self.assertRaisesRegex(Fail, why):
                cases.case_frame_shape(ctx(good, capture=over))
        bad = frame(None)
        bad['rtap_error'] = 'it_len 70 past the frame'
        with self.assertRaisesRegex(Fail, "rtap_error is not one word: 'it_len 70 past the frame'"):
            cases.case_frame_shape(ctx([frame(rtap()), bad]))
        whole = cut_to_header(frame(rtap()))
        whole['cap_len'] = whole['len']
        c = ctx([])
        c._call = lambda op, args, **kw: Script([])(op, args) if op != cases.OP else {
            'ok': True, 'op': op, 'result': {'frames': [whole], 'capture': report([whole], False, cut=0)},
            'changed': False, 'previous': {}, 'warnings': []}
        with self.assertRaisesRegex(Fail, 'payload off, yet 1 frames carry more than their radiotap header'):
            cases.case_frame_shape(c)

    def test_a_monitor_that_is_down_is_wrong_state_naming_link_set_state(self):
        calls = []

        def call(op, args, **kw):
            calls.append((op, dict(args)))
            if op == cases.OP:
                return {'ok': False, 'op': op, 'error': {'code': 'wrong_state', 'hint': 'link.set_state up first'}}
            return Script([])(op, args)
        c = Ctx(call, FS(), argparse.Namespace(ifname='wlan0'), cases.OP)
        c.cap_net_admin = c.cap_net_raw = True
        cases.case_a_monitor_that_is_down_is_refused(c)
        self.assertIn(('link.set_state', {'ifname': 'wlan0', 'up': False}), calls)

    def test_fcs_ok_must_agree_with_the_crc(self):
        with self.assertRaisesRegex(Fail, 'CRC-32 says False, fcs_ok True'):
            cases.case_payload(ctx([frame(rtap(), fcs=b'\0\0\0\0')]))
        cases.case_payload(ctx([frame(rtap(fcs_ok=False), fcs=b'\0\0\0\0')]))

    def test_a_truncated_frame_is_not_crc_checked(self):
        f = frame(rtap(), fcs=b'\0\0\0\0')
        f['len'] += 100
        cases.case_payload(ctx([f]))

    def test_bad_fcs_count_refuses_unreadable_headers(self):
        f = frame(None)
        f['rtap_error'] = 'bad presence word'
        with self.assertRaisesRegex(Fail, 'no readable radiotap'):
            flags_cases._bad_fcs(ctx([frame(rtap(fcs_ok=False)), f]), 'wlan0')
        self.assertEqual(flags_cases._bad_fcs(ctx([frame(rtap(fcs_ok=False)), frame(rtap())]), 'wlan0'), (1, 2))


if __name__ == '__main__':
    unittest.main()
