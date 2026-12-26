# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Captures from open to close: what an op or a script calls.

sample() is the bounded read behind monitor.sample: it opens a small ring, returns up to max_frames frames or
stops at its deadline, and closes everything it opened before it returns or raises. Its report says what the
kernel stored, what was returned and what was left, and whether those numbers add up.

capture() is the bounded capture into a file behind monitor.capture: frames go from the ring into a new pcap
or pcapng file, unparsed, until a duration, a frame count or a file size is reached. However it ends, the file
holds whole records and exactly the frames the result counts.

stream() (rtl8814au._capture.open) is a capture that runs until it is closed: a Capture, read as owned frames
(frames()) or as blocks of the ring lent one at a time (blocks()). Every frame the kernel stored is handed out
once or counted unread, in order; a reader that stops in the middle of a block, or is interrupted, takes up
where it stopped at its next call.
"""
import errno
import struct
import os
import threading
import time
import weakref
from functools import partial
from itertools import islice
from operator import length_hint

from . import _impl, _py, bpf
from .backend import PacketBackend
from ._py import RingCorrupt
from .frame import (HOST_TEXT_MOST, U64, BadTally, CaptureFile, CaptureReport, PyFrame, SampleResult,  # noqa: F401
                    Tally, host_text, no_signal_count, no_signal_of, reason_of)
from .ring import Ring, ViewHeld
from .. import pcap
from ..errors import CaptureError, Rtl8814auError

__all__ = ['sample', 'capture', 'stream', 'Capture']

# The ring of a sample: 4 blocks of 64 KiB. A frame cut to its radiotap header takes at most 160 bytes of it,
# so one block holds about 400 of them; 25 ms is the longest a frame waits in a block that does not fill.
_SAMPLE_RING = dict(block_bytes=65536, blocks=4, retire_ms=25)
# The ring of a capture into a file: 16 blocks of 256 KiB. A block holds about 150 whole frames of 1,540 bytes,
# so at 13,000 such frames a second about 80 blocks close per second, one wakeup each; 4 MiB is what the reader
# may fall behind by. 100 ms is the longest a frame waits in a block that does not fill.
_CAPTURE_RING = dict(block_bytes=262144, blocks=16, retire_ms=100)
_MIN_FILE_BYTES = 4096                      # the least max_bytes: a file must hold its header
_IDLE_WAIT_MS = 1000                        # one wait for a block when no deadline bounds it
_NO_LIMIT = 1 << 62
_NS_PER_MS = 1000000
_ACQUIRE = type(threading.Lock()).acquire   # the lock's acquire, for _impl.land (3.11 and 3.12 have no Lock class)
# The opener of every file a capture makes: mode 0600, so no other user reads the frames in it, whatever the umask
# (a capture runs as root). It is called with the flags of mode "x" (O_CREAT|O_EXCL): the call fails if anything,
# a symbolic link included, is at the path, so a link is never followed. A partial object of os.open, not a
# function of Python: _impl.land's open() then runs no instruction of Python between making the file and landing it.
_PRIVATE = partial(os.open, mode=0o600)


def _new_file(made, path):
    """A new file at path (mode "x", 0600, unbuffered), landed in the list made inside the call that makes it."""
    _impl.land(made, open, path, 'xb', 0, None, None, None, True, _PRIVATE)


def check_path(path):
    """CaptureError invalid_argument unless PATH can name a new capture file: an absolute path with no NUL in it.
    capture() checks it first; op_monitor's check of monitor.capture's args makes the same check before the op
    runs (the catalog's pattern lets a NUL through), so the relay takes no step for such a path either."""
    if not isinstance(path, str) or not os.path.isabs(path) or '\0' in path:
        raise CaptureError('invalid_argument', 'path must be an absolute path, not %r' % (path,))


def _whole(name, value, least):
    if type(value) is not int or value < least:
        raise CaptureError('invalid_argument', '%s must be a whole number of at least %d, not %r'
                           % (name, least, value))


def sample(ifname, max_frames=16, timeout_ms=2000, payload=False):
    """Up to max_frames frames from the monitor interface ifname, waiting at most timeout_ms in all.

    payload=False stores only the radiotap header of each frame (the kernel cuts the rest off, so no frame
    body is ever copied); payload=True stores whole frames. Returns a SampleResult: .frames (owned Frame
    objects), .capture (the CaptureReport), .to_json() (the catalog's Sample). Raises CaptureError when the
    capture cannot start or the kernel reports an error; an interface that goes down and a deadline that
    passes end the sample normally and are named in .capture.ended."""
    _whole('max_frames', max_frames, 1)
    _whole('timeout_ms', timeout_ms, 1)
    return _sample(PacketBackend(ifname), max_frames, timeout_ms, bool(payload), time.monotonic_ns)


class harvesting(object):
    """Inside `with harvesting():` a sample is not decoded: _sample() answers a Harvest, the frames as the ring
    delivered them and the ring's numbers, which finish_sample() turns into the SampleResult on another host.
    With files (a RemoteFiles), a capture's file is that host's: _capture() runs here in its own order, and
    every step of its file (is it there, make it, write a block's records, cut it back, close it, take it away)
    is asked of the other host, which writes and counts the records (CaptureFiles). The radio host's half of
    the ops the MCP relay finishes on its own host (serve.py)."""

    def __init__(self, files=None):
        self.files = files

    def __enter__(self):
        _HARVEST.on = True
        _HARVEST.files = self.files
        return self

    def __exit__(self, kind, error, trace):
        _HARVEST.on = False
        _HARVEST.files = None


_HARVEST = threading.local()


def harvest_files():
    """The files object of the harvest running on this thread (a RemoteFiles), or None."""
    return getattr(_HARVEST, 'files', None)


def harvesting_now():
    """Whether an op on this thread runs inside a relay harvest (its frames are decoded on the relay's host)."""
    return getattr(_HARVEST, 'on', False)


def raw_rows(frames):
    """FRAMES undecoded, as they cross to the relay: [ts_ns, len, cap_len, the stored bytes] each. Nothing of a
    frame but these four values is read."""
    return [[f.ts_ns, f.len, f.cap_len, bytes(f.data)] for f in frames]


class BadRow(ValueError):
    """A frame row that came from the radio host is not one the ring delivers."""


def frames_of(rows):
    """The frames of ROWS (raw_rows()) rebuilt on this host, to be decoded here. Every row is checked as the
    ring delivers it: ts_ns, len and cap_len whole numbers, 0 <= ts_ns < 2^64, and cap_len exactly the bytes
    stored, at most len < 2^32; anything else raises BadRow."""
    if not isinstance(rows, list):
        raise BadRow('the frames are not a list')
    frames = []
    for row in rows:
        if not isinstance(row, (list, tuple)) or len(row) != 4:
            raise BadRow('a frame row is not [ts_ns, len, cap_len, bytes]')
        ts_ns, wire, cap, data = row
        if not (all(type(v) is int for v in (ts_ns, wire, cap)) and isinstance(data, (bytes, bytearray))
                and 0 <= ts_ns < 1 << 64 and cap == len(data) <= wire < 1 << 32):
            raise BadRow('a frame row of ts_ns %.24r, len %.24r, cap_len %.24r holds %s'
                         % (ts_ns, wire, cap, '%d bytes' % len(data) if isinstance(data, (bytes, bytearray))
                            else 'no bytes'))
        f = PyFrame.__new__(PyFrame)
        f.ts_ns, f.len, f.cap_len, f.data = ts_ns, wire, cap, bytes(data)
        frames.append(f)
    return frames


class Harvest(object):
    """A sample's frames, undecoded, and what the report needs: to_json() is its wire form."""
    __slots__ = ('frames', 'tally', 'ended', 'ran_ms', 'store', 'engine', 'payload')

    def __init__(self, frames, tally, ended, ran_ms, store, engine, payload):
        self.frames, self.tally, self.ended, self.ran_ms = frames, tally, ended, ran_ms
        self.store, self.engine, self.payload = store, engine, payload

    def to_json(self):
        return {'$harvest': 'sample', 'frames': raw_rows(self.frames),
                'tally': self.tally.to_json(), 'ended': self.ended, 'ran_ms': self.ran_ms, 'store': self.store,
                'engine': self.engine, 'payload': self.payload}


# the keys of a sample harvest's wire form (Harvest.to_json)
_HARVEST_KEYS = ('$harvest', 'frames', 'tally', 'ended', 'ran_ms', 'store', 'engine', 'payload')


# every end a capture or a sample reports (the catalog's CaptureReport.ended), and the values of a CaptureEngine
ENDED = ('max_frames', 'timeout', 'duration', 'max_bytes', 'iface_down', 'interrupted')
C_EXTENSION = ('present', 'absent', 'present-but-disabled')
JOB_ENGINES = ('c', 'python')


def checked_engine(engine):
    """ENGINE, a radio host's CaptureEngine, held to the keys and values engine_info() gives, its version (the
    radio host's words) cut at HOST_TEXT_MOST. As taken; anything else raises BadTally."""
    keys = set(_impl.engine_info())
    if not isinstance(engine, dict) or set(engine) != keys:
        raise BadTally('the engine is not the %d fields the SDK reports' % len(keys))
    version = engine['c_extension_version']
    if (engine['c_extension'] not in C_EXTENSION or not (version is None or isinstance(version, str))
            or any(engine[k] not in JOB_ENGINES for k in keys - {'c_extension', 'c_extension_version'})):
        raise BadTally('the engine names a value the SDK never reports')
    return dict(engine, c_extension_version=None if version is None else host_text(version))


def checked_report(report):
    """REPORT, a radio host's CaptureReport already held to the catalog's schema, with its words held to the
    SDK's own: the engine as checked_engine() takes it, the reason of completeness_unavailable as reason_of(),
    and no filter (a capture is never filtered). As taken; anything else raises BadTally."""
    if report['filter'] is not None:
        raise BadTally('a capture of the SDK is never filtered')
    why = report['completeness_unavailable']
    return dict(report, engine=checked_engine(report['engine']),
                completeness_unavailable=None if why is None else reason_of(why))


def finish_sample(doc, most_ms=None):
    """The SampleResult of a Harvest's wire form DOC: its frames decoded here, the report counted here from the
    radio host's numbers, exactly as _sample() builds it from the ring. A row no ring delivers raises BadRow, and
    numbers or fields no sample gives raise BadTally: a run time past MOST_MS (the call's own bound) among them."""
    if not isinstance(doc, dict) or set(doc) != set(_HARVEST_KEYS):
        raise BadTally('the sample is not the %d fields a harvest carries' % len(_HARVEST_KEYS))
    ran, most = doc['ran_ms'], U64 - 1 if most_ms is None else most_ms
    if not (doc['ended'] in ENDED and type(ran) is int and 0 <= ran <= most
            and doc['store'] in ('full', 'radiotap') and type(doc['payload']) is bool):
        raise BadTally('the sample\'s ended, ran_ms, store or payload is not one a sample gives')
    frames = frames_of(doc['frames'])
    # the engine names the host that ran each part: the harvest the radio host's, the parser this one's
    engine = dict(checked_engine(doc['engine']), parser=_impl.engine_info()['parser'])
    return sample_result(frames, Tally.from_json(doc['tally']), doc['ended'], doc['ran_ms'], doc['store'],
                         engine, doc['payload'])


def sample_result(frames, tally, ended, ran_ms, store, engine, payload):
    """The SampleResult of harvested FRAMES: the decoding half of a sample."""
    return SampleResult(frames, CaptureReport.of(tally, ended, ran_ms,
                                                 sum(1 for frame in frames if frame.cap_len < frame.len),
                                                 sum(1 for frame in frames if frame.rtap is None),
                                                 None, store, engine, no_signal_count(frames)), payload)


class LocalFiles(object):
    """A capture's file on this host, step by step as _capture() takes it: made with mode "x" and 0600 (landed
    in made inside the call that makes it), its records written by this host's record writer."""

    def __init__(self):
        self.made = []

    def exists(self, path):
        return os.path.lexists(path)

    def engine(self, info):
        return info

    def create(self, path, header):
        _new_file(self.made, path)
        _write_all(self.made[0].fileno(), header)

    def fileno(self):
        return self.made[0].fileno()

    def writer(self):
        return _impl.record_writer()

    def truncate(self, size):
        # the position follows the cut: a write after it lands right after the kept bytes, never past a hole
        fd = self.made[0].fileno()
        os.ftruncate(fd, size)
        os.lseek(fd, size, os.SEEK_SET)

    def close(self):
        self.made[0].close()

    def remove(self, path):
        os.unlink(path)


# The jobs of a capture the host that writes its file runs: its engine fields name that host's implementation.
_FILE_JOBS = ('parser', 'writer')
_BLK_LEN = struct.Struct('=I')                  # blk_len of struct tpacket_block_desc, at byte 20 of a block
_BLK_LEN_AT = 20


class RemoteFiles(object):
    """A capture's file on the host that asked for the op (the MCP relay): each step of LocalFiles is asked of
    it with ask(do, params), which returns its answer; an answer {"error": ...} is raised here as the error the
    step met there, so _capture() answers it exactly as it answers its own. A block's records are written
    there: the block crosses as the ring delivered it, and the counts come back."""

    def __init__(self, ask):
        self._ask = ask
        self._there = {}
        self.made = []

    def _step(self, do, params):
        got = self._ask(do, params)
        error = got.get('error') if isinstance(got, dict) else {'errno': None, 'strerror': 'no answer'}
        if error is None:
            return got
        if 'reason' in error:
            raise RingCorrupt(error['reason'], error['detail'])
        raise OSError(error.get('errno'), error.get('strerror'))

    def exists(self, path):
        got = self._step('exists', {'path': path})
        self._there = got.get('engine') or {}
        return got['exists']

    def engine(self, info):
        return dict(info, **dict((job, self._there[job]) for job in _FILE_JOBS if job in self._there))

    def create(self, path, header):
        self._step('create', {'path': path, 'header': bytes(header)})
        self.made.append(path)

    def fileno(self):
        return None

    def writer(self):
        return self._write

    def _write(self, fd, lease, base, block_bytes, kind, limit, room):
        with memoryview(lease) as view:
            used = _BLK_LEN.unpack_from(view, base + _BLK_LEN_AT)[0]
            data = bytes(view[base:base + (used if 0 < used <= block_bytes else block_bytes)])
        got = self._step('write', {'block': data, 'kind': kind, 'limit': limit, 'room': room})
        return tuple(got['wrote'])

    def pcap_frames(self, path):
        """The frames to send of the capture file at PATH on the relay's host (op_monitor.pcap_frames there),
        or its refusal raised here as it was raised there."""
        got = self._step('pcap', {'path': path})
        refused = got.get('refused')
        if refused is not None:
            raise Rtl8814auError(refused['code'], refused['message'], errno=refused['errno'],
                                 extack=refused['extack'], hint=refused['hint'], retryable=refused['retryable'],
                                 transport=refused['transport'])
        return [bytes(f) for f in got['frames']]

    def truncate(self, size):
        self._step('truncate', {'size': size})

    def window(self, spec):
        """Open the relay's window of the exchange in flight: SPEC is what it needs to tell the frames apart."""
        self._step('window', spec)

    def heard(self, frames):
        """FRAMES of the exchange's window, as the ring delivered them, told apart on the relay as they come."""
        self._step('heard', {'frames': raw_rows(frames)})

    def close(self):
        self._step('close', {})

    def remove(self, path):
        self._step('remove', {'path': path})


def _description(header):
    """The description text of the interface block of the pcapng HEADER (a section block, then an interface
    block), '' when it has none. A header of another shape raises (struct.error, UnicodeDecodeError)."""
    section = _U32.unpack_from(header, 4)[0]
    total = _U32.unpack_from(header, section + 4)[0]
    at, end = section + 16, section + total - 4    # the options: past the block head, link type and snap length
    while at + 4 <= end:
        code, size = _OPTION.unpack_from(header, at)
        if code == 0:
            break
        if code == _IF_DESCRIPTION:
            return header[at + 4:at + 4 + size].decode('utf-8')
        at += 4 + size + (-size % 4)
    return ''


_U32 = struct.Struct('=I')
_OPTION = struct.Struct('=HH')          # a pcapng option: code, length
_IF_DESCRIPTION = 3


def quoted(value, most=40):
    """VALUE, something the radio host sent, as a refusal of this host names it: text or a number by its repr
    cut to about MOST characters (marked when cut), an object or an array by its JSON type alone (never its
    repr, which may be megabytes long or nested past what repr takes)."""
    if isinstance(value, (dict, list, tuple)):
        return 'a JSON %s' % ('object' if isinstance(value, dict) else 'array')
    text = repr(value[:most] if isinstance(value, str) else value)
    return text if len(text) <= most + 2 else text[:most] + '... (cut)'


def _own(named, own, absolute=True):
    """Whether the path a step NAMED is exactly the call's OWN one (and that one absolute, when ABSOLUTE)."""
    return isinstance(own, str) and (os.path.isabs(own) or not absolute) and '\0' not in own and named == own


class CaptureFiles(object):
    """The relay's half of a capture whose op runs on the radio host: answer() takes each step RemoteFiles asks
    on this host's file, the records written and counted by this host's record writer.

    Every step is bound to the client's own op, never to what the radio host names: PATH is the call's own
    `path` argument (monitor.capture), PCAP its own `pcap` argument (monitor.inject, monitor.exchange). A probe
    only of PATH, one create of PATH, its writes, truncation and close only after that create, a remove only of
    the file this call made before its header was in, one read of PCAP (as given: direct mode reads a relative
    one where it runs); a PATH that is not absolute is never used. Any other step is refused unexecuted (an error answer, so the radio host's op fails as a file error),
    `refused` says why, and every later step of the call is refused too: the relay answers the call with an
    error envelope of its own.

    EXCHANGE is the client's max_answers when the op is monitor.exchange: its window opens once (a `window` step
    whose max_answers is that one, whose rule is RULE and whose sent frames are DOT11, or the frames this host
    read from PCAP for the call) and its frames cross in `heard` steps after it, told apart here as they come
    (self.window, an op_monitor._Window keeping at most EXCHANGE answers). RULE and DOT11 are the client's match
    rule ({} when it gave none) and the 802.11 bytes of its frames as the binder checked them (ops.bind_call).

    The file's content is held to the client's own monitor.capture arguments too (FORMAT, SNAPLEN, IFNAME,
    MAX_FRAMES, MAX_BYTES; the catalog's defaults when the client gave none), never to the radio host's word: the
    header must be the one this host's own pcap_header()/pcapng_header() makes for them (in a pcapng header only
    the module's rtw_api and srcversion are the radio host's to name), a write's record kind must be the format's,
    its frame limit and byte room are cut to what MAX_FRAMES and MAX_BYTES leave of what this host wrote, and a
    truncate may only cut the file back to a size this host counted for the call (self.size and self.frames
    follow it), and after it only the same cut again and the close are taken: an honest capture writes nothing
    once it cut its file back. With neither MAX_FRAMES nor MAX_BYTES no byte bound exists in direct mode either:
    the file is then bounded by the call's own deadline at the link's rate. Arguments the capture itself would
    refuse allow no create.

    DRY_RUN is the client's dry_run: a dry run takes only the read of PCAP (an inject or exchange plans its
    frames from it) and refuses every other step.

    BARRED, when not None, says why the call takes no step at all: its arguments or options are ones the radio
    host refuses before the op runs, so an honest one asks none."""

    def __init__(self, path=None, pcap=None, exchange=None, format='pcapng', snaplen=None, ifname=None,
                 max_frames=None, max_bytes=None, rule=None, dot11=None, dry_run=False, barred=None, count=None,
                 window_ms=None):
        self.barred = barred
        # an exchange's count and window_ms as the binder gave them to the op: what its end is held to
        self.count, self.window_ms = count, window_ms
        self.dry_run = dry_run      # the client asked a dry run: it makes, writes and opens nothing
        # the client's checked exchange rule and frames (bytes); with a pcap, its frames are read for the call
        self.rule, self.dot11 = ({} if rule is None else rule), dot11
        self.files = LocalFiles()
        self.writer = None
        self.path, self.pcap, self.exchange = path, pcap, exchange
        self.format, self.snaplen, self.ifname = format, snaplen, ifname
        self.max_frames, self.max_bytes = max_frames, max_bytes
        self.window = None
        self.refused = None         # why the first refused step was refused
        self.created = False        # this call's one create was asked
        self.begun = False          # its header is in the file
        self.closed = False
        self.cut = None             # the size this call's truncate cut its file to, once one was asked
        self.torn = False           # a write failed: the file may hold records past self.size
        self.read = False           # this call's one pcap read was asked
        self.opened = False         # this call's one window was asked
        self.size = self.frames = 0     # what this host wrote of the file: its bytes and its frames
        self.marks = []             # (size, frames) after the header and after each counted write
        self.sent_pcap = None       # the frames of the client's pcap, once this host read them for the call

    def _bounds(self):
        """(record kind, stored snap length) of the client's arguments, or None when the capture itself refuses
        them (it then makes no file)."""
        def whole(value, least):
            return value is None or (type(value) is int and value >= least)
        if self.format not in pcap.FORMATS or not whole(self.snaplen, 1) or not whole(self.max_frames, 1):
            return None
        if not whole(self.max_bytes, _MIN_FILE_BYTES) or not isinstance(self.ifname, str):
            return None
        return (_py.PCAP if self.format == 'pcap' else _py.PCAPNG,
                pcap.SNAP_ALL if self.snaplen is None else self.snaplen)

    def _header_why(self, header):
        """Why HEADER is not the one the radio host's capture makes for the client's arguments, or None."""
        bounds = self._bounds()
        if bounds is None:
            return 'the client\'s arguments allow no capture file'
        if not isinstance(header, bytes):
            return 'the header is not bytes'
        if self.max_bytes is not None and len(header) > self.max_bytes:
            return 'the header of %d bytes is longer than the client\'s max_bytes %d' % (len(header), self.max_bytes)
        try:
            if bounds[0] == _py.PCAP:
                honest = pcap.pcap_header(bounds[1])
            else:
                info = pcap.parse_description(_description(header))
                if not set(info) <= {'rtw_api', 'srcversion'}:
                    raise ValueError('a description of other keys')
                honest = pcap.pcapng_header(bounds[1], self.ifname, info)
        except (ValueError, TypeError, struct.error, UnicodeDecodeError):
            honest = None
        if header != honest:
            return 'the header is not the %s header of the client\'s arguments' % self.format
        return None

    def _refuse(self, req):
        """Why the step REQ is outside this call's own file, or None when it is the call's to take."""
        do = req.get('do') if isinstance(req, dict) else None
        named = req.get('path') if isinstance(req, dict) else None
        if self.refused is not None:
            return self.refused
        rule = self._rule(do, named, req)
        if rule is None:
            return None
        if do in ('window', 'heard'):
            return 'the radio host asked the step %s, %s: refused, nothing was done' % (quoted(do), rule)
        if do in ('write', 'truncate', 'close'):
            return 'the radio host asked the file step %s %s: refused, nothing was done' % (quoted(do), rule)
        return ('the radio host asked the file step %s of %s, %s: refused, nothing was done'
                % (quoted(do), quoted(named), rule))

    def _rule(self, do, named, req):
        """The rule of the call's own file that the step DO (of the path NAMED) breaks, in words, or None."""
        if self.barred is not None:
            return 'in a call the radio host refuses before its op runs (%s)' % self.barred
        if self.dry_run and do != 'pcap':
            # a dry run of monitor.capture returns before the op runs (no file step at all); one of monitor.inject
            # or monitor.exchange plans its frames, reading the client's pcap, and returns before it sends
            return 'in a dry run: a dry run makes, writes and opens nothing'
        if do == 'pcap':
            if not _own(named, self.pcap, absolute=False):      # read where direct mode would
                return 'which is not this call\'s own pcap'
            return 'a second time: the call reads its pcap once' if self.read else None
        if do in ('exists', 'create', 'remove'):
            if not _own(named, self.path):
                return 'which is not this call\'s own path'
            if do == 'create' and self.created:
                return 'a second time: the call creates its file once'
            if do == 'exists' and self.created:
                return 'after the call\'s create'
            if do == 'remove' and self.begun:
                return 'after its header was in: the call removes only a file it made whose header is not in'
            if do == 'remove' and not self.files.made:
                return 'a file this call did not make'
            return None
        if do in ('write', 'truncate', 'close'):
            if not self.begun:
                return 'before the call\'s file was made'
            if self.closed:
                return 'after the call\'s file was closed'
            # an honest capture cuts its file back once, right before it closes it (_settle), and writes nothing
            # after that; its unwind may ask the same cut again (after a close that failed), never another size
            if self.cut is not None and do == 'write':
                return 'after the call\'s truncate: a capture writes nothing once it cut its file back'
            if self.cut is not None and do == 'truncate' and req.get('size') != self.cut:
                return 'to another size after the call\'s truncate: a capture cuts its file back to one size'
            if self.torn and do == 'write':
                return 'after a write that failed: a capture stops at a write that fails'
            return None
        if do == 'window':
            if self.exchange is None:
                return 'which is not this call\'s own exchange window'
            if self.window is not None or self.opened:
                return 'a second time: the call opens its exchange window once'
            if req.get('max_answers') != self.exchange:
                return 'with max_answers %s, not the client\'s %s' % (quoted(req.get('max_answers')),
                                                                       quoted(self.exchange))
            return None
        if do == 'heard':
            return None if self.window is not None else 'which is not this call\'s own exchange window'
        return 'which is not a step of this call\'s own file'

    def _window_why(self, req):
        """Why the window step REQ does not tell frames apart by the client's own match rule and sent frames
        (its `frames`, or the pcap frames this host read for the call), or None."""
        sent = self.dot11 if self.dot11 is not None else self.sent_pcap
        if req.get('rule') != self.rule:
            return 'its match rule is not the client\'s'
        if sent is None or req.get('dot11') != list(sent):
            return 'its sent frames are not the client\'s'
        return None

    def _deny(self, why):
        self.refused = why
        return {'error': {'errno': errno.EPERM, 'strerror': why}}

    def screen(self, req):
        """The refusal answer of the step REQ as it came off the line (nothing of it decoded yet), or None when
        it is the call's to take: a step outside the call is refused whatever its fields hold, also a field no
        honest radio host sends and that would not decode."""
        why = self._refuse(req)
        return None if why is None else self._deny(why)

    def answer(self, req):
        why = self._refuse(req)
        if why is not None:
            return self._deny(why)
        do = req.get('do')
        if do == 'window':
            why = self._window_why(req)
            if why is not None:
                return self._deny('the radio host asked a window that is not the client\'s exchange: %s: refused, '
                                  'nothing was done' % why)
        elif do == 'create':
            why = self._header_why(req.get('header'))
            if why is not None:
                return self._deny('the radio host asked to create the call\'s file with a header it does not '
                                  'make: %s: refused, nothing was done' % why)
        elif do == 'write':
            kind = req.get('kind')
            if type(kind) is not int or kind != self._bounds()[0]:     # a write follows an honest header
                return self._deny('the radio host asked to write records of kind %s into the call\'s %s file: '
                                  'refused, nothing was done' % (quoted(kind), self.format))
        elif do == 'truncate':
            size = req.get('size')
            mark = [m for m in self.marks if m[0] == size and type(size) is int]
            if not mark:
                return self._deny('the radio host asked to cut the call\'s file to %s bytes, not a size this '
                                  'relay wrote for the call: refused, nothing was done' % quoted(size))
        self.created = self.created or do == 'create'
        self.read = self.read or do == 'pcap'
        self.opened = self.opened or do == 'window'
        if do == 'truncate':
            self.cut = req.get('size')
        try:
            if do == 'window':
                from ..op_monitor import open_window
                self.window = open_window(req, self.exchange)
                return {}
            if do == 'heard':
                try:
                    frames = frames_of(req.get('frames'))
                except BadRow as error:
                    return self._deny('the radio host sent a heard frame the ring never delivers (%s): refused'
                                      % error)
                for frame in frames:
                    self.window.feed(frame)
                return {}
            if do == 'exists':
                return {'exists': self.files.exists(req['path']), 'engine': _impl.engine_info()}
            if do == 'create':
                before = len(self.files.made)
                try:
                    self.files.create(self.path, bytes(req['header']))
                except BaseException:
                    # made by THIS create but its header not in: the file is this call's own (mode "x" made it),
                    # so it is taken away here, as direct mode's unwind does (the radio host never learns it was
                    # made), and with it the call's one remove. A create that made nothing (the path was
                    # taken) takes nothing away: never a file made before it
                    if len(self.files.made) > before:
                        _quietly(self.files.made[before].close)
                        _quietly(self.files.remove, self.path)
                        del self.files.made[before:]
                    raise
                self.begun = True
                self.size, self.frames = len(req['header']), 0
                self.marks = [(self.size, 0)]
            elif do == 'write':
                if self.writer is None:
                    self.writer = self.files.writer()
                block = bytearray(req['block'])
                limit, room = req['limit'], req['room']
                # an honest radio host asks exactly these (_fill); a larger ask is cut, never refused
                if self.max_frames is not None:
                    limit = min(limit, self.max_frames - self.frames)
                if self.max_bytes is not None:
                    room = min(room, self.max_bytes - self.size)
                # a block goes out in several batches: until it is counted, a failure may leave part of it in
                self.torn = True
                wrote = list(self.writer(self.files.fileno(), block, 0, len(block), req['kind'], limit, room))
                self.size, self.frames = self.size + wrote[1], self.frames + wrote[0]
                self.marks.append((self.size, self.frames))
                self.torn = False
                return {'wrote': wrote}
            elif do == 'pcap':
                from ..op_monitor import pcap_frames
                try:
                    self.sent_pcap = list(pcap_frames(self.pcap))
                    return {'frames': self.sent_pcap}
                except Rtl8814auError as error:
                    return {'refused': error.to_json()}
            elif do == 'truncate':
                # a size this host counted: the radio host's own count, which may be one write behind when an
                # interrupt reached it before that write's answer
                self.files.truncate(req['size'])
                while self.marks[-1][0] != req['size']:
                    self.marks.pop()
                self.size, self.frames = self.marks[-1]
            elif do == 'close':
                # the file ends at this host's count, as direct mode's unwind leaves it, also when the radio host
                # did not cut off what a failed write left
                self.files.truncate(self.size)
                self.files.close()
                self.closed = True      # a close that failed is asked again as the capture unwinds
            else:                       # remove: the file this call made, its header not in
                self.files.remove(self.path)
        except RingCorrupt as error:
            return {'error': {'reason': error.reason, 'detail': str(error.message).split('): ', 1)[-1]}}
        except OSError as error:
            return {'error': {'errno': error.errno, 'strerror': error.strerror or str(error)}}
        except Exception as error:      # a step of the wrong shape (a missing key, a value of the wrong type)
            return {'error': {'errno': None, 'strerror': 'the file step %r failed here: %s: %s'
                                                         % (do, type(error).__name__, error)}}
        return {}

    def abandon(self):
        """The session ended with the capture in flight: the file, if it was made, is cut back to this host's
        count and closed (it holds its header and the whole blocks of records written until then)."""
        if self.files.made:
            if not self.closed:
                _quietly(self.files.truncate, self.size)
            _quietly(self.files.made[0].close)


def _sample(backend, max_frames, timeout_ms, payload, clock):
    got = _harvest_sample(backend, max_frames, timeout_ms, payload, clock)
    if getattr(_HARVEST, 'on', False):
        return Harvest(*got, payload=payload)
    return sample_result(*got, payload=payload)


def _harvest_sample(backend, max_frames, timeout_ms, payload, clock):
    """The frames of a sample as the ring delivered them, undecoded, and what its report needs."""
    store = 'full' if payload else 'radiotap'
    engine = _impl.engine_info()                # what serves this capture, as it is when the capture opens
    make, cls = _impl.frame_maker()
    program = bpf.capture_program(backend.linktype, store)
    frames = []
    ring = None
    try:
        try:
            ring = Ring(backend, program=program, clock=clock, **_SAMPLE_RING)
        except OSError as error:
            raise _kernel(error) from None
        started = clock()
        ended = _read(ring, make, cls, frames, max_frames, started + timeout_ms * _NS_PER_MS, clock)
        ring.close()
        ran_ms = (clock() - started) // _NS_PER_MS
    except BaseException as error:
        if ring is not None:
            _abandon(ring)
        if isinstance(error, OSError) and not isinstance(error, CaptureError):
            raise _kernel(error) from None
        raise
    return frames, Tally.of(ring), ended, ran_ms, store, engine


def capture(ifname, path, format='pcapng', snaplen=None, duration_ms=None, max_frames=None, max_bytes=None,
            info=None):
    """Capture frames from the monitor interface ifname into the new file path until a bound is reached.

    format      "pcapng" or "pcap"
    snaplen     bytes stored per frame, cut in the kernel; None stores whole frames
    duration_ms, max_frames, max_bytes
                the bounds, at least one: how long to capture (looked at once per ring block, so it may run
                one block's retire time over), how many frames to write (exact), and how large the file may
                grow, its header included (the record that would cross it is not written)
    info        text to text, written into a pcapng file's interface block: which module captured

    path is absolute and must not exist: a file is never overwritten. Returns a CaptureFile: .path, .format,
    .frames_written, .bytes_written, .capture (the CaptureReport), .to_json(). The frames are not decoded on
    their way to the file.

    Raises CaptureError when the capture cannot start (and then leaves no file), and when it has to stop
    because the socket or a write to the file failed: the file then holds the whole records written until
    then. Once the file's header is written, an interface that goes down and an interrupt (Ctrl-C) end the
    capture normally: it returns, and .capture.ended says why."""
    check_path(path)
    if format not in pcap.FORMATS:
        raise CaptureError('invalid_argument', 'format must be one of %s, not %r'
                           % (', '.join(pcap.FORMATS), format))
    for name, value, least in (('snaplen', snaplen, 1), ('duration_ms', duration_ms, 1),
                               ('max_frames', max_frames, 1), ('max_bytes', max_bytes, _MIN_FILE_BYTES)):
        if value is not None:
            _whole(name, value, least)
    if duration_ms is None and max_frames is None and max_bytes is None:
        raise CaptureError('invalid_argument', 'a capture needs a bound: give at least one of duration_ms, '
                           'max_frames and max_bytes')
    if info is not None:
        try:
            if not isinstance(info, dict):
                raise ValueError('info must be a dict of text to text, not %r' % (info,))
            pcap.describe(info)
        except ValueError as error:
            raise CaptureError('invalid_argument', str(error)) from None
    return _capture(PacketBackend(ifname), path, format, snaplen, duration_ms, max_frames, max_bytes, info,
                    time.monotonic_ns)


def _capture(backend, path, format, snaplen, duration_ms, max_frames, max_bytes, info, clock):
    program = bpf.capture_program(backend.linktype, 'full' if snaplen is None else snaplen)
    stored = pcap.SNAP_ALL if snaplen is None else snaplen
    if format == 'pcap':
        kind, header = _py.PCAP, pcap.pcap_header(stored)
    else:
        kind, header = _py.PCAPNG, pcap.pcapng_header(stored, backend.ifname, info)
    if max_bytes is not None and len(header) > max_bytes:
        raise CaptureError('invalid_argument', 'max_bytes %d does not hold the file\'s own header of %d bytes'
                           % (max_bytes, len(header)))
    # The file's steps: this host's own, or (harvesting with files) the relay's, asked in this same order
    files = getattr(_HARVEST, 'files', None) or LocalFiles()
    if files.exists(path):
        raise _exists(path)
    engine = files.engine(_impl.engine_info())  # what serves this capture, as it is when the capture opens
    write = files.writer()
    # Everything this call opens is known to the handler below from the instruction it exists: the ring by
    # its name, the file by being in `files.made` (it lands there inside the call that creates it).
    ring = None
    made = files.made
    begun = False                               # the header is in the file: from here on the file is kept
    # What the file holds, replaced in one store when a block's records are in it: its size, its frames, how
    # many of them are cut or malformed, which block the last store was for and how many of its frames it took,
    # and how many name no signal field and how many of those carry an A-MPDU status. A block whose write did
    # not get that far is cut off the file again (_settle).
    held = [(len(header), 0, 0, 0, 0, 0, 0, 0)]
    try:
        try:
            ring = Ring(backend, program=program, clock=clock, **_CAPTURE_RING)
        except OSError as error:
            raise _kernel(error) from None
        # The file is made only now, with the ring open: a capture that cannot start leaves no file behind.
        # Mode "x": the call fails if anything is at that path.
        try:
            files.create(path, header)
        except OSError as error:
            raise _file_error(error, path) from None
        begun = True
        started = clock()
        deadline = None if duration_ms is None else started + duration_ms * _NS_PER_MS
        try:
            ended = _fill(ring, files.fileno(), write, kind, max_frames, max_bytes, deadline, clock, path, held)
        except KeyboardInterrupt:
            ended = 'interrupted'
        _settle(files, ring, held[0])
        ring.close()
        ran_ms = (clock() - started) // _NS_PER_MS
        try:
            files.close()
        except OSError as error:
            raise _write_failed(error, path, held[0][1], held[0][0]) from None
    except BaseException as error:
        if made:
            if begun:
                _quietly(_settle, files, ring, held[0])
            _quietly(files.close)
            if not begun:                       # the file is this call's own (mode "x" made it): take it away
                _quietly(files.remove, path)
        if ring is not None:
            _abandon(ring)
        if isinstance(error, OSError) and not isinstance(error, CaptureError):
            raise _kernel(error) from None
        raise
    size, frames, cut, malformed = held[0][:4]
    report = CaptureReport.of(ring, ended, ran_ms, cut, malformed, None, 'full' if snaplen is None else snaplen,
                              engine, no_signal_of(*held[0][6:8]))
    return CaptureFile(path, format, frames, size, report)


def stream(ifname, store='full', block_bytes=_CAPTURE_RING['block_bytes'], blocks=_CAPTURE_RING['blocks'],
           retire_ms=_CAPTURE_RING['retire_ms']):
    """Open a capture on the monitor interface ifname that runs until it is closed; returns a Capture.

    store       what the kernel keeps of each frame: "full", "radiotap" (the radiotap header only) or a whole
                number of bytes
    block_bytes, blocks, retire_ms
                the ring: blocks of block_bytes (a multiple of the page size), and the longest a frame waits in
                a block that does not fill

    Use it in a `with` block, or call close(). Raises CaptureError when the capture cannot start."""
    if not (store in ('full', 'radiotap') or (type(store) is int and store >= 1)):
        raise CaptureError('invalid_argument', 'store must be "full", "radiotap" or a whole number of bytes of at '
                           'least 1, not %r' % (store,))
    _whole('block_bytes', block_bytes, 1)
    _whole('blocks', blocks, 2)
    _whole('retire_ms', retire_ms, 1)
    return _open(PacketBackend(ifname), store, block_bytes, blocks, retire_ms, time.monotonic_ns)


def _open(backend, store, block_bytes, blocks, retire_ms, clock):
    engine = _impl.engine_info()                # what serves this capture, as it is when the capture opens
    make, cls = _impl.frame_maker()             # asked once per capture, never per block
    program = bpf.capture_program(backend.linktype, store)
    ring = None
    try:
        try:
            ring = Ring(backend, block_bytes=block_bytes, blocks=blocks, retire_ms=retire_ms, program=program,
                        clock=clock)
        except OSError as error:
            raise _kernel(error) from None
        return Capture(ring, make, cls, store, engine, clock)
    except BaseException:
        # nobody was handed this capture, so nobody can close it
        if ring is not None:
            _abandon(ring)
        raise


class Capture(object):
    """A running capture. frames() and blocks() read it, stats() says what it did so far, stop() ends a read
    from a signal handler or another thread, close() ends the capture and returns its CaptureReport.

    One reader at a time, across threads too: frames() or blocks() while an earlier one is still alive is
    `busy`. A frames()
    reader that is dropped (a `break`) or that an interrupt ended leaves the capture to the next one: the next
    frames() starts with the frames the last one did not hand out; a blocks() reader instead gives that block
    back, its frames that were not handed out counted unread. close() ends a reader that is still alive.
    stop() is for good: every later read ends at once ("interrupted"). A block the kernel left inconsistent
    raises RingCorrupt, and so does every later read: close the capture.

    The report of a stream does not count cut and malformed frames (it reads None there): the stream hands its
    frames out without looking at them. Its to_json() is therefore not the catalog's CaptureReport."""

    def __init__(self, ring, make, cls, store, engine, clock):
        self._ring = ring
        self._make = make
        self._cls = cls
        self._store = store
        self._engine = engine
        self._clock = clock
        self._started = clock()
        # The block handed out last, in one store: its sequence number, the iterator its frames are handed out
        # from (None: lent whole, as a block) and how many frames that iterator holds. Where the iterator stands
        # is the count of frames handed out; nothing beside it is counted.
        self._cur = None
        self._reader = None             # a weak reference to the reader handed out last
        self._lock = threading.Lock()   # around the one-reader check and the hand-out of a reader
        self._report = None
        self.ended = None               # why the last read ended: max_frames, timeout, iface_down, interrupted

    def __enter__(self):
        return self

    def __exit__(self, kind, error, trace):
        if kind is None:
            self.close()
        else:
            try:
                self.close()
            except Exception:
                pass                    # the exception on its way is the one to report

    def fileno(self):
        """The capture socket, for a caller that waits on it in a loop of its own."""
        return self._ring.fileno()

    # ---- reading ----------------------------------------------------------------------------------------

    def _free(self):
        self._ring._usable()
        reader = self._reader() if self._reader is not None else None
        if reader is not None and reader.gi_frame is not None:
            raise CaptureError('busy', 'this capture is being read; one reader at a time',
                               hint='finish or drop the reader that is reading it')

    def frames(self, max_frames=None, timeout_ms=None):
        """Owned frames (Frame objects, valid forever), in order: at most max_frames, waiting at most timeout_ms
        for each next block (None: no limit; stop() ends the wait)."""
        if max_frames is not None:
            _whole('max_frames', max_frames, 1)
        if timeout_ms is not None:
            _whole('timeout_ms', timeout_ms, 1)
        return self._hand_out(self._frames, max_frames, timeout_ms)

    def blocks(self, timeout_ms=None):
        """The closed blocks of the ring, lent one at a time, zero copy: a Block is valid until the next one is
        asked for (Block.view()), waiting at most timeout_ms for each (None: no limit)."""
        if timeout_ms is not None:
            _whole('timeout_ms', timeout_ms, 1)
        return self._hand_out(self._blocks, timeout_ms)

    def _hand_out(self, make, *args):
        # The check and the hand-out, one thread at a time. Not `with self._lock`: from CPython 3.14 on, a with
        # statement calls __enter__ before its handler is in place, so an interrupt that arrives as that call
        # returns skips the __exit__ and leaves the lock taken, and every later reader waits on it for good.
        # The lock is taken inside the try instead, by _impl.land: once it is taken, `held` says so before an
        # interrupt can arrive, and the finally gives it back.
        held = []
        try:
            _impl.land(held, _ACQUIRE, self._lock)
            self._free()
            self.ended = None
            reader = make(*args)
            self._reader = weakref.ref(reader)
        finally:
            if held:
                self._lock.release()
        return reader

    def _frames(self, max_frames, timeout_ms):
        # Per frame, the work is C code: the list iterator, and islice for a bound. Python runs once per block.
        left = max_frames
        while True:
            it = self._next_frames(timeout_ms)
            if it is None:
                return
            if left is None:
                yield from it
                continue
            before = length_hint(it)
            yield from islice(it, left)
            left -= before - length_hint(it)
            if not left:
                self.ended = 'max_frames'
                return

    def _blocks(self, timeout_ms):
        while True:
            block = self._next_block(timeout_ms)
            if block is None:
                return
            self._cur = (block.seq, None, block.frames)
            yield block

    def _next_frames(self, timeout_ms):
        """The iterator the next frames come from: what is left of the block handed out last, or the frames of
        the next block. None when the read ends (self.ended says why)."""
        cur, held = self._cur, self._ring.held
        if (held is not None and cur is not None and cur[0] == held.seq and cur[1] is not None
                and length_hint(cur[1]) and not self._ring.stopped):
            return cur[1]
        block = self._next_block(timeout_ms)
        if block is None:
            return None
        it = iter(self._make(block._lease, block.base, self._ring.block_bytes, 0, block.frames, self._cls))
        self._cur = (block.seq, it, length_hint(it))
        return it

    def _next_block(self, timeout_ms):
        """The next block to hand out: one the ring holds and nobody was handed yet (an interrupt came between
        its lease and its hand-over), else the next closed one, once the one handed out last is given back."""
        ring = self._ring
        if ring.stopped:
            self.ended = 'interrupted'
            return None
        held = ring.held
        if held is not None:
            cur = self._cur
            if cur is None or cur[0] != held.seq:
                return held
            self._settle()
        return _wait(ring, self, timeout_ms)

    def _settle(self):
        """Give the held block back, counting as returned the frames that were handed out of it."""
        held = self._ring.held
        if held is None:
            return
        cur = self._cur
        if cur is None or cur[0] != held.seq:
            taken = 0                                   # never handed out
        elif cur[1] is None:
            taken = None                                # lent whole, as a block
        else:
            taken = cur[2] - length_hint(cur[1])
        self._ring.release(taken=taken)

    # ---- the rest ---------------------------------------------------------------------------------------

    def stop(self):
        """End the stream for good: the read in progress ends at its next block or wait, and every later read
        ends at once (ended "interrupted"); close() still returns the report. Safe from a signal handler or
        another thread: it sets a flag."""
        self._ring.stop()

    def _report_now(self, ended):
        return CaptureReport.of(self._ring, ended, (self._clock() - self._started) // _NS_PER_MS, None, None, None,
                                self._store, self._engine)

    def stats(self):
        """The CaptureReport so far: the kernel's counts now, and the blocks given back so far. Its cut and
        malformed are None, so its to_json() is not the catalog's CaptureReport: no op may return it."""
        self._ring.stats()
        return self._report_now(self.ended)

    def close(self):
        """Stop the kernel, count, let everything go; returns the CaptureReport (the same one when called
        again; cut and malformed None, so not the catalog's document). Raises ViewHeld when a slice of a lent
        block is still alive; everything is closed even then, and the ViewHeld carries the report (.report)."""
        if self._report is not None:
            return self._report
        reader = self._reader() if self._reader is not None else None
        if reader is not None and reader.gi_frame is not None:
            if reader.gi_running:
                raise CaptureError('busy', 'the capture is being read right now; stop() the read, then close')
            reader.close()              # a reader still alive ends here: it hands out nothing more
        try:
            self._settle()
        except ViewHeld:
            pass                        # the close below counts the block as it was handed and reports the pin
        try:
            self._ring.close()
        except ViewHeld as error:
            # the ring raises ViewHeld only when every step of its close is done: the counts are final, and
            # the caller gets them now, not only from a second close()
            self._report = self._report_now(self.ended or 'interrupted')
            error.report = self._report
            raise
        if self._report is None:
            self._report = self._report_now(self.ended or 'interrupted')
        return self._report


# A loop never sits directly inside a block that has to clean up. CPython 3.12 leaves the closing jump of a
# `while` loop outside the handlers of the `try` block around it, and an interrupt that arrives at that jump
# would pass them by. So each loop is a function of its own, and the call to it is what the block holds.

def _read(ring, make, cls, frames, max_frames, deadline, clock):
    """Frames of the ring into the list `frames` until it holds max_frames or the deadline passes; returns
    which."""
    while True:
        left = deadline - clock()
        if left <= 0:
            return 'timeout'
        block = ring.next(-(-left // _NS_PER_MS))
        if block is None:
            if ring.ended:
                return ring.ended                               # iface_down
            continue                                            # nothing came: look at the deadline again
        got = make(block._lease, block.base, ring.block_bytes, 0, max_frames - len(frames), cls)
        frames += got
        if len(frames) >= max_frames:
            ring.release(taken=len(got))                        # the rest of this block was stored and is unread
            return 'max_frames'


def _wait(ring, cap, timeout_ms):
    """The next closed block of the ring, or None when the read ends (cap.ended says why)."""
    while True:
        block = ring.next(_IDLE_WAIT_MS if timeout_ms is None else timeout_ms)
        if block is not None:
            return block
        if ring.stopped:
            cap.ended = 'interrupted'
            return None
        if ring.ended:
            cap.ended = ring.ended                      # iface_down
            return None
        if timeout_ms is not None:
            cap.ended = 'timeout'
            return None


def _write_all(fd, data):
    left = memoryview(data)
    while left:
        left = left[os.write(fd, left):]


def _fill(ring, fd, write, kind, max_frames, max_bytes, deadline, clock, path, held):
    """Blocks of the ring into the file until a bound is reached; returns which. held[0] is what the file
    holds, replaced in one store per block."""
    while True:
        if deadline is None:
            wait = _IDLE_WAIT_MS
        else:
            wait = -(-(deadline - clock()) // _NS_PER_MS)
            if wait <= 0:
                return 'duration'
        block = ring.next(wait)
        if block is None:
            if ring.ended:
                return ring.ended                               # iface_down
            continue                                            # nothing came: look at the bounds again
        size, frames, cut, malformed = held[0][:4]
        quiet, quiet_ampdu = held[0][6:8]
        limit = block.frames if max_frames is None else min(block.frames, max_frames - frames)
        room = _NO_LIMIT if max_bytes is None else max_bytes - size
        try:
            n, nbytes, more_cut, more_malformed, more_quiet, more_quiet_ampdu = write(
                fd, block._lease, block.base, ring.block_bytes, kind, limit, room)
        except OSError as error:
            raise _write_failed(error, path, frames, size) from None
        held[0] = (size + nbytes, frames + n, cut + more_cut, malformed + more_malformed, block.seq, n,
                   quiet + more_quiet, quiet_ampdu + more_quiet_ampdu)
        if n < block.frames:
            return 'max_frames' if n == limit else 'max_bytes'
        if max_frames is not None and frames + n >= max_frames:
            return 'max_frames'


def _settle(files, ring, state):
    """Make the file and the ring say what `state` says: cut the file back to the records that were counted,
    and count of the held block the frames that are in the file."""
    files.truncate(state[0])
    held = ring.held
    if held is not None:
        ring.release(taken=state[5] if held.seq == state[4] else 0)


def _abandon(ring):
    try:
        ring.close(drain=False)                 # stop the kernel, free everything, count nothing
    except Exception:
        pass                                    # the first error is the one to report


def _quietly(call, *args):
    try:
        call(*args)
    except Exception:
        pass


def _exists(path):
    return CaptureError('invalid_argument', '%s exists; a capture never overwrites a file' % path,
                        hint='give a path that does not exist, or remove the file first')


def _file_error(error, path):
    if isinstance(error, FileExistsError):
        return _exists(path)
    text = error.strerror or str(error)
    if isinstance(error, (FileNotFoundError, NotADirectoryError, IsADirectoryError)):
        return CaptureError('invalid_argument', 'cannot create %s: %s' % (path, text), errno=error.errno,
                            hint='the directory of path must exist')
    if isinstance(error, PermissionError) or error.errno == errno.EROFS:
        return CaptureError('permission', 'cannot create %s: %s' % (path, text), errno=error.errno,
                            hint='give a path in a directory this process may write to')
    return CaptureError('kernel', 'cannot write %s: %s' % (path, text), errno=error.errno)


def _write_failed(error, path, frames, size):
    return CaptureError('kernel', 'writing %s failed: %s; the capture stopped, and the file is whole up to its '
                        'first %d frames (%d bytes)' % (path, error.strerror or error, frames, size),
                        errno=error.errno,
                        hint='the file holds %d frames in %d bytes and can be read as it is' % (frames, size))


def _kernel(error):
    return CaptureError('kernel', 'the capture socket failed: %s' % (error.strerror or error), errno=error.errno)
