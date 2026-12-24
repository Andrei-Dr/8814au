# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Capture files of this SDK against tcpdump and tshark: the comparisons, in one place.

The tests import these functions, and a lab run calls this file as a program on the files a box produced, so
both judge with the same code. Three comparisons, each a row with a verdict pass, fail or void:

    D1  the same traffic through tcpdump and through the SDK at once: every frame the SDK wrote is in
        tcpdump's file, as one unbroken run in the same order, with equal bytes and equal lengths
    D2  every radiotap field of every record of the SDK's file as tshark reads it (tshark -T fields), against
        this SDK's reader: the 17 keys of the catalog's Rtap
    D3  the SDK's file read back by tcpdump -r, tshark -r and capinfos: no complaint, the same record count

A row is void, never passed or failed, when the comparison itself did not take place: a tool died or
complained about its own start, either side dropped frames, the counts were not exact. A void row is run again.

As a program:  python capdiff.py DIR [--inside]   one JSON line per row for every window in DIR. A window is
the set of files NAME.ours.pcapng or NAME.ours.pcap (the SDK's file), NAME.result.json (what monitor.capture
returned, bare or in its envelope), NAME.tcpdump.pcap, NAME.tcpdump.err and NAME.tcpdump.rc (tcpdump's file, its
stderr and its exit status). Exit 0: every row passed; 1: a row failed; 2: none failed, a row is void;
3: tcpdump, tshark or capinfos is missing here. --inside (a live radio): D1 is void unless tcpdump's file has
frames before and after the SDK's run, which is what shows the SDK's window lay inside tcpdump's.

The readers here are the tests' own (not rtl8814au.pcap): a second pair of eyes on what the SDK wrote.
"""
import glob
import json
import os
import re
import shutil
import struct
import subprocess
import sys

from rtl8814au import manifest, radiotap

TOOLS = ('tcpdump', 'tshark', 'capinfos')

# ---- reading capture files ----


def read_pcap(data):
    """(link type, snap length, [(ts_ns, length on the wire, stored bytes)]) of a pcap file's bytes."""
    magic = data[:4]
    for order in '<>':
        if struct.pack(order + 'I', 0xa1b23c4d) == magic:
            per = 1
            break
        if struct.pack(order + 'I', 0xa1b2c3d4) == magic:
            per = 1000
            break
    else:
        raise ValueError('not a pcap file: magic %s' % magic.hex())
    snaplen, linktype = struct.unpack_from(order + 'II', data, 16)
    out, at = [], 24
    while at < len(data):
        if at + 16 > len(data):
            raise ValueError('pcap: the file ends inside a record header at %d' % at)
        sec, frac, incl, orig = struct.unpack_from(order + 'IIII', data, at)
        if at + 16 + incl > len(data):
            raise ValueError('pcap: the file ends inside a record at %d' % at)
        out.append((sec * 10**9 + frac * per, orig, data[at + 16:at + 16 + incl]))
        at += 16 + incl
    return linktype, snaplen, out


def _options(body, order):
    out, at = {}, 0
    while at + 4 <= len(body):
        code, size = struct.unpack_from(order + 'HH', body, at)
        at += 4
        if code == 0:
            break
        out[code] = body[at:at + size]
        at += (size + 3) & ~3
    return out


def read_pcapng(data):
    """(link type, snap length, records, what the file says about itself) of a pcapng file's bytes: one
    section, one interface, enhanced packet blocks."""
    if data[:4] != b'\x0a\x0d\x0d\x0a':
        raise ValueError('not a pcapng file')
    order = '<' if data[8:12] == struct.pack('<I', 0x1a2b3c4d) else '>'
    about = {}
    linktype = snaplen = None
    resolution = 1000                       # nanoseconds per timestamp unit: microseconds unless if_tsresol says
    out, at = [], 0
    while at < len(data):
        if at + 12 > len(data):
            raise ValueError('pcapng: the file ends inside a block header at %d' % at)
        kind, total = struct.unpack_from(order + 'II', data, at)
        if total % 4 or total < 12 or at + total > len(data):
            raise ValueError('pcapng: block of %d bytes at %d in a file of %d' % (total, at, len(data)))
        if struct.unpack_from(order + 'I', data, at + total - 4)[0] != total:
            raise ValueError('pcapng: the two lengths of the block at %d differ' % at)
        body = data[at + 8:at + total - 4]
        if kind == 0x0a0d0d0a:
            about['userappl'] = _options(body[16:], order).get(4, b'').decode()
        elif kind == 1:
            if linktype is not None:
                raise ValueError('pcapng: a second interface block at %d' % at)
            linktype, _, snaplen = struct.unpack_from(order + 'HHI', body, 0)
            opts = _options(body[8:], order)
            about['if_name'] = opts.get(2, b'').decode()
            about['if_description'] = opts.get(3, b'').decode()
            if 9 in opts:
                resolution = 10 ** (9 - opts[9][0])
        elif kind == 6:
            ifid, hi, lo, cap, orig = struct.unpack_from(order + 'IIIII', body, 0)
            if ifid != 0 or 20 + cap > len(body):
                raise ValueError('pcapng: packet block at %d: interface %d, %d bytes in a body of %d'
                                 % (at, ifid, cap, len(body)))
            out.append(((hi << 32 | lo) * resolution, orig, body[20:20 + cap]))
        else:
            raise ValueError('pcapng: block type %#x at %d, which this SDK never writes' % (kind, at))
        at += total
    return linktype, snaplen, out, about


def read(path):
    """A capture file as {format, linktype, snaplen, records, about}."""
    with open(path, 'rb') as f:
        data = f.read()
    if data[:4] == b'\x0a\x0d\x0d\x0a':
        linktype, snaplen, records, about = read_pcapng(data)
        return {'format': 'pcapng', 'linktype': linktype, 'snaplen': snaplen, 'records': records, 'about': about}
    linktype, snaplen, records = read_pcap(data)
    return {'format': 'pcap', 'linktype': linktype, 'snaplen': snaplen, 'records': records, 'about': {}}


# ---- tools ----

def missing():
    return [name for name in TOOLS if shutil.which(name) is None]


def run(command):
    """(exit status, stdout, what the tool said on stderr). One stderr line is the tool's own and not about
    the file: tshark's and capinfos' remark that they run as root."""
    done = subprocess.run(command, capture_output=True, text=True, env=dict(os.environ, HOME=os.environ.get('TMPDIR', '/tmp')))
    said = [line for line in done.stderr.splitlines() if line.strip() and not line.startswith('Running as user "root"')]
    return done.returncode, done.stdout, said


def versions():
    out = {}
    for name in TOOLS:
        if shutil.which(name):
            rc, stdout, said = run([name, '--version'])
            text = (stdout or '\n'.join(said)).strip().splitlines()
            out[name] = ' | '.join(text[:2]) if name == 'tcpdump' else (text[0] if text else '?')
    return out


# ---- D2: the radiotap fields as tshark reads them ----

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
    # tshark reads the namespace headers (OUI, sub-namespace, length) and none of a block's bytes: vendor and
    # quality are compared as the list of namespace headers of a header, ours (as tshark_view makes it) against its
    'vendor': ('radiotap.vendor_oui', 'radiotap.vendor_subns', 'radiotap.vendor_data_len'),
    'quality': ('radiotap.vendor_oui', 'radiotap.vendor_subns', 'radiotap.vendor_data_len'),
}
FIELDS = sorted(set(name for names in TABLE.values() for name in names))

# Where the SDK says null and tshark prints something: each rule by name, counted per run.
RULES = ('band is null unless exactly one of the 2 GHz and 5 GHz flags is set',
         'modulation is null unless exactly one of CCK, OFDM and dynamic is set',
         'mcs is null when the header does not say the index is known',
         'vht is null when user 0 has no spatial streams',
         'a VHT bandwidth code with a sideband gives bw null')


def tshark_view(rtap):
    """The SDK's Rtap as far as tshark can say it: vendor holds the namespace headers of every block, the
    driver's own included, as sorted (OUI as a number, sub-namespace, length) triples, and quality is None."""
    blocks = [(int(b['oui'].replace(':', ''), 16), b['sub_namespace'], b['length']) for b in rtap['vendor'] or []]
    if rtap['quality'] is not None:
        facts = manifest.load().radiotap['rx']['vendor']
        blocks.append((int(facts['oui'].replace(':', ''), 16), facts['sub_namespace'], facts['len']))
    return dict(rtap, vendor=sorted(blocks) or None, quality=None)


def truth(text):
    return {'1': True, 'True': True, '0': False, 'False': False}[text]


def as_rtap(row, rules):
    """The catalog's Rtap as tshark's fields say it. row: field name -> its occurrences, as text."""
    def one(name):
        return row[name][0] if row[name] else None

    def flag(name):
        return truth(one(name))
    every_word = [int(word, 16) for word in row['radiotap.present.word']]
    words, vendors = [], False              # the radiotap namespace's words: a vendor's words are no chains
    for word in every_word:
        if not vendors:
            words.append(word)
        vendors = bool(word & 1 << 30) or (vendors and not word & 1 << 29)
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
        # the Rate field only: tshark also prints a data rate it works out from a known MCS index, bandwidth and
        # guard interval, which is not a field of the header
        'rate_kbps': (None if not words[0] & 1 << 2 or one('radiotap.datarate') is None
                      else int(round(float(one('radiotap.datarate')) * 1000))),
        'signal_dbm': signals[0] if has_signal else None,
        'antenna': antennas[0] if has_antenna else None,
        'chains': None,
        'ampdu_ref': None if one('radiotap.ampdu.reference') is None else int(one('radiotap.ampdu.reference'), 0),
        'rx_flags': int(one('radiotap.rxflags'), 16),
        'vendor': sorted((int(o, 0), int(s, 0), int(n, 0)) for o, s, n in zip(
            row['radiotap.vendor_oui'], row['radiotap.vendor_subns'], row['radiotap.vendor_data_len'])) or None,
        'quality': None,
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


def tshark_rows(path):
    """(exit status, what tshark said, one dict per record: field name -> its occurrences as text)."""
    command = ['tshark', '-r', path, '-T', 'fields', '-E', 'occurrence=a', '-E', 'aggregator=,', '-E', 'separator=/t']
    for name in FIELDS:
        command += ['-e', name]
    rc, stdout, said = run(command)
    rows = []
    for line in stdout.split('\n')[:-1]:
        cells = line.split('\t')
        if len(cells) != len(FIELDS):
            said.append('a line of %d cells, %d fields were asked for' % (len(cells), len(FIELDS)))
            break
        rows.append(dict((name, cell.split(',') if cell else []) for name, cell in zip(FIELDS, cells)))
    return rc, said, rows


def fields_row(path):
    """D2 for one of the SDK's files (frames stored whole)."""
    rc, said, rows = tshark_rows(path)
    records = read(path)['records']
    row = {'row': 'D2', 'file': os.path.basename(path), 'records': len(records), 'tshark_rc': rc, 'said': said[:3]}
    if rc != 0 or said or len(rows) != len(records):
        return dict(row, verdict='fail', reason='tshark did not read the file as it is: rc %d, %d rows for %d '
                    'records, %d lines on stderr' % (rc, len(rows), len(records), len(said)))
    rules = dict.fromkeys(RULES, 0)
    differ, undecodable = [], 0
    for (_, _, data), theirs in zip(records, rows):
        try:
            ours = tshark_view(radiotap.parse_rx(data).to_dict())
        except radiotap.RadiotapError:
            undecodable += 1                # not a header this SDK follows: nothing of ours to compare
            continue
        seen = as_rtap(theirs, rules)
        if ours != seen:
            differ.append({'header': data[:ours['it_len']].hex(),
                           'keys': dict((k, [ours[k], seen[k]]) for k in ours if ours[k] != seen[k])})
    row.update(differ=len(differ), first=differ[:1], undecodable=undecodable,
               layouts=len(set(data[:8] for _, _, data in records)),
               null_by_rule=dict((rule, n) for rule, n in rules.items() if n))
    return dict(row, verdict='fail' if differ else 'pass')


# ---- D3: read back without a complaint ----

def readback_rows(path, frames):
    out = []
    for tool, command, count in (
            ('tcpdump', ['tcpdump', '-r', path, '-n', '-tt'], lambda text: len(text.splitlines())),
            ('tshark', ['tshark', '-r', path, '-T', 'fields', '-e', 'frame.number'], lambda text: len(text.splitlines())),
            ('capinfos', ['capinfos', '-c', '-M', path],
             lambda text: int((re.search(r'Number of packets:\s*(\d+)', text) or [0, -1])[1]))):
        rc, stdout, said = run(command)
        if tool == 'tcpdump':               # its one line of its own: which file it reads ("reading from file
            # NAME, link-type ..."; Apple's build: "reading from PCAP-NG file NAME")
            said = [line for line in said if not line.startswith('reading from ')]
        got = count(stdout) if rc == 0 else None
        ok = rc == 0 and not said and got == frames
        out.append({'row': 'D3', 'file': os.path.basename(path), 'tool': tool, 'rc': rc, 'said': said[:3],
                    'records': got, 'frames_written': frames, 'verdict': 'pass' if ok else 'fail'})
    return out


# ---- D1: the same traffic through tcpdump ----

def find_run(ours, theirs):
    """Where in theirs the whole of ours lies as one unbroken run, or None. Elements are compared whole; a
    frame that occurs often (an ACK) gives several places to try."""
    if not ours:
        return 0
    first, n = ours[0], len(ours)
    for at in range(len(theirs) - n + 1):
        if theirs[at] == first and theirs[at:at + n] == ours:
            return at
    return None


def window_row(ours_path, tcpdump_path, tcpdump_said, tcpdump_rc, result, inside):
    """D1 for one window. result: what monitor.capture returned (the CaptureFile document)."""
    report = result['capture']
    row = {'row': 'D1', 'file': os.path.basename(ours_path), 'tcpdump_rc': tcpdump_rc,
           'kernel_dropped': report['kernel_dropped'], 'accounting': report['accounting'],
           'snaplen': report['snaplen'], 'ended': report['ended']}
    dropped = re.search(r'(?m)^(\d+) packets dropped by kernel', tcpdump_said)
    void = None
    if tcpdump_rc != 0:
        void = 'tcpdump ended with status %d' % tcpdump_rc
    elif dropped is None:
        void = 'tcpdump did not say how many packets its kernel buffer dropped'
    elif int(dropped.group(1)) != 0:
        void = 'tcpdump dropped %s packets' % dropped.group(1)
    elif report['kernel_dropped'] != 0:
        void = 'the capture dropped %d frames' % report['kernel_dropped']
    elif report['accounting'] != 'exact':
        void = 'the capture does not call its counts exact'
    if void:
        return dict(row, verdict='void', reason=void)
    ours = [(orig, data) for _, orig, data in read(ours_path)['records']]
    theirs_all = read(tcpdump_path)['records']
    theirs = [(orig, data) for _, orig, data in theirs_all]
    row.update(frames=len(ours), bytes=sum(len(data) for _, data in ours), tcpdump_frames=len(theirs))
    if len(ours) != result['frames_written']:
        return dict(row, verdict='fail', reason='the file holds %d records, the result says %d frames'
                    % (len(ours), result['frames_written']))
    at = find_run(ours, theirs)
    if at is None:
        return dict(row, verdict='fail', reason='the capture\'s frames are not one unbroken run of tcpdump\'s')
    if inside and ours and (at == 0 or at + len(ours) == len(theirs)):
        return dict(row, verdict='void', reason='the capture\'s run touches an end of tcpdump\'s file: its window '
                    'is not shown to lie inside tcpdump\'s')
    stamps = [t for t, _, _ in read(ours_path)['records']]
    if stamps:
        row['worst_timestamp_difference_ns'] = max(abs(a - b[0]) for a, b in zip(stamps, theirs_all[at:]))
    return dict(row, verdict='pass', run_starts_at=at)


# ---- as a program ----

def rows_of(directory, inside):
    for result_path in sorted(glob.glob(os.path.join(directory, '*.result.json'))):
        name = result_path[:-len('.result.json')]
        with open(result_path) as f:
            result = json.load(f)
        if 'ok' in result:                  # the op's envelope
            if not result['ok']:
                yield {'row': 'D1', 'window': os.path.basename(name), 'verdict': 'void',
                       'reason': 'monitor.capture failed: %s' % result['error'].get('message')}
                continue
            result = result['result']
        ours = [p for p in (name + '.ours.pcapng', name + '.ours.pcap') if os.path.exists(p)]
        if len(ours) != 1:
            yield {'row': 'D1', 'window': os.path.basename(name), 'verdict': 'void', 'reason': 'no file of ours'}
            continue
        if os.path.exists(name + '.tcpdump.pcap'):
            with open(name + '.tcpdump.err') as f:
                said = f.read()
            with open(name + '.tcpdump.rc') as f:
                rc = int(f.read().split()[0])
            yield dict(window_row(ours[0], name + '.tcpdump.pcap', said, rc, result, inside),
                       window=os.path.basename(name))
        if result['capture']['snaplen'] == 'full':
            yield dict(fields_row(ours[0]), window=os.path.basename(name))
        for row in readback_rows(ours[0], result['frames_written']):
            yield dict(row, window=os.path.basename(name))


def main(argv):
    if len(argv) < 2 or argv[1].startswith('-'):
        sys.stderr.write(__doc__)
        return 64
    absent = missing()
    if absent:
        sys.stderr.write('capdiff: not installed here: %s\n' % ', '.join(absent))
        return 3
    tools = versions()
    worst = 0
    for row in rows_of(argv[1], '--inside' in argv[2:]):
        print(json.dumps(dict(row, tools=tools), sort_keys=True))
        worst = max(worst, {'pass': 0, 'void': 2, 'fail': 1}[row['verdict']] if row['verdict'] != 'fail' else 3)
    return {0: 0, 2: 2, 3: 1}[worst]


if __name__ == '__main__':
    sys.exit(main(sys.argv))
