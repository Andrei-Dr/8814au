# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""dpkt adapter: captured frames to dpkt radiotap packets and back to what monitor.inject takes.

    from rtl8814au.ext.dpkt import to_dpkt, to_inject
    packets = to_dpkt(sample)                   # dpkt.radiotap.Radiotap, .data the 802.11 frame
    hexes = to_inject(packets)                  # hex 802.11 frames for monitor.inject

Needs dpkt: pip install "rtl8814au[dpkt]". dpkt has no clock on a packet: to_dpkt(source, with_ts=True) answers
(ts_ns, packet) pairs.
"""
try:
    import dpkt
except ImportError:
    raise ImportError('rtl8814au.ext.dpkt needs dpkt: pip install "rtl8814au[dpkt]"') from None

from .. import _inject
from ..errors import CaptureError
from ._source import inject_hex, wire_frames

__all__ = ['to_dpkt', 'to_inject']


def to_dpkt(source, with_ts=False):
    """One dpkt.radiotap.Radiotap per frame of SOURCE (a sample, a frame, payload=true dicts or a list of
    them), in capture order. A frame dpkt cannot unpack is invalid_argument naming its index."""
    out = []
    for i, (ts_ns, data) in enumerate(wire_frames(source)):
        try:
            packet = dpkt.radiotap.Radiotap(data)
        except (dpkt.UnpackError, dpkt.NeedData) as error:
            raise CaptureError('invalid_argument', 'frame %d: dpkt cannot unpack it: %s' % (i, error)) from None
        out.append((ts_ns, packet) if with_ts else packet)
    return out


def _dot11(packet):
    if isinstance(packet, dpkt.radiotap.Radiotap):
        return _inject.strip_radiotap(bytes(packet))
    if isinstance(packet, dpkt.ieee80211.IEEE80211):
        return bytes(packet)
    raise CaptureError('invalid_argument', 'a dpkt packet for injection is Radiotap or IEEE80211, not %s'
                       % packet.__class__.__name__)


def to_inject(packets):
    """The hex frames monitor.inject takes for PACKETS (one dpkt packet or a list): the radiotap header and the
    FCS removed, as inject asks (the hardware appends its own)."""
    if not isinstance(packets, (list, tuple)):
        packets = [packets]
    return inject_hex([_dot11(p) for p in packets])
