# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The radiotap reader against tshark, on every header the driver's builder can emit.

A second, unrelated dissector reads the same bytes: the builder's headers are written to a capture file, tshark
prints its radiotap fields for each record, and every key of the catalog's Rtap must agree. One table says
which tshark fields a key is compared with; a key without a row fails. Where this SDK deliberately says less
than tshark (a value it reports as null), the rule is named in RULES and counted, never tolerated silently.
The table and its reading are capture/capdiff.py's, which a lab run uses on captures from a radio.

Runs where tshark is installed; RTL8814AU_REQUIRE_TSHARK=1 makes its absence a failure.
"""
import collections
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
import zlib

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), 'capture'))     # capdiff is one down

import rtap_oracle  # noqa: E402
from capdiff import FIELDS, RULES, TABLE, as_rtap, tshark_view  # noqa: E402
from rtap_vendor_vectors import OURS, OURS_WITH_CHAINS, STRANGER_WITH_FIELDS, STRANGER_WITHOUT_WORD  # noqa: E402
from rtl8814au import radiotap  # noqa: E402

ACK = bytes.fromhex('d4000000' '020000000001')


def write_pcap(path, headers):
    """A nanosecond pcap of link type 127 (radiotap): each header in front of an ACK, with its FCS when the
    header says the FCS is included."""
    with open(path, 'wb') as f:
        f.write(struct.pack('<IHHiIII', 0xa1b23c4d, 2, 4, 0, 0, 262144, 127))
        for i, header in enumerate(headers):
            body = ACK + (struct.pack('<I', zlib.crc32(ACK)) if header[8 + 4 * _extra_words(header)] & 0x10 else b'')
            f.write(struct.pack('<IIII', 1765238400 + i // 1000000, i % 1000000 * 1000, len(header) + len(body),
                                len(header) + len(body)) + header + body)


def _extra_words(header):
    n = 0
    while struct.unpack_from('<I', header, 4 + 4 * n)[0] & 1 << 31:
        n += 1
    return n


class AgainstTshark(unittest.TestCase):
    def test_the_table_covers_the_catalogs_keys(self):
        self.assertEqual(sorted(TABLE), sorted(radiotap.KEYS))

    def test_every_header_of_the_builder(self):
        tshark = shutil.which('tshark')
        if tshark is None:
            if os.environ.get('RTL8814AU_REQUIRE_TSHARK') == '1':
                self.fail('tshark is not installed, and RTL8814AU_REQUIRE_TSHARK=1 forbids skipping')
            self.skipTest('tshark is not installed')
        builder = [header for header, _ in rtap_oracle.vectors()]
        # and the headers with a vendor namespace: tshark reads their namespace headers and every standard field
        headers = builder + [OURS, OURS_WITH_CHAINS, STRANGER_WITH_FIELDS, STRANGER_WITHOUT_WORD]
        version = subprocess.run([tshark, '--version'], capture_output=True, text=True)
        self.assertEqual(version.returncode, 0, version.stderr)
        known = subprocess.run([tshark, '-G', 'fields'], capture_output=True, text=True)
        self.assertEqual(known.returncode, 0, known.stderr)
        names = set(line.split('\t')[2] for line in known.stdout.splitlines() if line.startswith('F\t'))
        self.assertEqual([name for name in FIELDS if name not in names], [], 'fields this tshark does not have')
        tmp = tempfile.mkdtemp(prefix='rtap-tshark-')
        self.addCleanup(shutil.rmtree, tmp)
        write_pcap(tmp + '/builder.pcap', headers)
        command = [tshark, '-r', tmp + '/builder.pcap', '-T', 'fields', '-E', 'occurrence=a', '-E', 'aggregator=,',
                   '-E', 'separator=/t']
        for name in FIELDS:
            command += ['-e', name]
        run = subprocess.run(command, capture_output=True, text=True, env=dict(os.environ, HOME=tmp))
        self.assertEqual(run.returncode, 0, run.stderr[-2000:])
        # one line is tshark's own and not about the file: its warning when it is run as root (a gate container)
        said = [line for line in run.stderr.splitlines() if line.strip() and not line.startswith('Running as user "root"')]
        self.assertEqual(said, [], 'tshark read the file with a complaint')
        rows = run.stdout.split('\n')[:-1]
        self.assertEqual(len(rows), len(headers))
        rules = collections.Counter(dict.fromkeys(RULES, 0))
        differ = []
        for header, line in zip(headers, rows):
            cells = line.split('\t')
            self.assertEqual(len(cells), len(FIELDS), line)
            row = dict((name, cell.split(',') if cell else []) for name, cell in zip(FIELDS, cells))
            ours, theirs = tshark_view(radiotap.parse_rx(header).to_dict()), as_rtap(row, rules)
            if ours != theirs:
                differ.append((header.hex(), dict((k, (ours[k], theirs[k])) for k in ours if ours[k] != theirs[k])))
        print('tshark differential: %s | %d headers, %d layouts, %d differ | null-by-rule: %s'
              % (version.stdout.splitlines()[0], len(headers), len(set(h[:8] for h in headers)), len(differ),
                 ', '.join('%d %s' % (n, rule) for rule, n in sorted(rules.items()) if n) or 'none'))
        self.assertEqual(differ[:5], [])
        self.assertEqual(len(set(h[:8] for h in builder)), rtap_oracle.LAYOUTS)


if __name__ == '__main__':
    unittest.main()
