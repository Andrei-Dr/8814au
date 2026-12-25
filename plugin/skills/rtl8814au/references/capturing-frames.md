<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
# Capturing frames

Reading frames with `monitor.sample`: what a frame and the capture report hold, and what the profile declares.

Parent skill: rtl8814au

One op reads frames in this release: `monitor.sample`, in the calling process (no tcpdump, tshark or Kismet
behind it), as a bounded read from an AF_PACKET socket. It needs `CAP_NET_RAW` and a monitor interface that is up (`wrong_state` otherwise, naming
`iface.set_type` or `link.set_state`), and returns a few frames in the result, to look at fields, bounded by
`max_frames` and `wait_ms`. Setting an interface up for monitoring: [examples-monitor.md](examples-monitor.md).

`monitor.capture` writes frames to a new pcap or pcapng file, its `path` (an existing file is refused);
`monitor.inject` and `monitor.exchange` send the frames of a `pcap` file when given one. Through a relay
(CLI: `python -m rtl8814au mcp --remote user@host`) the server runs on the relay's machine and only the ops run
on the radio host; every answer is the same. A path in an op's arguments names a file on the relay's machine:
`monitor.capture` writes its file there, and `monitor.inject` and `monitor.exchange` read their pcap there.
The SDK has no public API that streams frames to a program.

## Declared equals delivered

The SDK states, before a single frame is read, which fields this build fills always, which only under a
condition, and which never, and every sampled frame carries a field as `null` when its radiotap header did not
carry it. A missing value is never reported as 0. `monitor.profile` declares it:

- `radiotap_rx`: the keys of a sampled frame's `rtap` (`freq`, `signal_dbm`, `chains`, `mcs`, `vht`,
  `ampdu_ref`, `rate_kbps`, ...) that this build fills `always`, under a `conditional` (each with the driver's
  condition for writing the radiotap field behind it) or `never`; the same names a sample uses, so a profile can
  be checked against frames key by key;
- `radiotap_tx`: the radiotap fields the driver reads on injected frames; any other field is ignored by the
  driver. An injected frame goes out through the same channel access (CSMA/CA) as every other frame and carrier
  sense is never disabled, so an injected ACK lands whenever the medium allows, never at SIFS: fine for a tool
  that runs its own handshake, useless as an acknowledgment to a live AP;
- `tx_status` and `tsft`: `present` or `absent`: whether the driver reports a per-frame transmit status, and
  whether it writes a TSF timestamp;
- a module this SDK cannot describe (no `rtw_api`, or one of another MAJOR): `radiotap_rx` and `radiotap_tx` are
  null and `tx_status` and `tsft` `unknown`, with a warning that says why. The SDK never states another build's
  fields as facts.

## A sample

Op `monitor.sample`, args `{"ifname": "wlan1", "max_frames": 50, "wait_ms": 3000}`.

CLI:

```sh
python -m rtl8814au monitor.sample --args '{"ifname": "wlan1", "max_frames": 50, "wait_ms": 3000}'
```

It returns when `max_frames` frames have arrived or `wait_ms` has passed, and says which. Each frame has:

- `ts_ns` and `ts_source: "kernel-rx"`: the kernel's receive time in nanoseconds (host time, not the TSF);
- `len` and `cap_len`: the frame's length on the interface (radiotap header and 802.11 frame, with the FCS when
  `fcs_included`) and how much of it the sample kept. Without `payload`, the kernel cuts each frame after its
  radiotap header, so `cap_len` < `len` is normal there and never means a short frame;
- `rtap`: the radiotap fields this driver writes, parsed for exactly this driver's layout (frequency and band,
  flags, FCS state, the rate in kbit/s or MCS/VHT with bandwidth, signal and per-chain signal, the A-MPDU
  reference). Every key is always there; a field the header did not carry is `null`. A header that does not
  parse gives `rtap: null` with `rtap_error`, and the frame is still returned. A radiotap vendor namespace is
  no reason for that: the other keys read as without it, and two more keys read it (below);
- `rtap.quality`, with the module option `rtw_mon_phy_quality=1`: what the chip measured of the frame beyond its
  power. `valid` is the mask of the values that are measurements; every value whose bit is clear is `null`, never 0.
  `snr_db` is per receive path A to D and `evm_db` per spatial stream, in dB (steps of 0.5); `sig_evm_db` is the
  error vector magnitude of the signal field of a legacy OFDM frame, in dB; `cfo_short_khz` and `cfo_tail_khz` are
  the carrier frequency offset of paths A and B, estimated from the short training field and from the end of the
  frame, in kHz (steps of 312.5 / 128). A frame without a PHY status of its own has none of them (no CCK frame,
  and of an A-MPDU only the first MPDU); the key is `null` without the option;
- `rtap.vendor`: every other vendor namespace block of the header that this SDK does not decode,
  as a list of `oui` (`aa:bb:cc`), `sub_namespace`, `length` in bytes, `raw` (the first 64 bytes as hex) and
  `truncated` (the block is longer than that); `null` when there is none. A namespace whose header or
  length does not fit in the radiotap header gives `rtap_error: vendor_namespace`;
- with `"payload": true`, also `rtap_raw` and `dot11` (the radiotap header and the 802.11 frame as delivered,
  in hex) and `fcs_len` (0 or 4), to hand to any other parser.

`capture`, the report, says how it ended (`max_frames`, `timeout`, `iface_down`, `interrupted`), how many frames
the kernel stored in the ring and how many it dropped because the ring was full (`capture.kernel_dropped`), how
many were returned and how many stayed unread, and whether those numbers add up (`accounting`: `exact` or
`inexact`, never adjusted). So a short sample can be told apart from a lossy one. Read `capture.kernel_dropped` before trusting a frame count. Frames the interface
itself dropped before any capture socket saw them (its backlog full) are `capture.netdev_rx_dropped_delta`: the
interface's counter at the end minus at the start, so only the capture's window, `null` when unreadable.
How complete the capture was, by the chip's own count: with `rtw_mac_rx_counters=1` (a parameter settable at run
time) `capture.mac_received` is the frames the MAC received intact in the window, `capture.mac_fifo_dropped` those it
lost with its receive FIFO full, and `capture.completeness` is `kernel_stored / mac_received`, as measured (above 1
with the monitor flag `fcsfail`). Exact to one 2 s watchdog period at each end, and provisional until the MAC
counters' layout is confirmed on hardware. When it is `null`, `capture.completeness_unavailable` gives the code and
the reason (`not_read`: the parameter is 0 or the capture was too short); it is never a 0 for want of data.
`mac_received` is a lower bound: a watchdog period whose read failed, or that power save skipped, is in no MAC total,
so the figure can exceed 1 for that too; compare `capture.mac_reads` with the duration over 2 s. In MP mode or a
`DBG_RX_COUNTER_DUMP` build the counters are reset under the totals and the figure means nothing. The reads cost 19
control transfers on the command thread every 2 s, so leave the parameter at 0 when timing channel hops.
`capture.no_signal` counts the frames whose radiotap header carries no signal field: `ampdu` of them carry an
A-MPDU status (a first MPDU whose PHY status gave no bandwidth, and with `rtw_mon_ampdu_reuse=1` the MPDUs matched
to one), `unknown` the rest. At `rtw_mon_ampdu_reuse=0` `unknown` is mostly the later MPDUs of A-MPDUs: the hardware
gives a PHY status to the first MPDU only, and the driver does not guess which A-MPDU a later one belongs to.
`rtw_mon_ampdu_reuse=1` is the opt-in that groups them with their first MPDU and gives them its signal. `capture.engine` says
which code served ([capture-engine.md](capture-engine.md)).

What to expect in the data:

- Control frames (ACK, CTS, RTS) are shorter than the 24-byte header of other frames; they are complete.
- Signal, rate and bandwidth come from the PHY status of a reception, which not every frame has (inside an
  A-MPDU, for one); a frame without it carries these fields as `null` (`monitor.profile`: conditional).
- The frequency of every frame is the channel the interface was on when it received it. With the adapter alone
  in monitor mode it equals `iface.info`'s frequency; while another interface of the adapter is a station or a
  scan runs, they can legitimately differ.

## Next to other capture tools

A capture does not control the radio, so `tcpdump`, Wireshark or Kismet can capture from the same interface
while the SDK samples or watches counters; channel, type and flags take one controller
([ownership.md](ownership.md)).

To open what `monitor.capture` wrote: Wireshark opens the pcap or pcapng file directly, and Kismet reads it as a
`pcapfile` data source, `kismet -c capture.pcapng`. The frames carry radiotap headers (link type 127), which both
read.

`tcpdump` or `tshark` with libpcap 1.10.0 (Debian 11, Raspberry Pi OS 11) cannot compile a filter of the form
`type T subtype NAME`: `tcpdump 'type mgt subtype beacon'` stops with "unknown 802.11 type" and exit status 1
before it reads a frame (libpcap 1.10.1 fixed it). Write `subtype beacon` (or `type mgt and subtype beacon`),
and check a tool's exit status and stderr before trusting a count from it, or the failed filter reads as zero
frames. The SDK's own captures build their kernel filter themselves and never go through libpcap.
