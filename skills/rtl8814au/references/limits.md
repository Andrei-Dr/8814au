<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
# Limits of v1

What the SDK does not do in this release, and what to use instead.

Parent skill: rtl8814au

- Associate, authenticate, run an access point, handle keys or EAPOL: that is wpa_supplicant's and hostapd's
  job.
- Scan, list stations or set power save (planned).
- Transmit or inject frames (planned; no v1 op is `transmit`).
- Capture to a file: `monitor.capture` writes pcap or pcapng with radiotap, bounded by duration, frame count and bytes ([capturing-frames.md](capturing-frames.md)); `monitor.sample` returns frames in the answer
  or capture with another tool next to the SDK ([capturing-frames.md](capturing-frames.md)).
- Stream frames to a program: there is no public API for it.
- Load or unload the module, or write modprobe configuration.
- Serve HTTP, or support adapters of other drivers (`not_our_driver`).
- Decode frame bodies: the core stops at the radiotap and 802.11 headers. The optional adapters
  `rtl8814au.ext.scapy` and `rtl8814au.ext.dpkt` (extras `rtl8814au[scapy]`, `rtl8814au[dpkt]`) turn a sample made
  with `payload: true` into packets and back into `monitor.inject` frames ([capture-engine.md](capture-engine.md)).

Never fill a gap by shelling out to `iw`, `iwconfig`, `iwpriv` or `ethtool`, or by reading
`/proc/net/rtl8814au` ([ownership.md](ownership.md)).
