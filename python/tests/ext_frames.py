# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Recorded-shape frames for the adapter tests, and the rule that an adapter test is never skipped when it can run.

The frames are what a monitor capture holds: a radiotap header, then an 802.11 frame, with the FCS after it when
the header's flags say so. Addresses are 02:00:00:00:xx:xx; nothing here came from a network.
"""
import importlib
import importlib.util
import os
import struct
import zlib

import pytest

from rtl8814au._capture.frame import PyFrame

STA = bytes.fromhex('020000000001')
AP = bytes.fromhex('020000000002')
BCAST = b'\xff' * 6

# a beacon: management subtype 8, then timestamp, interval, capabilities and the SSID and rates elements
BEACON = (struct.pack('<H H', 0x0080, 0) + BCAST + AP + AP + struct.pack('<H', 0x0010)
          + struct.pack('<QHH', 123456, 100, 0x0401) + b'\x00\x03lab' + b'\x01\x04\x82\x84\x8b\x96')
# a data frame to the AP (to-DS), four bytes of body
DATA = struct.pack('<HH', 0x0108, 0x013a) + AP + STA + AP + struct.pack('<H', 0x0020) + b'ping'
# an ACK-length frame: the shortest monitor.inject takes
ACK = struct.pack('<HH', 0x00d4, 0) + STA


def rtap_plain():
    """flags (none set) and rate 6 Mb/s: 10 bytes."""
    return struct.pack('<BBHIBB', 0, 0, 10, (1 << 1) | (1 << 2), 0, 12)


def rtap_fcs():
    """TSFT and flags with the FCS-included bit: 17 bytes."""
    return struct.pack('<BBHIQB', 0, 0, 17, (1 << 0) | (1 << 1), 987654321, 0x10)


def with_fcs(dot11):
    return dot11 + struct.pack('<I', zlib.crc32(dot11))


def frame(data, ts_ns):
    f = PyFrame()
    f.ts_ns, f.len, f.cap_len, f.data = ts_ns, len(data), len(data), data
    return f


def recorded():
    """Three frames: a beacon without FCS, a data frame with FCS, an ACK without. [(Frame, dot11 without FCS)]"""
    return [(frame(rtap_plain() + BEACON, 1700000000123456789), BEACON),
            (frame(rtap_fcs() + with_fcs(DATA), 1700000001000000001), DATA),
            (frame(rtap_plain() + ACK, 1700000002000000000), ACK)]


def library(name):
    """The adapter's library, for a test. Importable means the test runs: a failing import of an installed library
    fails the test instead of skipping it, and RTL8814AU_REQUIRE_EXT=1 (the gate sets it) turns an absent one
    into a failure too. Only an absent library with neither skips."""
    if os.environ.get('RTL8814AU_REQUIRE_EXT') or importlib.util.find_spec(name) is not None:
        return importlib.import_module(name)
    pytest.skip('%s is not installed (pip install "rtl8814au[%s]")' % (name, name), allow_module_level=True)
