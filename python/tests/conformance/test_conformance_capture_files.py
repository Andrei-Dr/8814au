# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The monitor.capture cases' own file readers, and the cases themselves over a scripted call whose capture writes
files built here byte by byte (never by the SDK's writer)."""
import argparse
import os
import struct
import unittest
import zlib

from rtl8814au import __version__ as SDK_VERSION
from rtl8814au.conformance.cases import monitor_capture as cases
from rtl8814au.conformance.cases.monitor_capture import read_pcap, read_pcapng
from rtl8814au.conformance.check import Ctx, Fail, Skip

FRAME = b'\x00\x00\x08\x00\x00\x00\x00\x00' + b'\xd4\x00\x00\x00' + b'\x02\x00\x00\x00\x00\x01'
DOT11 = bytes.fromhex('80000000ffffffffffff020000000002020000000002') + b'\0' * 14


def fcs_frame(good=True):
    """A radiotap header with FLAGS (FCS at end), the 802.11 frame and its FCS, fcs_ok as GOOD says."""
    crc = zlib.crc32(DOT11).to_bytes(4, 'little') if good else b'\0\0\0\0'
    return b'\x00\x00\x09\x00\x02\x00\x00\x00' + bytes([0x10 if good else 0x50]) + DOT11 + crc


def opt(code, value):
    return struct.pack('<HH', code, len(value)) + value + b'\0' * (-len(value) % 4)


def pcap(order='<', magic=0xa1b23c4d, link=127, frames=(FRAME, FRAME), snap=None):
    out = struct.pack(order + 'IHHiIII', magic, 2, 4, 0, 0, 65535, link)
    for f in frames:
        incl = len(f) if snap is None else min(len(f), snap)
        out += struct.pack(order + 'IIII', 1, 2, incl, len(f)) + f[:incl]
    return out


def block(typ, body, order='<'):
    pad = body + b'\0' * (-len(body) % 4)
    n = 12 + len(pad)
    return struct.pack(order + 'II', typ, n) + pad + struct.pack(order + 'I', n)


def pcapng(order='<', link=127, frames=(FRAME,), userappl=None, desc=None, tsresol=9):
    shb_opts = (opt(4, userappl.encode()) + opt(0, b'')) if userappl and order == '<' else b''
    out = block(0x0a0d0d0a, struct.pack(order + 'IHHq', 0x1a2b3c4d, 1, 0, -1) + shb_opts, order)
    idb_opts = b''
    if order == '<':
        idb_opts = (opt(3, desc.encode()) if desc else b'') + (opt(9, bytes([tsresol])) if tsresol else b'')
        idb_opts += opt(0, b'') if idb_opts else b''
    out += block(1, struct.pack(order + 'HHI', link, 0, 0) + idb_opts, order)
    for f in frames:
        out += block(6, struct.pack(order + 'IIIII', 0, 0, 1, len(f), len(f)) + f, order)
    return out


class Readers(unittest.TestCase):
    def test_pcap_both_byte_orders(self):
        for order in '<>':
            f = read_pcap(pcap(order))
            self.assertEqual((f['link'], f['nano'], [r[:2] for r in f['records']]), (127, True, [(18, 18)] * 2))
        f = read_pcap(pcap(magic=0xa1b2c3d4, frames=()))
        self.assertEqual((f['link'], f['nano'], f['records']), (127, False, []))

    def test_pcap_records_carry_incl_and_orig(self):
        f = read_pcap(pcap(frames=(FRAME,), snap=10))
        self.assertEqual(f['records'], [(10, 18, FRAME[:10])])

    def test_pcap_cut_record_is_an_error(self):
        with self.assertRaisesRegex(ValueError, 'cut'):
            read_pcap(pcap()[:-3])
        with self.assertRaisesRegex(ValueError, 'not a pcap'):
            read_pcap(b'\0' * 24)

    def test_pcapng_both_byte_orders(self):
        for order in '<>':
            f = read_pcapng(pcapng(order, frames=(FRAME, FRAME, FRAME)))
            self.assertEqual((f['links'], [r[:2] for r in f['records']]), ([127], [(18, 18)] * 3))

    def test_pcapng_options(self):
        f = read_pcapng(pcapng(userappl='rtl8814au 1.0.0 (python)', desc='rtw_api 1.0+abc srcversion XYZ'))
        self.assertEqual((f['userappl'], f['descriptions'], f['tsresol']),
                         ('rtl8814au 1.0.0 (python)', ['rtw_api 1.0+abc srcversion XYZ'], [9]))
        f = read_pcapng(pcapng(tsresol=None))
        self.assertEqual((f['userappl'], f['descriptions'], f['tsresol']), (None, [None], [None]))

    def test_pcapng_bad_trailer_is_an_error(self):
        data = bytearray(pcapng())
        data[-1] ^= 1
        with self.assertRaisesRegex(ValueError, 'does not hold'):
            read_pcapng(bytes(data))
        with self.assertRaisesRegex(ValueError, 'not a pcapng'):
            read_pcapng(pcap())


class FS(object):
    def read(self, path):
        return 'CapEff:\t000001ffffffffff\n' if path.lstrip('/') == 'proc/self/status' else None

    def listdir(self, path):
        return None

    def realpath(self, path):
        return None


class Capture(object):
    """A call where monitor.capture writes FILE(format, args) to the path and reports what it wrote; REPORT fields
    replace the honest report; a second capture to an existing path is refused."""

    def __init__(self, file, **report):
        self.file, self.report = file, report

    def __call__(self, op, args, **kw):
        res = {'iface.info': {'ifname': 'wlan0', 'iftype': 'monitor', 'up': True, 'freq': 2437, 'width': 20},
               'adapter.capabilities': {'bands': {'2ghz': {'freqs': [2437], 'disabled': [], 'widths': [20],
                                                          'flags': {}}}},
               'driver.identity': {'module': {'rtw_api': '1.0+abc', 'srcversion': 'XYZ'}},
               'link.set_state': {}, 'iface.set_channel': {}, 'iface.set_type': {}}
        if op != cases.OP:
            return {'ok': True, 'op': op, 'api': {'sdk': '1.0.0'}, 'result': res[op], 'changed': False,
                    'previous': {}, 'warnings': []}
        if os.path.exists(args['path']):
            return {'ok': False, 'op': op, 'error': {'code': 'invalid_argument', 'message': 'exists'}}
        data = self.file(args.get('format', 'pcapng'), args)
        with open(args['path'], 'wb') as f:
            f.write(data)
        recs = cases._read(args.get('format', 'pcapng'), data)['records']
        snap = args.get('snaplen')
        c = {'ended': 'duration', 'duration_ms': args.get('duration_ms', 0), 'frames_returned': len(recs),
             'frames_unread': 0, 'kernel_stored': len(recs), 'kernel_dropped': 0, 'ring_freezes': 0,
             'cut': sum(1 for i, o, _ in recs if i < o), 'malformed': 0, 'accounting': 'exact', 'filter': None,
             'snaplen': 'full' if snap is None else snap, 'ring': {'block_bytes': 65536, 'blocks': 4, 'retire_ms': 100},
             'engine': {}}
        c.update(self.report)
        return {'ok': True, 'op': op, 'api': {'sdk': '1.0.0'}, 'changed': True, 'previous': {}, 'warnings': [],
                'result': {'path': args['path'], 'format': args.get('format', 'pcapng'), 'frames_written': len(recs),
                           'bytes_written': len(data), 'capture': c}}


def ctx(file, **report):
    c = Ctx(Capture(file, **report), FS(), argparse.Namespace(ifname='wlan0'), cases.OP)
    c.cap_net_admin = c.cap_net_raw = True
    return c


def run(case, c):
    try:
        case(c)
    finally:
        c.run_cleanups()


def files(frames=None, **kw):
    frames = frames if frames is not None else (fcs_frame(), fcs_frame(False))
    return lambda fmt, args: (pcap(frames=frames, snap=args.get('snaplen')) if fmt == 'pcap'
                              else pcapng(frames=frames, **kw))


GOOD_NG = dict(userappl='rtl8814au %s (python, pure)' % SDK_VERSION, desc='8814au rtw_api 1.0+abc srcversion XYZ')


class Cases(unittest.TestCase):
    def test_honest_files_pass(self):
        run(cases.case_pcap_file_reads_back, ctx(files()))
        run(cases.case_pcapng_file_reads_back, ctx(files(**GOOD_NG)))
        run(cases.case_pcapng_names_the_sdk_and_the_module, ctx(files(**GOOD_NG)))
        run(cases.case_snaplen_cuts_every_record, ctx(files()))
        run(cases.case_duration_ends_within_one_retire, ctx(files(), duration_ms=1050))

    def test_the_report_must_match_the_file(self):
        for over, why in (({'frames_returned': 3}, 'capture.frames_returned 3, 2 records'),
                          ({'accounting': 'inexact'}, 'accounting inexact'),
                          ({'kernel_stored': 4}, 'kernel_stored 4 != frames_returned 2'),
                          ({'cut': 1}, 'cut 1'), ({'malformed': 1}, 'malformed 1 on real frames')):
            with self.assertRaisesRegex(Fail, why):
                run(cases.case_pcap_file_reads_back, ctx(files(), **over))

    def test_microsecond_time_and_a_wrong_crc_verdict_fail(self):
        micro = lambda fmt, args: pcap(magic=0xa1b2c3d4, frames=(fcs_frame(),))  # noqa: E731
        with self.assertRaisesRegex(Fail, 'microsecond pcap magic'):
            run(cases.case_pcap_file_reads_back, ctx(micro))
        lying = fcs_frame()[:-4] + b'\0\0\0\0'  # flags say fcs_ok, the CRC says otherwise
        with self.assertRaisesRegex(Fail, 'CRC-32 says False, fcs_ok True'):
            run(cases.case_pcap_file_reads_back, ctx(files(frames=(lying,))))

    def test_pcapng_time_resolution_and_stamp(self):
        with self.assertRaisesRegex(Fail, r'if_tsresol \[6\]'):
            run(cases.case_pcapng_file_reads_back, ctx(files(tsresol=6, **GOOD_NG)))
        with self.assertRaisesRegex(Fail, "shb_userappl 'other 1.0.0', SDK %r" % SDK_VERSION):
            run(cases.case_pcapng_names_the_sdk_and_the_module,
                ctx(files(userappl='other 1.0.0', desc=GOOD_NG['desc'])))
        with self.assertRaisesRegex(Fail, "lacks the srcversion 'XYZ'"):
            run(cases.case_pcapng_names_the_sdk_and_the_module, ctx(files(userappl=GOOD_NG['userappl'],
                                                                           desc='rtw_api 1.0+abc')))

    def test_snaplen_must_cut_and_count(self):
        long = FRAME + b'\0' * 100  # longer than the snaplen the case asks for
        whole = lambda fmt, args: pcap(frames=(long,))  # noqa: E731 - ignores snaplen
        with self.assertRaisesRegex(Fail, 'not cut to min'):
            run(cases.case_snaplen_cuts_every_record, ctx(whole))

    def test_duration_past_one_retire_fails_and_silence_proves_nothing(self):
        with self.assertRaisesRegex(Fail, 'duration_ms 1200 for a 1000 ms bound'):
            run(cases.case_duration_ends_within_one_retire, ctx(files(), duration_ms=1200))
        with self.assertRaisesRegex(Skip, 'silent channel'):
            run(cases.case_pcap_file_reads_back, ctx(files(frames=())))

    def test_a_second_capture_to_the_same_path_is_refused(self):
        c = ctx(files())
        calls = []
        inner = c._call

        def spy(op, args, **kw):
            calls.append(op)
            return inner(op, args, **kw)
        c._call = spy
        run(cases.case_pcap_file_reads_back, c)
        self.assertEqual(calls.count(cases.OP), 2)


if __name__ == '__main__':
    unittest.main()
