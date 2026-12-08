# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The capture engine: in-process AF_PACKET capture for monitor interfaces of this driver.

engine_info() says which implementation serves a capture (the optional C helper or pure Python). It opens no
socket and imports nothing beyond this package.
"""
from ._impl import engine_info

__all__ = ['engine_info']
