# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""What the adapters read: the shapes in which a capture hands frames out, and the frame monitor.inject takes.

No third-party import here: both adapters share it.
"""
from .. import _inject
from ..errors import CaptureError

__all__ = ['wire_frames', 'inject_hex']


def _bad(text):
    return CaptureError('invalid_argument', text)


def _one(item):
    """(ts_ns or None, radiotap + 802.11 bytes) of one frame: a Frame, or its to_json(payload=True) dict."""
    if isinstance(item, dict):
        try:
            return item.get('ts_ns'), bytes.fromhex(item['rtap_raw']) + bytes.fromhex(item['dot11'])
        except KeyError:
            raise _bad('a frame dict has no rtap_raw/dot11: capture or sample with payload=true') from None
    try:
        return item.ts_ns, bytes(item.data)
    except AttributeError:
        raise _bad('%r is not a frame: a Frame, its payload=true dict, or a sample of them' % (item,)) from None


def wire_frames(source):
    """[(ts_ns or None, bytes)] of SOURCE: a SampleResult, a Sample dict (to_json), a Frame, a frame dict, or a
    list of those. The bytes are the frame as captured: radiotap header, then the 802.11 frame."""
    if isinstance(source, dict) and 'frames' in source:
        source = source['frames']
    elif hasattr(source, 'frames') and not hasattr(source, 'data'):
        source = source.frames
    if isinstance(source, dict) or hasattr(source, 'data'):
        return [_one(source)]
    return [_one(item) for item in source]


def inject_hex(frames):
    """The hex text monitor.inject takes for each of FRAMES: bytes of 802.11 with no radiotap header and no FCS."""
    out = []
    for f in frames:
        if len(f) < _inject.MIN_FRAME_LEN:
            raise _bad('a frame of %d bytes is shorter than an ACK (%d)' % (len(f), _inject.MIN_FRAME_LEN))
        out.append(bytes(f).hex())
    return out
