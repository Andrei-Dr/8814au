# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""monitor.capture: a bounded capture writes a new pcap or pcapng file whose records, read back here by a
reader that shares nothing with the SDK's writer, are the frames and bytes the result reports, with the
radiotap link type, nanosecond time, the snaplen asked for, headers the SDK's radiotap rule reads whole, and
(pcapng) the SDK's and the module's identity; the bounds end it as asked; unbounded, overwriting, relative or
wrong-state requests are refused with no file left.

(The lab wrapper reads the same files with tshark and tcpdump; the shipped runner calls no binary.)"""
import os
import shutil
import struct
import tempfile
import zlib

from ...manifest import load
from ...radiotap import parse_rx
from ..check import Fail
from ._setup import listen_freq, monitor, station

OP = 'monitor.capture'
LINKTYPE_RADIOTAP = 127
BOUND = {'duration_ms': 2000}
# pcapng option codes (pcapng specification, IETF draft-ietf-opsawg-pcapng): SHB shb_userappl, IDB if_description,
# IDB if_tsresol
SHB_USERAPPL, IF_DESCRIPTION, IF_TSRESOL = 4, 3, 9
# a snaplen that cuts every frame with a body (SDK policy: any byte count of at least one)
CUT_AT = 64


def read_pcap(data):
    """{link, nano, records: [(incl_len, orig_len, bytes)]} of a classic pcap file, either byte order, micro or
    nanosecond time."""
    magic = data[:4]
    order, nano = {b'\xd4\xc3\xb2\xa1': ('<', False), b'\x4d\x3c\xb2\xa1': ('<', True),
                   b'\xa1\xb2\xc3\xd4': ('>', False), b'\xa1\xb2\x3c\x4d': ('>', True)}.get(magic, (None, None))
    if order is None or len(data) < 24:
        raise ValueError('not a pcap file (magic %s)' % magic.hex())
    link = struct.unpack_from(order + 'I', data, 20)[0]
    off, records = 24, []
    while off < len(data):
        if off + 16 > len(data):
            raise ValueError('a record header cut at %d' % off)
        incl, orig = struct.unpack_from(order + 'II', data, off + 8)
        if off + 16 + incl > len(data):
            raise ValueError('a record of %d bytes cut at %d' % (incl, off))
        records.append((incl, orig, data[off + 16:off + 16 + incl]))
        off += 16 + incl
    return {'link': link, 'nano': nano, 'records': records}


def _options(data, off, end, order):
    """{code: [value bytes]} of a pcapng option list from OFF to END."""
    out = {}
    while off + 4 <= end:
        code, n = struct.unpack_from(order + 'HH', data, off)
        if code == 0:
            break
        out.setdefault(code, []).append(data[off + 4:off + 4 + n])
        off += 4 + n + (-n % 4)
    return out


def read_pcapng(data):
    """{links, tsresol, descriptions (one per interface block), userappl, records: [(incl_len, orig_len, bytes)]}
    of a pcapng file."""
    if data[:4] != b'\x0a\x0d\x0d\x0a' or len(data) < 12:
        raise ValueError('not a pcapng file (first block %s)' % data[:4].hex())
    order = {b'\x4d\x3c\x2b\x1a': '<', b'\x1a\x2b\x3c\x4d': '>'}.get(data[8:12])
    if order is None:
        raise ValueError('no byte-order magic in the section header')
    off, out = 0, {'links': [], 'tsresol': [], 'descriptions': [], 'userappl': None, 'records': []}
    while off < len(data):
        if off + 12 > len(data):
            raise ValueError('a block header cut at %d' % off)
        typ, n = struct.unpack_from(order + 'II', data, off)
        if n < 12 or n % 4 or off + n > len(data) or struct.unpack_from(order + 'I', data, off + n - 4)[0] != n:
            raise ValueError('block %#x at %d: length %d does not hold' % (typ, off, n))
        if typ == 0x0a0d0d0a:
            opts = _options(data, off + 24, off + n - 4, order)
            out['userappl'] = opts[SHB_USERAPPL][0].decode('utf-8', 'replace') if SHB_USERAPPL in opts else None
        elif typ == 1:
            out['links'].append(struct.unpack_from(order + 'H', data, off + 8)[0])
            opts = _options(data, off + 16, off + n - 4, order)
            out['tsresol'].append(opts[IF_TSRESOL][0][0] if IF_TSRESOL in opts else None)
            out['descriptions'].append(opts[IF_DESCRIPTION][0].decode('utf-8', 'replace')
                                       if IF_DESCRIPTION in opts else None)
        elif typ == 6:
            incl, orig = struct.unpack_from(order + 'II', data, off + 20)
            out['records'].append((incl, orig, data[off + 28:off + 28 + incl]))
        off += n
    return out


def _scratch(ctx):
    d = tempfile.mkdtemp(prefix='rtl8814au-conf-')
    ctx.defer(lambda: shutil.rmtree(d))
    return d


def _read(fmt, data):
    return (read_pcap if fmt == 'pcap' else read_pcapng)(data)


def _accounted(ctx, r, f):
    """frames_written == capture.frames_returned == the records in the file, and the report adds up."""
    c, n = r['capture'], len(f['records'])
    ctx.expect(r['frames_written'] == c['frames_returned'] == n, 'frames_written %d, capture.frames_returned %d, '
               '%d records in the file' % (r['frames_written'], c['frames_returned'], n))
    ctx.expect(c['accounting'] == 'exact', 'accounting %s' % c['accounting'])
    ctx.expect(c['kernel_stored'] == c['frames_returned'] + c['frames_unread'],
               'kernel_stored %d != frames_returned %d + frames_unread %d'
               % (c['kernel_stored'], c['frames_returned'], c['frames_unread']))


def _snaplen(ctx, r, f, n=None):
    """Without snaplen every record is whole (capture.snaplen full, cut 0); with snaplen N every record is cut to
    min(orig_len, N), capture.snaplen is N and cut counts the records that lost bytes."""
    c, recs = r['capture'], f['records']
    if n is None:
        short = [i for i, (incl, orig, _) in enumerate(recs) if incl != orig]
        ctx.expect(not short and c['snaplen'] == 'full' and c['cut'] == 0, 'no snaplen asked: %d records cut '
                   '(first %s), capture.snaplen %r, cut %d' % (len(short), short[:1], c['snaplen'], c['cut']))
        return
    wrong = [i for i, (incl, orig, _) in enumerate(recs) if incl != min(orig, n)]
    ctx.expect(not wrong, 'snaplen %d: %d records not cut to min(orig_len, %d) (first #%s)'
               % (n, len(wrong), n, wrong[:1]))
    cut = sum(1 for incl, orig, _ in recs if incl < orig)
    ctx.expect(c['snaplen'] == n and c['cut'] == cut, 'snaplen %d: capture.snaplen %r, cut %d, %d records cut'
               % (n, c['snaplen'], c['cut'], cut))


def _content(ctx, r, f):
    """Every whole record's radiotap header reads with the SDK's rule and nothing in it is stepped over; where it
    says the FCS is included, the CRC-32 of the frame agrees with fcs_ok; malformed is 0."""
    for i, (incl, orig, data) in enumerate(f['records']):
        try:
            rt = parse_rx(data)
        except Exception as e:  # noqa: BLE001 - any refusal of the rule fails the record, named
            raise Fail('record #%d: radiotap does not read: %s' % (i, e))
        ctx.expect(not rt.undecoded, 'record #%d: fields stepped over %s' % (i, list(rt.undecoded)))
        if rt.get('fcs_included') and incl == orig:
            dot11 = data[rt.it_len:]
            good = len(dot11) >= 4 and zlib.crc32(dot11[:-4]) == int.from_bytes(dot11[-4:], 'little')
            ctx.expect(rt.get('fcs_ok') is good, 'record #%d: CRC-32 says %s, fcs_ok %r' % (i, good, rt.get('fcs_ok')))
    ctx.expect(r['capture']['malformed'] == 0, 'malformed %d on real frames' % r['capture']['malformed'])


def _capture(ctx, fmt, **extra):
    """(envelope, result, file read back, path) of one capture on the monitor's channel."""
    orig = monitor(ctx)
    ctx.only_when(ctx.cap_net_raw, 'needs CAP_NET_RAW')
    ctx.ok('iface.set_channel', {'ifname': ctx.ifname, 'freq': listen_freq(ctx, orig), 'width': 20})
    path = os.path.join(_scratch(ctx), 'cap.' + fmt)
    env = ctx.ok(OP, dict(BOUND, ifname=ctx.ifname, path=path, format=fmt, **extra))
    r = env['result']
    ctx.expect((r['path'], r['format']) == (path, fmt), 'path %r format %r' % (r['path'], r['format']))
    with open(path, 'rb') as fh:
        data = fh.read()
    ctx.expect(len(data) == r['bytes_written'], 'the file has %d bytes, bytes_written %d' % (len(data),
                                                                                          r['bytes_written']))
    f = _read(fmt, data)
    _accounted(ctx, r, f)
    return env, r, f, path


def _heard(ctx, f, bound):
    ctx.require(f['records'], 'no frames heard in %s: a silent channel proves nothing' % bound)


def _again_refused(ctx, path, fmt):
    """A second capture to the same path is refused and the file stays as it was."""
    with open(path, 'rb') as fh:
        before = fh.read()
    ctx.error(OP, dict(BOUND, ifname=ctx.ifname, path=path, format=fmt), 'invalid_argument')
    with open(path, 'rb') as fh:
        ctx.expect(fh.read() == before, 'a refused second capture changed %s' % path)


def case_pcap_file_reads_back(ctx):
    _, r, f, path = _capture(ctx, 'pcap')
    ctx.expect(f['link'] == LINKTYPE_RADIOTAP, 'link type %d' % f['link'])
    ctx.expect(f['nano'], 'microsecond pcap magic: the time is written in nanoseconds')
    _heard(ctx, f, '%d ms' % BOUND['duration_ms'])
    _snaplen(ctx, r, f)
    _content(ctx, r, f)
    _again_refused(ctx, path, 'pcap')


def case_pcapng_file_reads_back(ctx):
    env, r, f, path = _capture(ctx, 'pcapng')
    ctx.expect(f['links'] == [LINKTYPE_RADIOTAP], 'interface link types %s' % f['links'])
    ctx.expect(f['tsresol'] == [9], 'if_tsresol %s: the time is written in nanoseconds (9)' % f['tsresol'])
    _heard(ctx, f, '%d ms' % BOUND['duration_ms'])
    _snaplen(ctx, r, f)
    _content(ctx, r, f)
    _again_refused(ctx, path, 'pcapng')


def case_pcapng_names_the_sdk_and_the_module(ctx):
    """The section header's shb_userappl starts "rtl8814au <SDK version> " (the package names itself as the
    writing application; that version is the package's own, not the envelope's API id), and the interface
    block's if_description carries the rtw_api and srcversion driver.identity reports."""
    from ... import __version__ as sdk
    env, r, f, _ = _capture(ctx, 'pcapng')
    ctx.expect(sdk and (f['userappl'] or '').startswith('rtl8814au %s ' % sdk), 'shb_userappl %r, SDK %r'
               % (f['userappl'], sdk))
    mod = ctx.result('driver.identity')['module']
    desc = (f['descriptions'] or [None])[0] or ''
    for k in ('rtw_api', 'srcversion'):
        ctx.expect(mod.get(k) is None or mod[k] in desc, 'if_description %r lacks the %s %r' % (desc, k, mod.get(k)))


def case_snaplen_cuts_every_record(ctx):
    _, r, f, _ = _capture(ctx, 'pcap', snaplen=CUT_AT)
    _heard(ctx, f, '%d ms' % BOUND['duration_ms'])
    _snaplen(ctx, r, f, CUT_AT)


def case_max_frames_is_exact(ctx):
    _, r, f, _ = _capture(ctx, 'pcap', max_frames=5, duration_ms=10000)
    ctx.expect(len(f['records']) <= 5, '%d records, max 5' % len(f['records']))
    ctx.require(r['frames_written'] == 5, 'fewer than 5 frames heard in 10 s')
    ctx.expect(r['capture']['ended'] == 'max_frames', 'ended %r with 5 frames written' % r['capture']['ended'])


def case_max_bytes_bounds_the_file(ctx):
    """The smallest max_bytes the catalog allows: the file never grows past it, and it is what ended the capture
    (unless the channel stayed too quiet to fill it in 10 s: then nothing is proven)."""
    least = [p for p in load().methods[OP]['params'] if p['name'] == 'max_bytes'][0]['schema']['minimum']
    _, r, f, _ = _capture(ctx, 'pcap', max_bytes=least, duration_ms=10000)
    ctx.expect(r['bytes_written'] <= least, 'bytes_written %d past max_bytes %d' % (r['bytes_written'], least))
    ctx.require(r['capture']['ended'] == 'max_bytes', 'ended %r: %d bytes in 10 s did not reach %d'
                % (r['capture']['ended'], r['bytes_written'], least))


def case_duration_ends_within_one_retire(ctx):
    """duration_ms ends the capture, and its own duration_ms lies between the bound and one ring retire time
    past it (the ring hands over a block that is not full only when it retires)."""
    _, r, f, _ = _capture(ctx, 'pcap', duration_ms=1000)
    c = r['capture']
    ctx.expect(c['ended'] == 'duration', 'ended %r' % c['ended'])
    late = c['ring']['retire_ms']
    ctx.expect(1000 <= c['duration_ms'] <= 1000 + late, 'duration_ms %d for a 1000 ms bound (retire %d ms)'
               % (c['duration_ms'], late))


def case_without_a_bound_is_refused(ctx):
    path = os.path.join(_scratch(ctx), 'cap.pcapng')
    ctx.error(OP, {'ifname': ctx.need_iface(), 'path': path}, 'invalid_argument')
    ctx.expect(not os.path.exists(path), 'a refused call left %s' % path)


def case_an_existing_file_is_never_overwritten(ctx):
    ctx.only_when(ctx.cap_net_raw, 'needs CAP_NET_RAW')
    path = os.path.join(_scratch(ctx), 'keep.pcapng')
    with open(path, 'wb') as f:
        f.write(b'mine')
    ctx.error(OP, dict(BOUND, ifname=ctx.need_iface(), path=path), 'invalid_argument')
    with open(path, 'rb') as f:
        ctx.expect(f.read() == b'mine', '%s was changed' % path)


def case_a_relative_path_is_refused(ctx):
    ctx.error(OP, dict(BOUND, ifname=ctx.need_iface(), path='cap.pcapng'), 'invalid_argument')


def case_not_monitor_is_refused(ctx):
    ctx.only_when(ctx.cap_net_raw, 'needs CAP_NET_RAW')
    station(ctx)
    path = os.path.join(_scratch(ctx), 'cap.pcapng')
    ctx.error(OP, dict(BOUND, ifname=ctx.ifname, path=path), 'wrong_state')
    ctx.expect(not os.path.exists(path), 'a refused call left %s' % path)


def case_unprivileged_is_refused(ctx):
    ctx.only_when(not ctx.cap_net_raw, 'runs without CAP_NET_RAW only')
    path = os.path.join(_scratch(ctx), 'cap.pcapng')
    ctx.error(OP, dict(BOUND, ifname=ctx.need_iface(), path=path), 'permission')
