# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""dpkt adapter: captured frames to dpkt radiotap packets and back to what monitor.inject takes.

    from rtl8814au.ext.dpkt import to_dpkt, to_inject
    packets = to_dpkt(sample)                   # dpkt.radiotap.Radiotap, .data the 802.11 frame
    hexes = to_inject(packets)                  # hex 802.11 frames for monitor.inject

Needs dpkt: pip install "rtl8814au[dpkt]". dpkt has no clock on a packet: to_dpkt(source, with_ts=True) answers
(ts_ns, packet) pairs.

dpkt cannot write a frame back faithfully: bytes(packet) drops the radiotap fields and the 802.11 bodies it does
not model. So to_dpkt keeps the captured bytes on each packet as .raw (and on packet.data as the 802.11 frame
without its FCS), and to_inject reads those. A packet without .raw is refused, and changing a field does not
change .raw: to alter a frame, edit its bytes, or use the scapy adapter, which writes what it reads.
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
        packet.raw = data
        packet.data.raw = _inject.strip_radiotap(data)
        out.append((ts_ns, packet) if with_ts else packet)
    return out


def _dot11(packet):
    if not isinstance(packet, (dpkt.radiotap.Radiotap, dpkt.ieee80211.IEEE80211)):
        raise CaptureError('invalid_argument', 'a dpkt packet for injection is Radiotap or IEEE80211, not %s'
                           % packet.__class__.__name__)
    raw = getattr(packet, 'raw', None)
    if raw is None:
        raise CaptureError('invalid_argument', 'a dpkt %s without .raw cannot be written back faithfully: take it '
                           'from to_dpkt, or use rtl8814au.ext.scapy' % packet.__class__.__name__)
    if isinstance(packet, dpkt.radiotap.Radiotap):
        return _inject.strip_radiotap(raw)
    return bytes(raw)


def to_inject(packets):
    """The hex frames monitor.inject takes for PACKETS (one dpkt packet or a list) from to_dpkt: the radiotap
    header and the FCS removed, as inject asks (the hardware appends its own)."""
    if not isinstance(packets, (list, tuple)):
        packets = [packets]
    return inject_hex([_dot11(p) for p in packets])
