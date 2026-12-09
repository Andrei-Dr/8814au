# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Captures from open to close: what an op or a script calls.

sample() is the bounded read behind monitor.sample: it opens a small ring, returns up to max_frames frames or
stops at its deadline, and closes everything it opened before it returns or raises. Its report says what the
kernel stored, what was returned and what was left, and whether those numbers add up.

capture() is the bounded capture into a file behind monitor.capture: frames go from the ring into a new pcap
or pcapng file, unparsed, until a duration, a frame count or a file size is reached. However it ends, the file
holds whole records and exactly the frames the result counts.
"""
import errno
import os
import time

from . import _impl, _py, bpf
from .backend import PacketBackend
from .frame import CaptureFile, CaptureReport, SampleResult
from .ring import Ring
from .. import pcap
from ..errors import CaptureError

__all__ = ['sample', 'capture']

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


def _sample(backend, max_frames, timeout_ms, payload, clock):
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
    return SampleResult(frames, CaptureReport.of(ring, ended, ran_ms,
                                                 sum(1 for frame in frames if frame.cap_len < frame.len),
                                                 sum(1 for frame in frames if frame.rtap is None),
                                                 None, store, engine), payload)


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
    if not isinstance(path, str) or not os.path.isabs(path) or '\0' in path:
        raise CaptureError('invalid_argument', 'path must be an absolute path, not %r' % (path,))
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
    if os.path.lexists(path):
        raise _exists(path)
    engine = _impl.engine_info()                # what serves this capture, as it is when the capture opens
    write = _impl.record_writer()
    # Everything this call opens is known to the handler below from the instruction it exists: the ring by
    # its name, the file by being in `made` (it lands there inside the call that creates it).
    ring = None
    made = []
    begun = False                               # the header is in the file: from here on the file is kept
    # What the file holds, replaced in one store when a block's records are in it: its size, its frames, how
    # many of them are cut or malformed, and which block the last store was for and how many of its frames
    # it took. A block whose write did not get that far is cut off the file again (_settle).
    held = [(len(header), 0, 0, 0, 0, 0)]
    try:
        try:
            ring = Ring(backend, program=program, clock=clock, **_CAPTURE_RING)
        except OSError as error:
            raise _kernel(error) from None
        # The file is made only now, with the ring open: a capture that cannot start leaves no file behind.
        # Mode "x": the call fails if anything is at that path.
        try:
            _impl.land(made, open, path, 'xb', 0)
            _write_all(made[0].fileno(), header)
        except OSError as error:
            raise _file_error(error, path) from None
        begun = True
        started = clock()
        deadline = None if duration_ms is None else started + duration_ms * _NS_PER_MS
        try:
            ended = _fill(ring, made[0].fileno(), write, kind, max_frames, max_bytes, deadline, clock, path, held)
        except KeyboardInterrupt:
            ended = 'interrupted'
        _settle(made[0], ring, held[0])
        ring.close()
        ran_ms = (clock() - started) // _NS_PER_MS
        try:
            made[0].close()
        except OSError as error:
            raise _write_failed(error, path, held[0][1], held[0][0]) from None
    except BaseException as error:
        if made:
            if begun:
                _quietly(_settle, made[0], ring, held[0])
            _quietly(made[0].close)
            if not begun:                       # the file is this call's own (mode "x" made it): take it away
                _quietly(os.unlink, path)
        if ring is not None:
            _abandon(ring)
        if isinstance(error, OSError) and not isinstance(error, CaptureError):
            raise _kernel(error) from None
        raise
    size, frames, cut, malformed = held[0][:4]
    report = CaptureReport.of(ring, ended, ran_ms, cut, malformed, None, 'full' if snaplen is None else snaplen,
                              engine)
    return CaptureFile(path, format, frames, size, report)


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
        limit = block.frames if max_frames is None else min(block.frames, max_frames - frames)
        room = _NO_LIMIT if max_bytes is None else max_bytes - size
        try:
            n, nbytes, more_cut, more_malformed = write(fd, block._lease, block.base, ring.block_bytes, kind,
                                                        limit, room)
        except OSError as error:
            raise _write_failed(error, path, frames, size) from None
        held[0] = (size + nbytes, frames + n, cut + more_cut, malformed + more_malformed, block.seq, n)
        if n < block.frames:
            return 'max_frames' if n == limit else 'max_bytes'
        if max_frames is not None and frames + n >= max_frames:
            return 'max_frames'


def _settle(out, ring, state):
    """Make the file and the ring say what `state` says: cut the file back to the records that were counted,
    and count of the held block the frames that are in the file."""
    os.ftruncate(out.fileno(), state[0])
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
