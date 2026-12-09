# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""monitor.capture: a bounded capture writes a new pcap or pcapng file whose records, read back here by a
reader that shares nothing with the SDK's writer, are the frames and bytes the result reports, with the
radiotap link type; unbounded, overwriting, relative or wrong-state requests are refused with no file left.

(The lab wrapper reads the same files with tshark and tcpdump; the shipped runner calls no binary.)"""
import os
import shutil
import struct
import tempfile

from ._setup import listen_freq, monitor, station

OP = 'monitor.capture'
LINKTYPE_RADIOTAP = 127
BOUND = {'duration_ms': 2000}


def read_pcap(data):
    """(link type, [record lengths]) of a classic pcap file, either byte order, micro or nanosecond."""
    magic = data[:4]
    order = {b'\xd4\xc3\xb2\xa1': '<', b'\x4d\x3c\xb2\xa1': '<', b'\xa1\xb2\xc3\xd4': '>',
             b'\xa1\xb2\x3c\x4d': '>'}.get(magic)
    if order is None or len(data) < 24:
        raise ValueError('not a pcap file (magic %s)' % magic.hex())
    link = struct.unpack_from(order + 'I', data, 20)[0]
    off, lens = 24, []
    while off < len(data):
        if off + 16 > len(data):
            raise ValueError('a record header cut at %d' % off)
        incl = struct.unpack_from(order + 'I', data, off + 8)[0]
        if off + 16 + incl > len(data):
            raise ValueError('a record of %d bytes cut at %d' % (incl, off))
        lens.append(incl)
        off += 16 + incl
    return link, lens


def read_pcapng(data):
    """(link types of the interface blocks, [enhanced packet captured lengths]) of a pcapng file."""
    if data[:4] != b'\x0a\x0d\x0d\x0a' or len(data) < 12:
        raise ValueError('not a pcapng file (first block %s)' % data[:4].hex())
    order = {b'\x4d\x3c\x2b\x1a': '<', b'\x1a\x2b\x3c\x4d': '>'}.get(data[8:12])
    if order is None:
        raise ValueError('no byte-order magic in the section header')
    off, links, lens = 0, [], []
    while off < len(data):
        if off + 12 > len(data):
            raise ValueError('a block header cut at %d' % off)
        typ, n = struct.unpack_from(order + 'II', data, off)
        if n < 12 or n % 4 or off + n > len(data) or struct.unpack_from(order + 'I', data, off + n - 4)[0] != n:
            raise ValueError('block %#x at %d: length %d does not hold' % (typ, off, n))
        if typ == 1:
            links.append(struct.unpack_from(order + 'H', data, off + 8)[0])
        elif typ == 6:
            lens.append(struct.unpack_from(order + 'I', data, off + 20)[0])
        off += n
    return links, lens


def _scratch(ctx):
    d = tempfile.mkdtemp(prefix='rtl8814au-conf-')
    ctx.defer(lambda: shutil.rmtree(d))
    return d


def _capture(ctx, fmt):
    orig = monitor(ctx)
    ctx.only_when(ctx.cap_net_raw, 'needs CAP_NET_RAW')
    ctx.ok('iface.set_channel', {'ifname': ctx.ifname, 'freq': listen_freq(ctx, orig), 'width': 20})
    path = os.path.join(_scratch(ctx), 'cap.' + fmt)
    r = ctx.result(OP, dict(BOUND, ifname=ctx.ifname, path=path, format=fmt))
    ctx.expect((r['path'], r['format']) == (path, fmt), 'path %r format %r' % (r['path'], r['format']))
    with open(path, 'rb') as f:
        data = f.read()
    ctx.expect(len(data) == r['bytes_written'], 'the file has %d bytes, bytes_written %d' % (len(data),
                                                                                          r['bytes_written']))
    return r, data


def case_pcap_file_reads_back(ctx):
    r, data = _capture(ctx, 'pcap')
    link, lens = read_pcap(data)
    ctx.expect(link == LINKTYPE_RADIOTAP, 'link type %d' % link)
    ctx.expect(len(lens) == r['frames_written'], '%d records, frames_written %d' % (len(lens), r['frames_written']))
    ctx.require(lens, 'no frames heard in %d ms' % BOUND['duration_ms'])


def case_pcapng_file_reads_back(ctx):
    r, data = _capture(ctx, 'pcapng')
    links, lens = read_pcapng(data)
    ctx.expect(links == [LINKTYPE_RADIOTAP], 'interface link types %s' % links)
    ctx.expect(len(lens) == r['frames_written'], '%d packets, frames_written %d' % (len(lens), r['frames_written']))
    ctx.require(lens, 'no frames heard in %d ms' % BOUND['duration_ms'])


def case_max_frames_is_exact(ctx):
    monitor(ctx)
    ctx.only_when(ctx.cap_net_raw, 'needs CAP_NET_RAW')
    path = os.path.join(_scratch(ctx), 'cap.pcap')
    r = ctx.result(OP, {'ifname': ctx.ifname, 'path': path, 'format': 'pcap', 'max_frames': 5, 'duration_ms': 10000})
    with open(path, 'rb') as f:
        _, lens = read_pcap(f.read())
    ctx.expect(len(lens) == r['frames_written'] <= 5, '%d records, frames_written %d, max 5'
               % (len(lens), r['frames_written']))
    ctx.require(r['frames_written'] == 5, 'fewer than 5 frames heard in 10 s')
    ctx.expect(r['capture']['ended'] == 'max_frames', 'ended %r with 5 frames written' % r['capture']['ended'])


def case_without_a_bound_is_refused(ctx):
    path = os.path.join(_scratch(ctx), 'cap.pcapng')
    ctx.error(OP, {'ifname': ctx.need_iface(), 'path': path}, 'invalid_argument')
    ctx.expect(not os.path.exists(path), 'a refused call left %s' % path)


def case_an_existing_file_is_never_overwritten(ctx):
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
