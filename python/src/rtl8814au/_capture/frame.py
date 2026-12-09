# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""What a capture hands out: blocks of the ring, and the frames in them."""
from ..errors import CaptureError


class Block(object):
    """One closed block of the ring. It is the consumer's from the moment it is handed out until the capture
    moves on to the next one; after that nothing taken from it can be read.

    seq           the kernel's sequence number of the block (they rise by 1)
    frames        frames in the block
    used          bytes of the block in use
    timed_out     closed by the retire timer, not because it was full
    losing        the kernel dropped frames since the counters were last read
    ts_first_ns, ts_last_ns   when its first and last frame reached the socket
    lost_before   frames the kernel is known to have dropped since the previous block was handed out (its
                  count carries no time: the first block read after a drop reports all that is known)
    """
    __slots__ = ('seq', 'frames', 'used', 'timed_out', 'losing', 'ts_first_ns', 'ts_last_ns', 'lost_before',
                 'base', 'lease', '_views')

    def __init__(self, seq, frames, used, timed_out, losing, ts_first_ns, ts_last_ns, lost_before, base, lease,
                 views):
        self.seq = seq
        self.frames = frames
        self.used = used
        self.timed_out = timed_out
        self.losing = losing
        self.ts_first_ns = ts_first_ns
        self.ts_last_ns = ts_last_ns
        self.lost_before = lost_before
        self.base = base                # where the block starts in the ring
        self.lease = lease              # the engine's own view of the whole ring; never handed to a consumer
        self._views = views             # every view handed out, so the release can end each one

    def view(self):
        """The block's used bytes, read-only, without a copy. Valid until the block is released: any read
        after that raises ValueError, and a slice kept past the release is refused there (ViewHeld)."""
        if self._views is None:
            raise CaptureError('unsupported', 'zero-copy views need CPython with its reference counts; copy '
                               'the bytes instead')
        try:
            # recorded before it is returned, so that no view exists that the release does not know
            self._views.append(self.lease[self.base:self.base + self.used].toreadonly())
        except ValueError:
            raise CaptureError('invalid_argument', 'block %d was released; its bytes can no longer be read'
                               % self.seq) from None
        return self._views[-1]
