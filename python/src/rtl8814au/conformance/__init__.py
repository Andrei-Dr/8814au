# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Conformance of the SDK against a real adapter: one case module per op, checked against the kernel's own files.

Run `python -m rtl8814au conformance --json --candidate-ko <the .ko under test>`
(or `python -m rtl8814au.conformance ...`) on a machine with the adapter. The
runner calls no external binary; a second oracle (iw and ethtool text) belongs
to whoever runs it on a rig.
"""
