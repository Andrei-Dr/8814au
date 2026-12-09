# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The capture engine: in-process AF_PACKET capture for monitor interfaces of this driver.

sample() reads a bounded number of frames and reports what the kernel stored, dropped and left unread.
engine_info() says which implementation serves a capture (the optional C helper or pure Python); it opens no
socket.
"""
from ._impl import engine_info
from .session import sample

__all__ = ['engine_info', 'sample']
