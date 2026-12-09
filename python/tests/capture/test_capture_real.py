# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""capture() on a real packet ring, judged by the tools people trust: the same traffic through tcpdump at once,
and the files it writes read back by tcpdump, tshark and capinfos.

The traffic is sent on the loopback interface by a child process while capture() runs. The comparisons are
capdiff.py's, the same code a lab run uses on files from a radio. Needs Linux, CAP_NET_RAW, tcpdump and tshark
(with capinfos); where a gate sets RTL8814AU_REQUIRE_TCPDUMP=1 and RTL8814AU_REQUIRE_TSHARK=1 nothing skips.
"""
import os
import shutil
import signal
import struct
import subprocess
import sys
import tempfile
import time
import unittest
import zlib

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), os.pardir))     # rtap_oracle is one up

import capdiff  # noqa: E402
import hand_tshark  # noqa: E402
import rtap_oracle  # noqa: E402
from onlinux import packet_socket  # noqa: E402
from rtl8814au import pcap, radiotap  # noqa: E402
from rtl8814au._capture import session  # noqa: E402
from rtl8814au._capture.backend import PacketBackend  # noqa: E402
from test_ring_real import LO, frame, sender  # noqa: E402

ACK = bytes.fromhex('d4000000' '020000000001')
INFO = {'rtw_api': '1.0+000000000000', 'srcversion': '0123456789ABCDEF0123456', 'monitor_flags': 'fcsfail=honored'}


def need_tools(test, *names):
    """Skip without these tools; fail instead where the run says it may not skip for want of them
    (RTL8814AU_REQUIRE_TCPDUMP=1 for tcpdump, RTL8814AU_REQUIRE_TSHARK=1 for tshark and capinfos)."""
    absent = [name for name in capdiff.missing() if name in names]
    if absent:
        for name in absent:
            if os.environ.get('RTL8814AU_REQUIRE_TCPDUMP' if name == 'tcpdump' else 'RTL8814AU_REQUIRE_TSHARK') == '1':
                test.fail('%s is not installed, and this run may not skip for want of it' % name)
        test.skipTest('not installed: %s' % ', '.join(absent))


def feed(frames, delay=0.4):
    """A child that sends these frames on the loopback interface, after `delay` seconds, and ends. Returns its
    pid. It sends in bursts with a breath between them, so that neither reader has to drop."""
    pid = os.fork()
    if pid:
        return pid
    try:
        sock = sender()
        time.sleep(delay)
        for i, data in enumerate(frames):
            sock.send(data)
            if i % 200 == 199:
                time.sleep(0.004)
    finally:
        os._exit(0)


def capture(path, fmt, snaplen, n, info=None):
    return session._capture(PacketBackend('lo', linktype=LO), path, fmt, snaplen, 20000, n, None, info,
                            time.monotonic_ns)


class BesideTcpdump(unittest.TestCase):
    """D1: every frame capture() wrote is in tcpdump's file, in the same order, byte for byte."""

    def window(self, fmt, snaplen, n):
        need_tools(self, 'tcpdump')
        tmp = tempfile.mkdtemp(prefix='rtl8814au-beside-')
        self.addCleanup(shutil.rmtree, tmp)
        ours, theirs, errors = '%s/w.ours.%s' % (tmp, fmt), tmp + '/w.tcpdump.pcap', tmp + '/w.tcpdump.err'
        with open(errors, 'w') as err:
            # -Z: as root, tcpdump would otherwise change user before it opens the file it writes
            proc = subprocess.Popen(['tcpdump', '-i', 'lo', '-w', theirs, '-B', '8192', '-s', str(snaplen or 0), '-n',
                                     '--time-stamp-precision=nano'] + (['-Z', 'root'] if os.geteuid() == 0 else []),
                                    stderr=err)
        try:
            deadline = time.monotonic() + 10
            while 'listening on' not in open(errors).read():
                self.assertIsNone(proc.poll(), 'tcpdump died: ' + open(errors).read())
                self.assertLess(time.monotonic(), deadline, 'tcpdump never started: ' + open(errors).read())
                time.sleep(0.02)
            sent = [frame(i, size=60 + i % 1400) for i in range(n)]
            pid = feed(sent)
            try:
                result = capture(ours, fmt, snaplen, n)
            finally:
                os.waitpid(pid, 0)
            # tcpdump gets a block of its ring that is not full only when libpcap's timer closes it (1 s):
            # stopped earlier, it leaves those frames unwritten
            time.sleep(1.5)
            self.assertIsNone(proc.poll(), 'tcpdump died: ' + open(errors).read())
        finally:
            proc.send_signal(signal.SIGINT)
            rc = proc.wait(10)
        doc = result.to_json()
        row = capdiff.window_row(ours, theirs, open(errors).read(), rc, doc, inside=False)
        print('capture differential (%s, snaplen %s): %s | %s | frames %s in tcpdump\'s %s, bytes %s, ended %s'
              % (fmt, snaplen or 'full', capdiff.versions()['tcpdump'], row['verdict'], row.get('frames'),
                 row.get('tcpdump_frames'), row.get('bytes'), doc['capture']['ended']))
        self.assertEqual(row['verdict'], 'pass', row)
        self.assertEqual((doc['frames_written'], doc['capture']['ended'], doc['capture']['accounting']),
                         (n, 'max_frames', 'exact'))
        self.assertEqual(doc['bytes_written'], os.path.getsize(ours))
        return doc, sent, capdiff.read(ours)

    @packet_socket
    def test_whole_frames_into_pcapng(self):
        doc, sent, ours = self.window('pcapng', None, int(os.environ.get('RTL8814AU_DIFF_N', '5000')))
        self.assertEqual([data for _, _, data in ours['records']], sent)
        self.assertEqual((doc['capture']['snaplen'], doc['capture']['cut'], doc['capture']['malformed']),
                         ('full', 0, 0))

    @packet_socket
    def test_a_snap_length_into_pcap(self):
        doc, sent, ours = self.window('pcap', 100, 3000)
        self.assertEqual([(orig, data) for _, orig, data in ours['records']], [(len(f), f[:100]) for f in sent])
        self.assertEqual((ours['snaplen'], doc['capture']['snaplen']), (100, 100))
        self.assertEqual(doc['capture']['cut'], sum(1 for f in sent if len(f) > 100))


class ReadBack(unittest.TestCase):
    """D2 and D3: a file of every header layout of the driver, written by capture(), read by the tools."""

    def frames(self):
        vectors = rtap_oracle.vectors()
        seen, headers = set(), []
        for i, (header, _) in enumerate(vectors):
            if header[:8] not in seen or i % 97 == 0:           # every layout, and a spread of values
                seen.add(header[:8])
                headers.append(header)
        self.assertEqual(len(seen), rtap_oracle.LAYOUTS)
        out = []
        for header in headers:
            words = 1
            while struct.unpack_from('<I', header, 4 * words)[0] & 1 << 31:
                words += 1
            fcs = header[4 + 4 * words] & 0x10                  # the flags field follows the presence words
            out.append(header + ACK + (struct.pack('<I', zlib.crc32(ACK)) if fcs else b''))
        return out

    @packet_socket
    def test_every_layout_through_the_ring_into_both_formats(self):
        need_tools(self, *capdiff.TOOLS)
        frames = self.frames()
        tmp = tempfile.mkdtemp(prefix='rtl8814au-readback-')
        self.addCleanup(shutil.rmtree, tmp)
        for fmt in pcap.FORMATS:
            path = '%s/layouts.%s' % (tmp, fmt)
            pid = feed(frames)
            try:
                result = capture(path, fmt, None, len(frames), INFO)
            finally:
                os.waitpid(pid, 0)
            self.assertEqual((result.frames_written, result.capture.accounting, result.capture.malformed),
                             (len(frames), 'exact', 0))
            ours = capdiff.read(path)
            self.assertEqual((ours['format'], ours['linktype'], ours['snaplen']), (fmt, 127, 262144))
            self.assertEqual([data for _, _, data in ours['records']], frames)
            self.assertEqual([orig for _, orig, _ in ours['records']], [len(f) for f in frames])
            stamps = [ts for ts, _, _ in ours['records']]
            self.assertEqual(stamps, sorted(stamps))
            self.assertLess(abs(stamps[0] - time.time_ns()), 60 * 10**9)            # the kernel's wall clock
            if fmt == 'pcapng':
                about = ours['about']
                self.assertTrue(about['userappl'].startswith('rtl8814au '), about)
                self.assertEqual((about['if_name'], pcap.parse_description(about['if_description'])), ('lo', INFO))
            back = capdiff.readback_rows(path, len(frames))
            fields = capdiff.fields_row(path)
            print('capture read-back (%s): %s | %s | %s' % (
                fmt, ' | '.join(capdiff.versions().values()),
                ', '.join('%s %s' % (row['tool'], row['verdict']) for row in back),
                'tshark fields: %d records, %d layouts, %d differ' % (fields['records'], fields['layouts'],
                                                                      fields.get('differ', -1))))
            self.assertEqual([row for row in back if row['verdict'] != 'pass'], [])
            self.assertEqual((fields['verdict'], fields['differ'], fields['undecodable'], fields['layouts']),
                             ('pass', 0, 0, rtap_oracle.LAYOUTS), fields)


class LargeSnapLength(unittest.TestCase):
    """capture() takes a snap length up to 2^32 - 1 and writes it into the file's header; libpcap's own bound is
    262144. A file that states more must still read back whole, by every tool."""

    def test_a_snap_length_above_libpcaps_bound_reads_back(self):
        need_tools(self, *capdiff.TOOLS)
        from fakekernel import FakeKernel
        tmp = tempfile.mkdtemp(prefix='rtl8814au-snap-')
        self.addCleanup(shutil.rmtree, tmp)
        for fmt in pcap.FORMATS:
            fk = FakeKernel()
            sent = [frame(i, size=60 + i * 100) for i in range(5)]
            fk.script.append(lambda fk=fk, sent=sent: [fk.deliver(d, sec=1765238400, nsec=i) for i, d in enumerate(sent)]
                             and fk.tick())
            path = '%s/big.%s' % (tmp, fmt)
            result = session._capture(fk, path, fmt, 1000000, None, 5, None, None, fk.clock)
            ours = capdiff.read(path)
            self.assertEqual((ours['snaplen'], result.capture.snaplen, result.frames_written), (1000000, 1000000, 5))
            self.assertEqual([data for _, _, data in ours['records']], sent)
            back = capdiff.readback_rows(path, 5)
            self.assertEqual([row for row in back if row['verdict'] != 'pass'], [], back)


def hand_header(freq=5180, chan_flags=0x0140, mcs=None, vht=None):
    """A header of this driver's fields (flags with the FCS bit, channel, signal, antenna, RX flags) plus an MCS
    field (known, flags, index) or a VHT field (known, flags, bandwidth, mcs_nss of user 0), written byte by byte
    as test_radiotap_rx.py writes its vectors: the values the builder never emits."""
    present = (1 << 1) | (1 << 3) | (1 << 5) | (1 << 11) | (1 << 14)
    body = struct.pack('<BxHHbBH', 0x10, freq, chan_flags, -52, 1, 0)        # flags, pad, channel, signal, antenna, rx
    if mcs is not None:
        present |= 1 << 19
        body += bytes(mcs)
    if vht is not None:
        present |= 1 << 21
        known, flags, bw, user0 = vht
        body += struct.pack('<HBB', known, flags, bw) + bytes([user0, 0, 0, 0]) + bytes([0, 0]) + struct.pack('<H', 0)
    return bytes([0, 0]) + struct.pack('<HI', 8 + len(body), present) + body


# Each null-by-rule case of the parser (capdiff.RULES), the short guard interval and the two 20 MHz halves of a
# 40 MHz channel: (what it is, header, the rule it must count, or None)
HAND = (
    ('no band flag', hand_header(5955, 0x0040), capdiff.RULES[0]),
    ('both band flags', hand_header(2412, 0x0180 | 0x0020), capdiff.RULES[0]),
    ('no modulation flag', hand_header(5180, 0x0100), capdiff.RULES[1]),
    ('two modulation flags', hand_header(2412, 0x0080 | 0x0420), capdiff.RULES[1]),
    ('MCS index not known', hand_header(mcs=(0x05, 0x05, 3)), capdiff.RULES[2]),
    ('VHT user 0 without streams', hand_header(vht=(0x0044, 0x04, 4, 0x90)), capdiff.RULES[3]),
    ('VHT bandwidth with a sideband', hand_header(vht=(0x0044, 0x00, 5, 0x11)), capdiff.RULES[4]),
    ('MCS short guard interval', hand_header(mcs=(0x07, 0x05, 15)), None),
    ('MCS 20L', hand_header(mcs=(0x07, 0x02, 3)), None),
    ('MCS 20U', hand_header(mcs=(0x07, 0x03, 3)), None),
    ('VHT short guard interval', hand_header(vht=(0x0044, 0x04, 4, 0x93)), None),
)


class HandVectors(unittest.TestCase):
    """The hand-written headers the builder never emits, through tshark: where the parser says null by one of
    its rules, tshark must print something the rule names, and everywhere else the 17 keys must agree."""

    def test_every_null_rule_sgi_and_the_20_mhz_halves_agree_with_tshark(self):
        need_tools(self, 'tshark')
        tmp = tempfile.mkdtemp(prefix='rtl8814au-hand-')
        self.addCleanup(shutil.rmtree, tmp)
        path = tmp + '/hand.pcap'
        frames = [header + ACK + struct.pack('<I', zlib.crc32(ACK)) for _, header, _ in HAND]
        with open(path, 'wb') as f:
            f.write(pcap.pcap_header() + b''.join(pcap.pcap_record(10**9 + i, len(d), d) for i, d in enumerate(frames)))
        row = capdiff.fields_row(path)
        print('hand vectors through tshark: %s | %s' % (capdiff.versions().get('tshark'), row))
        self.assertEqual((row['verdict'], row['differ'], row['undecodable'], row['records']),
                         ('pass', 0, 0, len(HAND)), row)
        counted = dict((rule, sum(1 for _, _, r in HAND if r == rule)) for rule in capdiff.RULES)
        self.assertEqual(row['null_by_rule'], counted)

    def test_the_recorded_tshark_rows_agree_without_tshark(self):
        # hand_tshark.py holds what tshark printed for HAND: the same judgment on a box without the tool
        self.assertEqual([name for name, _ in hand_tshark.ROWS], [name for name, _, _ in HAND])
        rules = dict.fromkeys(capdiff.RULES, 0)
        for (name, fields), (_, header, rule) in zip(hand_tshark.ROWS, HAND):
            before = dict(rules)
            seen = capdiff.as_rtap(dict((f, fields.get(f, [])) for f in capdiff.FIELDS), rules)
            self.assertEqual(radiotap.parse_rx(header).to_dict(), seen, name)
            self.assertEqual([r for r in rules if rules[r] != before[r]], [rule] if rule else [], name)


class Judge(unittest.TestCase):
    """The comparison itself, on made-up captures: what passes, what fails and what is void."""

    def setUp(self):
        self.tmp = tempfile.mkdtemp(prefix='rtl8814au-judge-')
        self.addCleanup(shutil.rmtree, self.tmp)

    def files(self, ours, theirs):
        a, b = self.tmp + '/w.ours.pcapng', self.tmp + '/w.tcpdump.pcap'
        with open(a, 'wb') as f:
            f.write(pcap.pcapng_header() + b''.join(pcap.pcapng_record(10**9 + i, len(d), d) for i, d in enumerate(ours)))
        with open(b, 'wb') as f:
            f.write(pcap.pcap_header() + b''.join(pcap.pcap_record(10**9 + i, len(d), d) for i, d in enumerate(theirs)))
        return a, b

    def judge(self, ours, theirs, said='0 packets dropped by kernel\n', rc=0, inside=True, **report):
        a, b = self.files(ours, theirs)
        doc = {'frames_written': len(ours), 'capture': dict({'kernel_dropped': 0, 'accounting': 'exact',
                                                              'snaplen': 'full', 'ended': 'duration'}, **report)}
        return capdiff.window_row(a, b, said, rc, doc, inside)

    def test_a_run_inside_tcpdumps_file_passes(self):
        f = [frame(i) for i in range(9)]
        row = self.judge(f[2:7], f)
        self.assertEqual((row['verdict'], row['run_starts_at'], row['frames']), ('pass', 2, 5))

    def test_frames_that_occur_often_do_not_mislead_the_search(self):
        ack = frame(0)[:18] + ACK
        theirs = [ack, ack, frame(1), ack, frame(2), ack, ack]
        self.assertEqual(self.judge([ack, frame(2), ack], theirs)['run_starts_at'], 3)

    def test_a_frame_missing_changed_or_out_of_order_fails(self):
        f = [frame(i) for i in range(9)]
        for ours in (f[2:4] + f[5:7], f[2:4] + [f[4][:-1] + b'\x01'] + f[5:7], [f[3], f[2], f[4]], [f[2], f[4], f[3]],
                     [frame(77)]):
            self.assertEqual(self.judge(ours, f)['verdict'], 'fail')

    def test_a_length_that_differs_fails(self):
        f = [frame(i) for i in range(5)]
        a, b = self.files(f[1:3], f)
        with open(a, 'wb') as out:
            out.write(pcap.pcapng_header() + pcap.pcapng_record(1, 96, f[1]) + pcap.pcapng_record(2, 97, f[2]))
        doc = {'frames_written': 2, 'capture': {'kernel_dropped': 0, 'accounting': 'exact', 'snaplen': 'full',
                                                'ended': 'duration'}}
        self.assertEqual(capdiff.window_row(a, b, '0 packets dropped by kernel\n', 0, doc, True)['verdict'], 'fail')

    def test_what_makes_a_window_void(self):
        f = [frame(i) for i in range(9)]
        for kw in (dict(rc=1), dict(said='tcpdump: unknown 802.11 type\n'), dict(said='3 packets dropped by kernel\n'),
                   dict(said='10 packets dropped by kernel\n'), dict(kernel_dropped=2), dict(accounting='inexact')):
            self.assertEqual(self.judge(f[2:7], f, **kw)['verdict'], 'void', kw)
        # on a radio the capture's window must be shown to lie inside tcpdump's
        self.assertEqual(self.judge(f[:5], f)['verdict'], 'void')
        self.assertEqual(self.judge(f[4:], f)['verdict'], 'void')
        self.assertEqual(self.judge(f[:5], f, inside=False)['verdict'], 'pass')

    def test_a_file_that_holds_another_count_than_the_result_says_fails(self):
        f = [frame(i) for i in range(9)]
        a, b = self.files(f[2:7], f)
        doc = {'frames_written': 6, 'capture': {'kernel_dropped': 0, 'accounting': 'exact', 'snaplen': 'full',
                                                'ended': 'duration'}}
        self.assertEqual(capdiff.window_row(a, b, '0 packets dropped by kernel\n', 0, doc, True)['verdict'], 'fail')

    def test_the_readers_refuse_a_file_that_is_cut_short(self):
        a, _ = self.files([frame(1), frame(2)], [])
        with open(a, 'rb') as f:
            data = f.read()
        for cut in (1, 5, 40):
            with self.assertRaises(ValueError):
                capdiff.read_pcapng(data[:-cut])
        whole = pcap.pcap_header() + pcap.pcap_record(1, 96, frame(1))
        self.assertEqual(len(capdiff.read_pcap(whole)[2]), 1)
        for cut in (1, 20, 100):
            with self.assertRaises(ValueError):
                capdiff.read_pcap(whole[:-cut])


if __name__ == '__main__':
    unittest.main()
