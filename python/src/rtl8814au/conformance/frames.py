# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Frames heard on a monitor, cut and scrubbed at capture for a public fixture.

A frame is kept as its radiotap header and its 802.11 MAC header only: the
header's length comes from its frame control field (IEEE Std 802.11-2020
subclauses 9.2.4 and 9.3), and nothing after it is kept (no body, no FCS), so no
SSID, information element or payload of the air around the recorder can
reach a fixture. Every address field becomes 02:00:00:00:00:NN (an
individual address) or 03:00:00:00:00:NN (a group address), numbered in
order of first sight within one recording; the broadcast address stays.
A frame whose header this cannot size (an extension frame, a control
wrapper or extension, a protocol version other than 0) or whose radiotap
header carries a vendor namespace (opaque bytes) is dropped and counted.
tools/api-manifest/leakscan.py (rule C7) decodes the result independently.
"""
import struct

BROADCAST = b'\xff' * 6
# control frame subtypes whose header is one address (CTS, ACK) or two (BlockAckReq, BlockAck, PS-Poll, RTS,
# CF-End, CF-End+CF-Ack); 802.11-2020 9.3.1
CONTROL_LEN = {12: 10, 13: 10, 8: 16, 9: 16, 10: 16, 11: 16, 14: 16, 15: 16}
# radiotap: a present word's bit 31 says another word follows; bit 30 opens a vendor namespace
PRESENT_EXT, VENDOR_NS = 1 << 31, 1 << 30


def radiotap_len(data):
    """The radiotap header's length, or (None, reason) when the frame must be dropped."""
    if len(data) < 8 or data[0] != 0:
        return None, 'not radiotap version 0'
    n = struct.unpack_from('<H', data, 2)[0]
    off = 4
    while True:
        if off + 4 > min(n, len(data)):
            return None, 'radiotap present words overrun the header'
        word = struct.unpack_from('<I', data, off)[0]
        if word & VENDOR_NS:
            return None, 'radiotap vendor namespace'
        off += 4
        if not word & PRESENT_EXT:
            break
    if n > len(data):
        return None, 'radiotap length overruns the frame'
    return n, None


def header_len(fc):
    """The 802.11 MAC header's length for frame control FC (two bytes, little endian), or None."""
    if fc & 0x3:
        return None  # protocol version
    ftype, sub, flags = (fc >> 2) & 0x3, (fc >> 4) & 0xf, fc >> 8
    order = bool(flags & 0x80)
    if ftype == 0:  # management; +HTC when the order bit is set
        return 24 + (4 if order else 0)
    if ftype == 1:
        return CONTROL_LEN.get(sub)
    if ftype == 2:  # data: addr4 with ToDS and FromDS, QoS control, and HT control with QoS and the order bit
        qos = bool(sub & 0x8)
        return 24 + (6 if flags & 0x3 == 0x3 else 0) + (2 if qos else 0) + (4 if qos and order else 0)
    return None  # extension


def address_offsets(fc, hlen):
    """Where the address fields of a header of length HLEN start."""
    out = [4]
    if hlen >= 16:
        out.append(10)
    if (fc >> 2) & 0x3 != 1 and hlen >= 24:
        out.append(16)
        if (fc >> 2) & 0x3 == 2 and (fc >> 8) & 0x3 == 0x3:
            out.append(24)
    return out


class FrameScrubber(object):
    def __init__(self):
        self.addrs = {}
        self.counts = [0, 0]  # individual, group
        self.dropped = {}

    def _addr(self, a):
        if a == BROADCAST:
            return a
        if a not in self.addrs:
            group = a[0] & 1
            self.counts[group] += 1
            self.addrs[a] = (b'\x03' if group else b'\x02') + b'\x00\x00' + struct.pack('>I', self.counts[group])[1:]
        return self.addrs[a]

    def _drop(self, why):
        self.dropped[why] = self.dropped.get(why, 0) + 1
        return None

    def scrub(self, data):
        """The frame cut to radiotap + MAC header with its addresses replaced, or None (counted in dropped)."""
        rt, why = radiotap_len(data)
        if rt is None:
            return self._drop(why)
        if len(data) < rt + 2:
            return self._drop('no frame control')
        fc = struct.unpack_from('<H', data, rt)[0]
        hlen = header_len(fc)
        if hlen is None:
            return self._drop('a header this does not size')
        if len(data) < rt + hlen:
            return self._drop('shorter than its header')
        out = bytearray(data[:rt + hlen])
        for off in address_offsets(fc, hlen):
            out[rt + off:rt + off + 6] = self._addr(bytes(out[rt + off:rt + off + 6]))
        return bytes(out)
