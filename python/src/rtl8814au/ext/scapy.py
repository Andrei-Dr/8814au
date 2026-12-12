# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""scapy adapter: captured frames to scapy packets and back to what monitor.inject takes.

    from rtl8814au.ext.scapy import to_scapy, to_inject
    packets = to_scapy(sample)                  # RadioTap packets, .time set from the capture clock
    hexes = to_inject(packets)                  # hex 802.11 frames for monitor.inject

Needs scapy: pip install "rtl8814au[scapy]".
"""
try:
    from scapy.layers.dot11 import Dot11, Dot11FCS, RadioTap
    from scapy.packet import Packet
    from scapy.utils import EDecimal
except ImportError:
    raise ImportError('rtl8814au.ext.scapy needs scapy: pip install "rtl8814au[scapy]"') from None

from .. import _inject
from ..errors import CaptureError
from ._source import inject_hex, wire_frames

__all__ = ['to_scapy', 'to_inject']


def to_scapy(source):
    """One RadioTap packet per frame of SOURCE (a sample, a frame, payload=true dicts or a list of them), in
    capture order. packet.time is the capture clock's seconds, exact to the nanosecond. scapy decodes the 802.11
    layers itself (Dot11FCS when the radiotap flags say the frame carries its FCS)."""
    out = []
    for ts_ns, data in wire_frames(source):
        packet = RadioTap(data)
        if ts_ns is not None:
            packet.time = EDecimal(ts_ns) / 1000000000
        out.append(packet)
    return out


def _dot11(packet):
    if not isinstance(packet, Packet):
        raise CaptureError('invalid_argument', '%r is not a scapy packet' % (packet,))
    if packet.haslayer(RadioTap):
        return _inject.strip_radiotap(bytes(packet[RadioTap]))
    if packet.haslayer(Dot11FCS):
        return bytes(packet[Dot11FCS])[:-4]
    if packet.haslayer(Dot11):
        return bytes(packet[Dot11])
    raise CaptureError('invalid_argument', 'a scapy packet for injection is RadioTap, Dot11 or Dot11FCS, not %s'
                       % packet.__class__.__name__)


def to_inject(packets):
    """The hex frames monitor.inject takes for PACKETS (one scapy packet or a list): the radiotap header and the
    FCS removed, as inject asks (the hardware appends its own)."""
    if not isinstance(packets, (list, tuple)):
        packets = [packets]
    return inject_hex([_dot11(p) for p in packets])
