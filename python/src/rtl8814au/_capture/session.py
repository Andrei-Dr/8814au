# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Captures from open to close: what an op or a script calls.

sample() is the bounded read behind monitor.sample: it opens a small ring, returns up to max_frames frames or
stops at its deadline, and closes everything it opened before it returns or raises. Its report says what the
kernel stored, what was returned and what was left, and whether those numbers add up.
"""
import time

from . import _impl, bpf
from .backend import PacketBackend
from .frame import CaptureReport, SampleResult
from .ring import Ring
from ..errors import CaptureError

__all__ = ['sample']

# The ring of a sample: 4 blocks of 64 KiB. A frame cut to its radiotap header takes at most 160 bytes of it,
# so one block holds about 400 of them; 25 ms is the longest a frame waits in a block that does not fill.
_SAMPLE_RING = dict(block_bytes=65536, blocks=4, retire_ms=25)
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
    try:
        ring = Ring(backend, program=bpf.capture_program(backend.linktype, store), clock=clock, **_SAMPLE_RING)
    except OSError as error:
        raise _kernel(error) from None
    started = clock()
    deadline = started + timeout_ms * _NS_PER_MS
    frames = []
    ended = None
    try:
        while ended is None:
            left = deadline - clock()
            if left <= 0:
                ended = 'timeout'
                break
            block = ring.next(-(-left // _NS_PER_MS))
            if block is None:
                ended = ring.ended                              # iface_down, or None: look at the deadline again
                continue
            got = make(block.lease, block.base, ring.block_bytes, 0, max_frames - len(frames), cls)
            frames += got
            if len(frames) >= max_frames:
                ring.release(taken=len(got))                    # the rest of this block was stored and is unread
                ended = 'max_frames'
        ring.close()
    except BaseException as error:
        try:
            ring.close(drain=False)                             # stop the kernel, free everything, count nothing
        except Exception:
            pass                                                # the first error is the one to report
        if isinstance(error, OSError):
            raise _kernel(error) from None
        raise
    return SampleResult(frames, CaptureReport.of(ring, ended, (clock() - started) // _NS_PER_MS, frames,
                                                 None, store, engine), payload)


def _kernel(error):
    return CaptureError('kernel', 'the capture socket failed: %s' % (error.strerror or error), errno=error.errno)
