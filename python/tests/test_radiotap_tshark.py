# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The radiotap reader against tshark, on every header the driver's builder can emit.

A second, unrelated dissector reads the same bytes: the builder's headers are written to a capture file, tshark
prints its radiotap fields for each record, and every key of the catalog's Rtap must agree. One table says
which tshark fields a key is compared with; a key without a row fails. Where this SDK deliberately says less
than tshark (a value it reports as null), the rule is named in RULES and counted, never tolerated silently.

Runs where tshark is installed; RTL8814AU_REQUIRE_TSHARK=1 makes its absence a failure.
"""
import collections
import os
import shutil
import struct
import subprocess
import tempfile
import unittest
import zlib

import rtap_oracle
from rtl8814au import radiotap

ACK = bytes.fromhex('d4000000' '020000000001')

# catalog key -> the tshark fields it is compared with
TABLE = {
    'it_len': ('radiotap.length',),
    'flags': ('radiotap.flags',),
    'fcs_included': ('radiotap.flags.fcs',),
    'fcs_ok': ('radiotap.flags.badfcs',),
    'wep': ('radiotap.flags.wep',),
    'frag': ('radiotap.flags.frag',),
    'freq': ('radiotap.channel.freq',),
    'band': ('radiotap.channel.flags.2ghz', 'radiotap.channel.flags.5ghz'),
    'modulation': ('radiotap.channel.flags.cck', 'radiotap.channel.flags.ofdm', 'radiotap.channel.flags.dynamic'),
    'rate_kbps': ('radiotap.datarate',),
    # tshark prints an MCS or VHT value only when the header's "known" bits say it is there, so whether a value
    # is known is tshark's reading too (its own print of the VHT known word is byte-swapped in 4.0, and unused)
    'mcs': ('radiotap.mcs.index', 'radiotap.mcs.bw', 'radiotap.mcs.gi'),
    'vht': ('radiotap.vht.mcs.0', 'radiotap.vht.nss.0', 'radiotap.vht.bw', 'radiotap.vht.gi'),
    'signal_dbm': ('radiotap.present.word', 'radiotap.dbm_antsignal'),
    'antenna': ('radiotap.present.word', 'radiotap.antenna'),
    'chains': ('radiotap.present.word', 'radiotap.dbm_antsignal', 'radiotap.antenna'),
    'ampdu_ref': ('radiotap.ampdu.reference',),
    'rx_flags': ('radiotap.rxflags',),
}
FIELDS = sorted(set(name for names in TABLE.values() for name in names))

# Where the SDK says null and tshark prints something: each rule by name, counted per run.
RULES = ('band is null unless exactly one of the 2 GHz and 5 GHz flags is set',
         'modulation is null unless exactly one of CCK, OFDM and dynamic is set',
         'mcs is null when the header does not say the index is known',
         'vht is null when user 0 has no spatial streams',
         'a VHT bandwidth code with a sideband gives bw null')


def truth(text):
    return {'1': True, 'True': True, '0': False, 'False': False}[text]


def as_rtap(row, rules):
    """The catalog's Rtap as tshark's fields say it. row: field name -> its occurrences, as text."""
    def one(name):
        return row[name][0] if row[name] else None

    def flag(name):
        return truth(one(name))
    words = [int(word, 16) for word in row['radiotap.present.word']]
    signals = [int(x) for x in row['radiotap.dbm_antsignal']]
    antennas = [int(x) for x in row['radiotap.antenna']]
    has_signal, has_antenna = bool(words[0] & 1 << 5), bool(words[0] & 1 << 11)
    chain_signals, chain_antennas = signals[int(has_signal):], antennas[int(has_antenna):]
    out = {
        'it_len': int(one('radiotap.length')),
        'flags': int(one('radiotap.flags'), 16),
        'fcs_included': flag('radiotap.flags.fcs'),
        'fcs_ok': not flag('radiotap.flags.badfcs'),
        'wep': flag('radiotap.flags.wep'),
        'frag': flag('radiotap.flags.frag'),
        'freq': int(one('radiotap.channel.freq')),
        'rate_kbps': None if one('radiotap.datarate') is None else int(round(float(one('radiotap.datarate')) * 1000)),
        'signal_dbm': signals[0] if has_signal else None,
        'antenna': antennas[0] if has_antenna else None,
        'chains': None,
        'ampdu_ref': None if one('radiotap.ampdu.reference') is None else int(one('radiotap.ampdu.reference'), 0),
        'rx_flags': int(one('radiotap.rxflags'), 16),
        'mcs': None,
        'vht': None,
    }
    bands = [name for name, field in (('2ghz', 'radiotap.channel.flags.2ghz'), ('5ghz', 'radiotap.channel.flags.5ghz'))
             if flag(field)]
    out['band'] = bands[0] if len(bands) == 1 else None
    rules[RULES[0]] += len(bands) != 1
    kinds = [name for name, field in (('cck', 'radiotap.channel.flags.cck'), ('ofdm', 'radiotap.channel.flags.ofdm'),
                                      ('dyn', 'radiotap.channel.flags.dynamic')) if flag(field)]
    out['modulation'] = kinds[0] if len(kinds) == 1 else None
    rules[RULES[1]] += len(kinds) != 1
    if len(words) > 1:
        assert len(chain_signals) == len(chain_antennas) == len(words) - 1, (words, signals, antennas)
        out['chains'] = [{'antenna': a, 'signal_dbm': s} for a, s in zip(chain_antennas, chain_signals)]
    index, bw, gi = one('radiotap.mcs.index'), one('radiotap.mcs.bw'), one('radiotap.mcs.gi')
    if index is not None:
        out['mcs'] = {'index': int(index), 'bw': None if bw is None else (20, 40, 20, 20)[int(bw)],
                      'sgi': None if gi is None else bool(int(gi))}
    elif bw is not None or gi is not None:
        rules[RULES[2]] += 1
    mcs, nss, bw, gi = (one('radiotap.vht.mcs.0'), one('radiotap.vht.nss.0'), one('radiotap.vht.bw'),
                        one('radiotap.vht.gi'))
    if nss is not None:
        width = None if bw is None else {0: 20, 1: 40, 4: 80, 11: 160}.get(int(bw))
        rules[RULES[4]] += bw is not None and width is None
        out['vht'] = {'mcs': int(mcs), 'nss': int(nss), 'bw': width, 'sgi': None if gi is None else bool(int(gi))}
    elif bw is not None or gi is not None:
        rules[RULES[3]] += 1
    return out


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
        headers = [header for header, _ in rtap_oracle.vectors()]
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
            ours, theirs = radiotap.parse_rx(header).to_dict(), as_rtap(row, rules)
            if ours != theirs:
                differ.append((header.hex(), dict((k, (ours[k], theirs[k])) for k in ours if ours[k] != theirs[k])))
        print('tshark differential: %s | %d headers, %d layouts, %d differ | null-by-rule: %s'
              % (version.stdout.splitlines()[0], len(headers), len(set(h[:8] for h in headers)), len(differ),
                 ', '.join('%d %s' % (n, rule) for rule, n in sorted(rules.items()) if n) or 'none'))
        self.assertEqual(differ[:5], [])
        self.assertEqual(len(set(h[:8] for h in headers)), rtap_oracle.LAYOUTS)


if __name__ == '__main__':
    unittest.main()
