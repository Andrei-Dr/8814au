# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The capture engine: in-process AF_PACKET capture for monitor interfaces of this driver.

sample() reads a bounded number of frames and reports what the kernel stored, dropped and left unread;
capture() writes frames into a new pcap or pcapng file until a bound is reached, with the same report.
engine_info() says which implementation serves a capture (the optional C helper or pure Python), and
equivalence() whether the two agree on this box; neither opens a socket. open() starts a capture that runs
until it is closed, read as owned frames or as blocks of the ring.
"""
from ._impl import engine_info, equivalence
from .session import capture, sample
from .session import stream as open  # noqa: A001 (the capture package's own open)

__all__ = ['capture', 'engine_info', 'equivalence', 'open', 'sample']
