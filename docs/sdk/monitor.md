<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->

# Monitor mode: the capture profile, fcsfail and sampling

Two ops cover monitor mode in v1: `monitor.profile` says what a monitor interface of this build delivers, and
`monitor.sample` reads a bounded number of frames from one. Their exact fields are in
[docs/API.md](../API.md) (`MonitorProfile`, `Sample`). Setting an interface up for monitoring is in
[quickstart.md](quickstart.md).

## Declared equals delivered

A capture is only as good as what the reader knows about it. The SDK states, before a single frame is read,
which fields this build fills always, which only under a condition, and which never, and every sampled frame
carries a field as `null` when its radiotap header did not carry it. A missing value is never reported as 0.

## monitor.profile

```sh
python -m rtl8814au monitor.profile --args '{"ifname": "wlan1"}'
```

- `flags`: per monitor flag, `honored` (the driver reads it), `accepted_ignored` (cfg80211 accepts it, the
  driver does not read it: setting it does nothing), `refused` (the kernel rejects it) or `unknown` (the module
  reports no `rtw_api`, so the SDK cannot tell). AGENTS.md explains why `accepted_ignored` exists and what it
  means for `fcsfail`.
- `capture_engine`: which capture code this process runs (see "Which code served" below).
- `active`: which honored flags are in effect right now, per interface. nl80211 never reports monitor flags
  back, so the SDK reads them from the driver's own state gauges (`mon_fcsfail_if` for the adapter's interface,
  `mon_fcsfail_vif` for its monitor vif, both in the adapter interface's ethtool statistics, because the vif has
  none of its own). Where the module has no such gauge, the value is `unknown`, never a guess.
- `radiotap_rx`: the keys of a sampled frame's `rtap` (`freq`, `signal_dbm`, `chains`, `mcs`, `vht`, `ampdu_ref`,
  `rate_kbps`, ...) that this build fills `always`, under a `conditional` (each with the driver's condition for
  writing the radiotap field behind it) or `never`. They are the same names a sample uses, so a profile can be
  checked against frames key by key.
- `radiotap_tx`: the radiotap fields the driver reads on injected frames; any other field is ignored by the
  driver. The SDK does not inject in v1.
- `tx_status` and `tsft`: `present` or `absent`, from this SDK's description of the build: whether the driver
  reports a per-frame transmit status, and whether it writes a TSF timestamp.
- A module this SDK cannot describe (it reports no `rtw_api`, or one of another MAJOR): `radiotap_rx` and
  `radiotap_tx` are null and `tx_status` and `tsft` `unknown`, with a warning that says why. The SDK never
  states another build's fields as facts.

## fcsfail

With `fcsfail` set, the interface also delivers frames that failed the FCS check, marked bad in the radiotap
flags (`fcs_ok: false` in a sampled frame). Without it, those frames are dropped before they reach the host.
The rules the driver follows, the same as mainline drivers:

- the flags given to `iface.set_monitor_flags` replace the old ones, and `[]` clears them;
- an interface that becomes a monitor interface starts without flags;
- the adapter's interface and its monitor vif each keep their own `fcsfail`: setting it on one does not change
  what the other delivers.

`iface.set_monitor_flags` with `fcsfail` is refused with `unsupported` (nothing is sent) when the flag is
`accepted_ignored` or `unknown` in the profile, so the call never succeeds without effect. Clearing the flags
with `[]` is always allowed.

## monitor.sample

```sh
python -m rtl8814au monitor.sample --args '{"ifname": "wlan1", "max_frames": 50, "wait_ms": 3000}'
```

A bounded read from an AF_PACKET socket opened in the calling process (no `tcpdump`, `tshark` or Kismet
behind it). It returns when `max_frames` frames have arrived or `wait_ms` has passed, and says which. Each
frame has:

- `ts_ns` and `ts_source: "kernel-rx"`: the kernel's receive time in nanoseconds. This is host time, not the
  adapter's TSF;
- `len` and `cap_len`: the frame's length on the interface (radiotap header and 802.11 frame, with the FCS when
  `fcs_included`) and how much of it the sample kept. Without `payload`, the kernel cuts each frame after its
  radiotap header, so `cap_len` < `len` is normal there and never means a short frame;
- `rtap`: the radiotap fields this driver writes, parsed by the SDK's own parser for exactly this driver's
  layout (frequency and band, flags, FCS state, the rate in kbit/s or MCS/VHT with bandwidth, signal and
  per-chain signal, the A-MPDU reference). Every key is always there; a field the header did not carry is
  `null`. A header that does not parse gives `rtap: null` with `rtap_error`, and the frame is still returned;
- with `"payload": true`, also `rtap_raw` and `dot11` (the radiotap header and the 802.11 frame as delivered,
  in hex) and `fcs_len` (0 or 4), to hand to any other parser.

`capture`, the sample's report, says how it ended (`max_frames`, `timeout`, `iface_down`, `interrupted`), how many
frames the kernel stored in the ring and how many it dropped because the ring was full (the socket's own
counters), how many were returned and how many stayed unread, and whether those numbers add up (`accounting`:
`exact` or `inexact`, never adjusted). So a short sample can be told apart from a lossy one. `capture.engine`
says which capture code served.

## Which code served

The SDK has one radiotap rule, in Python, run once per header layout (the first 8 bytes of the header name it) and
remembered; a frame then costs a lookup and one unpack, and a field is decoded only when it is read. An optional
compiled helper built for the CPython stable ABI (one wheel per architecture serves every Python from 3.11 on)
reads the capture ring, writes files and applies the rule's offsets; it holds no radiotap rule of its own. Installing from source builds the helper only
when a compiler is there; without one the install still succeeds and Python does all of it. Both
return the same fields for the same bytes (the SDK's tests compare them on the driver's reference headers and a
fuzz corpus), so the choice changes CPU cost, never the data. The engine object (`capture_engine` in
`driver.identity` and `monitor.profile`, `capture.engine` in a sample) says what this process runs: `c_extension` is `present`,
`absent` or `present-but-disabled` (turned off with `RTL8814AU_FORCE_PY=1`), with `c_extension_version`;
`parser`, `harvest` (reading the capture ring) and `writer` are each `c` or `python`. On a slow host at a high frame rate, `c_extension` other than `present`
is the first thing to check when the kernel reports drops.

The fallback is the SDK's own Python code. scapy and dpkt are not fallbacks: they are optional adapters
for decoding frame bodies, outside the core.

What to expect in the data:

- Control frames (ACK, CTS, RTS) are shorter than the 24-byte header of other frames. They are complete
  frames, not truncated ones.
- Signal, rate and bandwidth come from the PHY status of a reception, which not every frame has (inside an
  A-MPDU, for one); a frame without it carries these fields as `null`. `monitor.profile` lists them as
  conditional.
- The frequency of every frame is the channel the interface was on when it received the frame. With the
  adapter alone in monitor mode it equals `iface.info`'s frequency; while another interface of the adapter is a
  station or a scan runs, they can legitimately differ.

## Next to other capture tools

A capture does not control the radio, so `tcpdump`, Wireshark or Kismet can capture from the same interface
while the SDK samples or watches counters. Channel, type and flags take one controller: see "Who owns the
radio" in AGENTS.md. `counters.read` in a loop is the cheap way to watch an adapter that another tool is capturing
on: each counter carries its kind, scope, unit and domain from `api/counters.json`, and `domain` reads the
counters of one domain (the file's `vocabulary.domain` lists them) at a time, for example the drops of one layer.

Filters for those tools on Debian 11 or Raspberry Pi OS 11 (libpcap 1.10.0) need one care: see "Capturing frames"
in AGENTS.md.
