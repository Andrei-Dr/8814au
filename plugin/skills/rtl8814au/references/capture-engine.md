<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
# Capture engine

Which code read and parsed captured frames (`capture_engine`, `c_extension`, `parser`), and when that matters.

Parent skill: rtl8814au

The SDK reads radiotap with one rule, in Python, written for exactly the headers this driver builds. The first
8 bytes of a header name its layout; the rule runs once per layout and is remembered, so each frame costs a
lookup and one unpack, and a field is decoded only when read. An optional compiled helper, built for the
CPython stable ABI (one wheel per architecture serves every Python from 3.11 on), reads the capture ring,
writes files and applies the offsets the rule computed; it has no radiotap rule of its own. Installing from
source builds the helper only when a compiler is there; without one the install still succeeds and Python does
all of it.

`driver.identity` and `monitor.profile` carry `capture_engine`, and the capture report of `monitor.sample`
carries the same object as `capture.engine`:

- `c_extension`: `present`, `absent`, or `present-but-disabled` (installed, and turned off with
  `RTL8814AU_FORCE_PY=1`); `c_extension_version` is the helper's version, `null` without one;
- `parser`: `c` or `python`, the code that applied the radiotap rule's offsets;
- `harvest` and `writer`: `c` or `python`, the code that read the capture ring and the code that wrote output.

When it matters to you:

- **Never for correctness.** Both paths return the same fields for the same bytes; the SDK's own tests hold
  them to it on the driver's reference headers and a shared fuzz corpus. Do not branch on `parser` to decide
  how to read a frame.
- **For cost.** The compiled helper is the fast path for high frame rates on slow hosts. With `c_extension:
  absent` the SDK still works and reads every frame, at a higher CPU cost per frame. On a slow host at a high
  frame rate, `c_extension` other than `present` is the first thing to check when the kernel reports drops; say
  which code served when you report them.
- **In bug reports.** Include the whole `capture_engine` object with any report about captured data.

The fallback is always the SDK's own Python code. Third-party libraries (scapy, dpkt) are never the fallback
and never sit inside the core. Optional adapters for them live in `rtl8814au.ext.scapy` and
`rtl8814au.ext.dpkt` (install the extra `rtl8814au[scapy]` or `rtl8814au[dpkt]`): sample with `payload: true`,
pass the sample to `to_scapy` or `to_dpkt`, and pass packets to `to_inject` for the hex frames `monitor.inject`
takes. dpkt cannot write a frame back faithfully, so `to_inject` sends the bytes `to_dpkt` kept; scapy writes
what it reads. Kismet and Wireshark open the pcapng `monitor.capture` writes
([capturing-frames.md](capturing-frames.md)).
