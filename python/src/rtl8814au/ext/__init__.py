# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Optional adapters between the SDK's frames and third-party packet libraries.

rtl8814au.ext.scapy and rtl8814au.ext.dpkt each import their library, and nothing else does: the core never
imports either. Install the one you use with the matching extra: pip install "rtl8814au[scapy]" or
"rtl8814au[dpkt]". They are not ops and register none.
"""
