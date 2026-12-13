# 8814au

**Linux Driver for USB WiFi Adapters based on the RTL8814AU Chipset**

[![license](https://img.shields.io/badge/license-GPL-brightgreen.svg)](LICENSE) ![kernel](https://img.shields.io/badge/kernel-5.4%2B-blue.svg) ![arch](https://img.shields.io/badge/arch-x86__64%20%7C%20arm%20%7C%20arm64-orange.svg) ![dkms](https://img.shields.io/badge/DKMS-supported-purple.svg)

Fork of [morrownr/8814au](https://github.com/morrownr/8814au) that works through the whole driver for correctness,
stability and performance: monitor mode and packet injection, the receive and transmit paths in station and access
point modes, counters and status reporting, and builds across kernels and distributions. Side by side with its base,
rtw88 and aircrack-ng's rtl8812au (below), it is the only one of the four that gets at least 99% of the frames it
accepts for injection on the air, sends them at the rate the radiotap header asks for, and does it at about 1% of the
CPU. The changes are tested on real hardware (kernel 6.1 on a Raspberry Pi 1 with an ALFA AWUS1900) unless marked
otherwise, with the numbers behind them, shortfalls included, below; [Known limitations](docs/limitations.md) says
which kernels the build is verified on.

## How it compares

The same ALFA AWUS1900 with four drivers in KVM guests over USB 3, mean of 3 interleaved rounds, measured on
2026-12-07 with this fork at `9cd3804` (pre-v1; the v1 module's own numbers are in
[The numbers behind it](#the-numbers-behind-it)). aircrack-ng v5.6.4.2 does not build on 6.18, so it ran on 6.14.11
and the other three on 6.18.67. Ranges, method and a bare-metal run against rtw88: [docs/comparison.md](docs/comparison.md).

| Metric | This fork | morrownr/8814au (its base) | rtw88 | aircrack-ng rtl8812au (6.14.11) |
|:---|:---|:---|:---|:---|
| CPU busy while injecting 100-byte frames, % of 4 vCPUs | 0.9 | 28.7 | 8.2 | 27.9 |
| Injected frames seen on the air, % of those the driver accepted (100 / 1500 bytes) | 99.3 / 99.0 | 73.3 / 20.0 | 99.5 / 99.7 | 97.9 / 19.8 |
| Frames sent at the 24 Mbit/s requested in the radiotap header, % | 100 in 3 runs | 0 (all at 6 Mbit/s) | 0 (all at 6 Mbit/s) | 100 in 3 runs |
| Monitor capture of a 10 s flood of 100-byte frames, frames received intact | 45,974 | not determined | 0 (no frames received) | 46,059 |
| Monitor mode on a set channel | 3 of 3 | 0 of 3 (reports no channel after the set) | 3 of 3 | 3 of 3 |
| Slowest of 10 reconnects, s | 4.5 | 10.8 | 4.6 | 9.6 |
| Kernel warnings | none in 3 runs | 1 in each run, when the monitor channel is set | none in 3 runs | 2 in each run, at unload |
| CPU per MB downloaded, core-ms | 5.0 | 5.3 | 9.2 | 3.8 |
| CPU per MB uploaded, core-ms | 1.2 | 1.1 | 4.4 | 1.2 |
| Ping idle, p99, ms | 4.2 | 3.8 | 11.8 | 3.8 |
| Association, s | 4.6 | 4.5 | 4.6 | 4.0 |
| Download, 20 s, MB/s | 67.3 | 68.5 | 63.1 | 66.8 |
| Download with a sha256 check (150 MB file), MB/s | 62.1 | 66.0 | 52.5 | 63.4 |
| Upload, 20 s, MB/s received by the server | 66.4 | 66.7 | 71.8 | 44.7 |

On every injection, monitor and stability row this fork leads or is level with the best of the other three, and
none of them does that. Where it does not lead in this table: the base and aircrack-ng have lower idle p99 pings
(3.8 against 4.2 ms), aircrack-ng associates faster (4.0 against 4.6 s) and uses less CPU per MB downloaded (on its
other kernel), rtw88 uploads more, and this fork and the base are level in throughput within the rounds' ranges, with
the base's means higher. A difference smaller than the ranges is not a difference; the base's capture cell is open
because the test tool's payload check failed on all of its frames, cause not established. The ranges and the rows
left out here are in docs/comparison.md.

<!-- cmp:begin -->
<!-- cmp:end -->

## What this fork changes

- Monitor mode and injection, the receive and transmit paths, station and access point behavior.
- Scan reporting: every result carries the age the adapter heard that network at.
- Counters and status: `ethtool -i` names the firmware version the chip runs.
- The radio's adaptivity: the EDCCA modes, switchable at runtime, and `rtw_phydm_hold` holding a subsystem of
  phydm's 2 s tuning.
- Builds across kernels: phydm's logic-analyzer capture is compiled out of the default build, and `lamode` says so.

Each change with its commit and its test: [docs/changes.md](docs/changes.md). What it does not do yet:
[docs/limitations.md](docs/limitations.md).

---

## Python SDK and MCP

`python/` holds `rtl8814au`, a Python client for this driver: one call per operation, JSON in and out, no `iw`,
`ethtool` or other program behind it. It reads and sets what scripts used to get from `iw` and `ethtool -S`
(adapters, interfaces, types, channels, monitor flags, counters, module parameters) and says what the loaded
build supports before anything is sent. It scans and reports the age each network was heard at (`scan.run`,
`scan.results`), lists the stations an interface knows (`station.list`), and sets power save and the MAC address
(`iface.set_power_save`, `iface.set_mac`). On a monitor interface it injects frames that ride the kernel's TX
ring past the queue discipline (`monitor.inject`), captures to a pcap or pcapng file (`monitor.capture`), and
sends frames and collects the answers that match them in one timed window (`monitor.exchange`). It joins and
leaves a network through wpa_supplicant (`sta.connect`, `sta.disconnect`, the passphrase never shown), reads
the state wpa_supplicant and hostapd keep (`sta.status`, `ap.status`), and streams one adapter's MLME,
interface, link and regulatory events with the value each one changed (`events.watch`). For an LLM session: `prime` prints the discovery block in one plain-text call, the MCP server
offers that prime and a handoff as prompts, and `skill --install DIR` and `plugin/` install the skill — into a
skills directory for a host without MCP, and as the plugin layout (the server and both skill entries) for an
agent host. It needs Python 3.11 or newer and pyroute2.

One API layer (the op catalog), three surfaces:

| Surface | Run |
|:-|:-|
| Python library | `import rtl8814au` |
| CLI | `python -m rtl8814au <op>` |
| MCP server | `python -m rtl8814au mcp`, local or over ssh: external control |

```sh
pip install "git+https://github.com/Andrei-Dr/8814au.git"   # or @v<version> to pin a release
python -m rtl8814au driver.identity
python -m rtl8814au iface.info --args '{"ifname": "wlan1"}'
```

From Python, the same op is a method of an object (one typed method per op, generated from the catalog; a
refusal raises the exception class of its error code):

```python
import rtl8814au

print(rtl8814au.Interface("wlan1").info())
```

- [skills/rtl8814au/SKILL.md](skills/rtl8814au/SKILL.md): the contract for scripts and LLM agents, a short entry
  point and one reference per topic: [install](skills/rtl8814au/references/install.md),
  [discovery](skills/rtl8814au/references/discovery.md), [error codes](skills/rtl8814au/references/error-codes.md),
  [safety classes](skills/rtl8814au/references/safety.md), [who owns the radio](skills/rtl8814au/references/ownership.md),
  [privileges](skills/rtl8814au/references/privileges.md), [monitor flags](skills/rtl8814au/references/monitor-flags.md),
  [capturing frames](skills/rtl8814au/references/capturing-frames.md), [tool export for LLM harnesses](skills/rtl8814au/references/llm-harness.md),
  [the MCP server](skills/rtl8814au/references/mcp.md) and [the rest](skills/rtl8814au/references/index.md). [AGENTS.md](AGENTS.md) is its entry for coding agents.
- [skills/rtl8814au-mcp/SKILL.md](skills/rtl8814au-mcp/SKILL.md): the entry for an agent that controls the adapter through
  the MCP server's tools; it links the same shared references.
- [docs/API.md](docs/API.md): every operation, generated from the catalog `api/openrpc.json`.

---

## The numbers behind it

<!-- glance:begin -->

Measured on the Raspberry Pi 1 named above: one core and USB 2, with its CPU the limit in every download test, so more MB/s there is also less CPU per MB. USB 3 is measured outside these tables: in the four-driver comparison under How it compares (non-debug 6.18 and 6.14 guests), and on the v1 module (159f0bbf, 2026-12-12) in a KVM guest on an x86_64 host: non-debug Linux 7.3, 4 vCPUs, the adapter enumerated at USB 3 (5 Gbit/s) on the host and passed through to the guest, the same 5 GHz AP as the earlier run (channel 52, 1300 Mbit/s link), downloaded 76.9 to 80.9 MB/s and uploaded 519 to 584 Mbit/s in three 20 s rounds each; what limited those numbers was not measured. The numbers published here before (at b5fca7c, 40.6 to 41.2 MB/s down and 151 to 180 Mbit/s up) were measured in a KASAN debug guest and are retired by this run.

**Current main (9ef1bb1, 2026-12-12)**

| Measurement | Value | n | How |
|:---|:---|:---|:---|
| Station download | 24.75 MB/s | 1 | one gate run, HTTP download with a sha256 check, CPU 99.8% busy |
| Station download, cost case | 24.69 MB/s | 3 | mean of the cost case's download windows, 24.55-24.90 MB/s |

```mermaid
xychart-beta
    title "Station download on main, per landing"
    x-axis ["e2e309e", "session fixes", "teardown fixes", "correctness fixes", "injection backpressure and -O2", "monitor RX fixes", "v1: security and SDK (downstairs, 5 GHz ch 52 VHT80)", "v1 (downstairs, 5 GHz ch 52 VHT80)"]
    y-axis "MB/s" 0 --> 30
    bar [24.51, 24.79, 24.88, 25.87, 25.99, 26.01, 23.92, 24.75]
```

One bar per landing on main, oldest first: the landed tip's own HTTP download with a sha256 check (its gate run, or the mean of its rounds as an A/B arm): e2e309e (2026-12-06) 24.51 MB/s, n=3; session fixes = bcee223 (2026-12-07) 24.79 MB/s, n=3; teardown fixes = fcedad2 (2026-12-07) 24.88 MB/s, n=1; correctness fixes = 555485d (2026-12-08) 25.87 MB/s, n=1; injection backpressure and -O2 = 92ecdbd (2026-12-08) 25.99 MB/s, n=1; monitor RX fixes = 4ab8489 (2026-12-09) 26.01 MB/s, n=1; v1: security and SDK (downstairs, 5 GHz ch 52 VHT80) = a787ca4 (2026-12-10) 23.92 MB/s, n=1; v1 (downstairs, 5 GHz ch 52 VHT80) = 9ef1bb1 (2026-12-12) 24.75 MB/s, n=1. The bars come from different sessions, so they are not a same-session comparison; each landing's A/B against the main before it is.

| Area | Change | Before | After | Difference | Evidence |
|:---|:---|:---|:---|:---|:---|
| Station stall | The station tells the AP it is away during the thermal calibration (IQK), answers a TIM set while it is awake, and sends a keep-alive when a flow goes silent | 5 of 5 stalled | 0 of 5 stalled | -5 stalled | TCP upload under a same-AP flood, calibration forced 5 times per arm, interleaved; one test build with its fixes switched off and on at run time |
| Injection | A stopped monitor queue wakes once a quarter of the buffers is free | 120.6k cycles/frame; 77.5% CPU | 88.6k cycles/frame; 57.1% CPU | -26.5% cycles/frame; -20.4 points CPU | 3 interleaved rounds, saturated injection of 100-byte frames at 54 Mbit/s, sender not CPU-bound |
| Station download | RX aggregates walked from the NAPI poll, skbs from the NAPI caches, fewer per-frame lookups and locks | 20.05 MB/s | 22.19 MB/s | +10.7% | Same-session A/B, 3 interleaved rounds, HTTP download with a sha256 check, CPU 99-100% in both |
| Receive hardening | Replay protection, FragAttacks-class checks, bounded element and attribute walks (54 commits) | 22.36 MB/s; 4.536 %CPU per MB/s | 22.25 MB/s; 4.507 %CPU per MB/s | 0.995x MB/s; 0.994x %CPU per MB/s | Same-session A/B, 3 interleaved rounds, HTTP download with a sha256 check, CPU 99-100% in both |
| TCP upload | Data frames of one softirq run, or of one chain from the stack, share a USB transfer; TCP keeps 8 ms of data below the stack | 5,355 frames/s; 129.3k cycles/frame | 8,999 frames/s; 63.0k cycles/frame | 1.68x frames/s; 0.49x cycles/frame | 3 interleaved rounds, bulk upload with 128 KB writes; 1448-byte writes show no change beyond noise |
| Injection | Injected frames share a USB transfer while buffers are in flight | 88.7k cycles/frame; 56.2% CPU | 50.2k cycles/frame; 32.3% CPU | -43.4% cycles/frame; -23.9 points CPU | 3 interleaved rounds, 100-byte frames at 54 Mbit/s, sender not CPU-bound; at 100% CPU no change; measured before its review fixes |
| Station download | RX aggregation up to 48K per USB transfer | 22.17 MB/s | 24.66 MB/s | +11.2% | Same-session A/B, 3 interleaved rounds, HTTP download with a sha256 check, CPU 99-100% in both; it also raised the idle ping (full table) |
| Monitor capture | RX aggregation up to 48K (as above), tcpdump under a downlink flood | 98.4% CPU; 11,955-20,308 drops | 90.9% CPU; 333-3,725 drops | -7.5 points CPU; 11.5x fewer drops | 3 interleaved rounds, 20 s tcpdump capture under a downlink flood; frames/s are set by the flood |
| Idle latency | RX aggregation switched off while the link is idle, back on with traffic | 4.46 ms min; 6.30 ms avg; 24.71 MB/s download | 1.83 ms min; 3.88 ms avg; 24.78 MB/s download | -2.6 ms min; -2.4 ms avg; +0.3% download | 3 interleaved rounds, 40 pings after 10 s of quiet; the Before is the 48K build; measured before its review fixes |

Each row compares a build with the change against the same tree without it, on the same rig in the same session, or one build with the change switched off and on where the Evidence says so; the cross-driver comparison is under How it compares. Every row here and in the full table below it is development history: each was measured on the build of the change it names before the v1 batch landed (each landing's date is in the note under the per-landing chart below); the v1 module's own numbers in this block are the USB 3 measurements at the top and the Current main table.

```mermaid
xychart-beta
    title "Station download, landed steps"
    x-axis ["before the parser", "RX parser", "RX CPU series", "48K aggregation", "adaptive"]
    y-axis "MB/s" 0 --> 30
    bar [19.69, 20.30, 22.19, 24.66, 24.78]
```

HTTP download with a sha256 check, mean of 3 interleaved rounds per build. Earlier steps (the checksum offload, the larger RX batches) were measured in sessions that share no build with this chain, so they are not chained in. Each pair measured in one session, MB/s: 19.69 → 20.30 (RX parser, n=3); 20.05 → 22.19 (RX CPU series, n=3); 22.17 → 24.66 (48K aggregation, n=3); 24.71 → 24.78 (adaptive, n=3).

```mermaid
xychart-beta
    title "TCP upload, 128 KB writes"
    x-axis ["before", "TX batching"]
    y-axis "frames/s" 0 --> 10000
    bar [5355, 8999]
```

Mean of 3 interleaved rounds per build. Each pair measured in one session, frames/s: 5,355 → 8,999 (TX batching, n=3).

```mermaid
xychart-beta
    title "Idle ping, minimum"
    x-axis ["before 48K", "48K fixed", "adaptive"]
    y-axis "ms" 0 --> 5
    bar [3.33, 4.24, 1.83]
```

40 pings after 10 s of quiet, mean of 3 interleaved rounds per build. Each pair measured in one session, ms: 3.33 → 4.24 (48K fixed, n=3); 4.46 → 1.83 (adaptive, n=3).

<details>
<summary><b>All measured changes</b> (36 rows)</summary>

| Area | Change | Before | After | Difference | n (before / after) | Evidence |
|:---|:---|:---|:---|:---|:---|:---|
| Monitor capture | Monitor path series: RX aggregates kept whole after CRC errors, radiotap PHY fields, RX byte counts, larger USB RX batches, interface fixes | 5,063 frames/s; 376 USB IRQs per 1,000 frames | 8,048 frames/s; 183 USB IRQs per 1,000 frames | +59.0% frames/s; -51.3% USB IRQs per 1,000 frames | 1 / 1 | One session, one run per build, capture under a heavy downlink flood; the After build is one build before the series' final form |
| Injection | Monitor injection applies backpressure instead of dropping frames | 12.0% silently dropped (100 B); 77% silently dropped (1500 B) | 0.9% silently dropped (100 B); 17% silently dropped (1500 B) | -11.1 points silently dropped (100 B); -60.0 points silently dropped (1500 B) | 1 / 1 | One session, 10 s of saturated injection per cell, single sends; an earlier form of the change |
| Station download | The MAC verifies RX TCP/UDP checksums | 16.87 MB/s | 19.69 MB/s | +16.7% | 1 / 2 | One session, one run without and two with the offload (separate builds, not interleaved), HTTP download with a sha256 check, CPU 96-100%; an earlier form of the commit |
| Station download | The MAC verifies RX TCP/UDP checksums, switched off and on with ethtool on one build | 17.02 MB/s | 19.55 MB/s | +14.8% | 1 / 1 | One session, one run with the offload off and one with it on, the same build; two 15 s download windows per run, CPU 99.7-100% |
| Station download | Traffic LED updated at most once per tick | 19.69 MB/s | 19.51 MB/s | -0.9% | 2 / 2 | One session, two runs per build, HTTP download with a sha256 check; the change claims a CPU saving only, and the download is unchanged within noise; an earlier form of the commit |
| Monitor capture | Monitor RX filters stay open across link transitions | 817 frames/s after down/up; 8,419 frames/s after a fresh load | 7,498 frames/s after down/up; 7,854 frames/s after a fresh load | 9.2x after down/up; -6.7% after a fresh load | 1 / 1 | One session, debug builds, one run per cell, capture under a downlink flood; shown: after an interface down/up (six more transitions recover alike) and after a fresh load, where the filter was open in both builds; an earlier form of the three commits |
| Station download | Carrier frequency offset averaged over the two RX paths | 19.69 MB/s | 19.64 MB/s | -0.2% | 3 / 3 | 3 interleaved rounds, HTTP download with a sha256 check |
| Station stall | Carrier frequency offset averaged over the two RX paths | 1 stall window(s) | 0 stall window(s) | - | 3 / 3 | 3 rounds of 8 downloads under a same-AP flood; too few stalls to tell either way |
| Frequency tracking | Carrier frequency offset averaged over the two RX paths | -19 kHz residual offset; 27.7 s to settle | -9 kHz residual offset; 34.0 s to settle | 10.0 kHz closer to zero residual offset; +6.3 s to settle | 3 / 3 | 3 alternating rounds, debug builds, no traffic: residual offset after tracking settles, and the time it takes to settle |
| Station download | One bounds-checked parser for the USB RX aggregate (33 commits) | 19.69 MB/s | 20.30 MB/s | +3.1% | 3 / 3 | 3 interleaved rounds, HTTP download with a sha256 check, CPU-bound; read as no cost, not as a gain |
| Monitor capture | One bounds-checked parser for the USB RX aggregate (33 commits) | 12,882 frames/s; 18% CPU without capture | 12,879 frames/s; 19% CPU without capture | 0.0% frames/s; +1.0 points CPU without capture | 3 / 3 | 3 interleaved rounds, tcpdump under a downlink flood |
| Station stall | The station tells the AP it is away during the thermal calibration; TIM answer and flow keep-alive (earlier form) | 3 of 10 stalled; 7 of 10 with 28+ frames dropped by the AP | 0 of 10 stalled; 0 of 10 with 28+ frames dropped by the AP | -3 stalled; -7 with 28+ frames dropped by the AP | 10 / 10 | Download under a same-AP flood, calibration forced 10 times per mode, interleaved; one test build of an earlier form of the fixes, switched off and on at run time |
| Station download | Station stall fixes (earlier form) | 19.37 MB/s | 20.06 MB/s | +3.6% | 3 / 3 | 3 interleaved rounds, HTTP download with a sha256 check; not attributed to a mechanism |
| Station stall | The same fixes, final form: calibration forced during a download | 3 of 10 with the TIM set while awake; 2 frames dropped by the AP | 0 of 10 with the TIM set while awake; 0 frames dropped by the AP | -3 with the TIM set while awake; -2 frames dropped by the AP | 10 / 10 | Download under a same-AP flood, calibration forced 10 times per mode, interleaved; one test build with its fixes switched off and on at run time; neither mode stalled in this session |
| Station stall | The station tells the AP it is away during the thermal calibration (IQK), answers a TIM set while it is awake, and sends a keep-alive when a flow goes silent | 5 of 5 stalled; 89-91 beacons held | 0 of 5 stalled; 0 beacons held | -5 stalled | 5 / 5 | TCP upload under a same-AP flood, calibration forced 5 times per arm, interleaved; one test build with its fixes switched off and on at run time |
| Injection | No xmit tasklet after a management transfer when no data frame waits | 128.4k cycles/frame; 82.7% CPU | 120.3k cycles/frame; 77.3% CPU | -6.3% cycles/frame; -5.4 points CPU | 3 / 3 | 3 interleaved rounds, saturated injection of 100-byte frames at 54 Mbit/s |
| Injection | A stopped monitor queue wakes once a quarter of the buffers is free | 120.6k cycles/frame; 77.5% CPU | 88.6k cycles/frame; 57.1% CPU | -26.5% cycles/frame; -20.4 points CPU | 3 / 3 | 3 interleaved rounds, saturated injection of 100-byte frames at 54 Mbit/s, sender not CPU-bound |
| RX CPU | Memory and list helpers inlined on Linux | 35.6k cycles/frame | 32.2k cycles/frame | -9.6% | 1 / 1 | One session, one run per build, profiling builds, saturated download |
| RX CPU | Port-control check reuses the validated station; SNAP type compared as an integer | 32.2k cycles/frame | 32.0k cycles/frame | -0.7% | 1 / 1 | One session, one run per build, profiling builds, saturated download |
| RX CPU | The most recently freed recv_frame is handed out first | 32.0k cycles/frame | 30.7k cycles/frame | -4.0% | 1 / 1 | One session, one run per build, profiling builds, saturated download |
| Station download | First four commits of the RX CPU series: inlined helpers, port-control and SNAP shortcuts, last-freed recv_frame first | 19.12 MB/s | 20.46 MB/s | +7.0% | 3 / 3 | 3 interleaved rounds, two 15 s download windows per round, CPU-bound |
| Station download | RX aggregates walked from the NAPI poll, skbs from the NAPI caches, fewer per-frame lookups and locks | 20.05 MB/s | 22.19 MB/s | +10.7% | 3 / 3 | Same-session A/B, 3 interleaved rounds, HTTP download with a sha256 check, CPU 99-100% in both |
| Receive hardening | Replay protection, FragAttacks-class checks, bounded element and attribute walks (54 commits) | 22.36 MB/s; 4.536 %CPU per MB/s | 22.25 MB/s; 4.507 %CPU per MB/s | 0.995x MB/s; 0.994x %CPU per MB/s | 3 / 3 | Same-session A/B, 3 interleaved rounds, HTTP download with a sha256 check, CPU 99-100% in both |
| UDP upload | The xmit tasklet starts after a data transfer only for queued frames | 4,131 frames/s; 170.1k cycles/frame | 4,264 frames/s; 164.8k cycles/frame | +3.2% frames/s; -3.2% cycles/frame | 3 / 3 | 3 interleaved rounds, saturated UDP upload with 24-byte payloads, CPU-bound; a small gain, kept by decision |
| TCP upload | Data frames of one softirq run, or of one chain from the stack, share a USB transfer; TCP keeps 8 ms of data below the stack | 5,355 frames/s; 129.3k cycles/frame; 98.2% CPU; 2,369 frames/s (1448-byte writes) | 8,999 frames/s; 63.0k cycles/frame; 80.4% CPU; 2,584 frames/s (1448-byte writes) | 1.68x frames/s; 0.49x cycles/frame; -17.8 points CPU; +9.1% (1448-byte writes) | 3 / 3 | 3 interleaved rounds, bulk upload with 128 KB writes; 1448-byte writes show no change beyond noise |
| TCP upload | The same change, TCP upload while pinging | 13.3 MB/s; 60.0 ms ping p99 | 15.8 MB/s; 84.4 ms ping p99 | +18.5% MB/s; +24.4 ms ping p99 | 3 / 3 | 3 interleaved rounds, 18 s upload with 128 KB writes and a ping every 10 ms; the p99 ping stays inside the Before build's own spread |
| Injection | Injected frames share a USB transfer while buffers are in flight | 88.7k cycles/frame; 56.2% CPU; 4,457 frames/s; 7,248 frames/s at 100% CPU | 50.2k cycles/frame; 32.3% CPU; 4,519 frames/s; 7,205 frames/s at 100% CPU | -43.4% cycles/frame; -23.9 points CPU; +1.4% frames/s; -0.6% at 100% CPU | 3 / 3 | 3 interleaved rounds, 100-byte frames at 54 Mbit/s, sender not CPU-bound; at 100% CPU no change; measured before its review fixes |
| Injection | Injected frames share a USB transfer, checked on air | 1.19 USB IRQs per frame | 0.83 USB IRQs per frame | -30.0% USB IRQs per frame | 2 / 1 | One session, a sniffer saw every sequence-stamped frame once at the asked rate on both builds; Before is the mean of a pass before and a pass after; measured before its review fixes |
| Station download | RX aggregation up to 48K per USB transfer | 22.17 MB/s; 3.33 ms idle ping (min) | 24.66 MB/s; 4.24 ms idle ping (min) | +11.2% MB/s; +0.9 ms idle ping (min) | 3 / 3 | Same-session A/B, 3 interleaved rounds, HTTP download with a sha256 check, CPU 99-100% in both; it also raised the idle ping (full table) |
| Monitor capture | RX aggregation up to 48K (as above), tcpdump under a downlink flood | 98.4% CPU; 11,955-20,308 drops; 1,529 USB IRQ/s | 90.9% CPU; 333-3,725 drops; 1,093 USB IRQ/s | -7.5 points CPU; 11.5x fewer drops; -28.5% USB IRQ/s | 3 / 3 | 3 interleaved rounds, 20 s tcpdump capture under a downlink flood; frames/s are set by the flood |
| Idle latency | RX aggregation switched off while the link is idle, back on with traffic | 4.46 ms min; 6.30 ms avg; 24.71 MB/s download | 1.83 ms min; 3.88 ms avg; 24.78 MB/s download | -2.6 ms min; -2.4 ms avg; +0.3% download | 3 / 3 | 3 interleaved rounds, 40 pings after 10 s of quiet; the Before is the 48K build; measured before its review fixes |
| CPU per received frame | The RX reorder lock is taken without switching bottom halves off and on for every frame of the walk | 41,338 cycles per frame; 24.55 MB/s download | 40,403 cycles per frame; 24.89 MB/s download | -2.3% per frame; +1.4% download | 2 / 2 | 2 interleaved rounds (a third was void: the base arm's download failed), saturated station download; busy cycles per frame from the cost case |
| CPU per received frame | On a station's busy link (more than 16 data PPDUs in a tenth of a second), the PHY status (signal statistics) is worked out for one data PPDU in four; quiet links, management frames, AP and monitor mode keep every one | 24.17 MB/s download | 24.85 MB/s download | +2.8% download | 3 / 3 | 3 interleaved rounds on the previous main base, saturated station download (both arms at least 97% CPU busy, the download host otherwise idle): the integrity download and the mean of the cost case's two windows |
| Injection | Large injected frames share a USB transfer too (7680-byte management buffers, backlog bounded in bytes) | 110.7k cycles/frame; 1.11 USB IRQs per frame; 7,226 frames/s 100 B at 100% CPU | 60.9k cycles/frame; 0.36 USB IRQs per frame; 7,192 frames/s 100 B at 100% CPU | -45.0% cycles/frame; -67.6% USB IRQs per frame; -0.5% 100 B at 100% CPU | 6 / 6 | 6 rounds (5x5 Latin square plus a reversed round) on the previous main base, saturated injection of 1480-byte group-addressed frames at 54 Mbit/s; 100-byte floods at 100% CPU stay inside the noise floor |
| Station download | Station and AP session fixes: reorder, Block Ack, key hand-over and timer state bound to the association that set it up, AP start and stop, the TX count round back on (33 commits) | 24.52 MB/s; 24.52 MB/s without the TX count round commit | 24.73 MB/s; 24.85 MB/s without the TX count round commit | +0.8% MB/s; +1.3% without the TX count round commit | 3 / 3 | Same-session A/B, 3 interleaved rounds, per round the mean of three download windows (an HTTP download with a sha256 check and the cost case's two), CPU 97.9-99.8% busy in the sha256-checked downloads; a correctness series, read as no cost, not as a gain; the second figure leaves out the commit that turns the TX count round back on; measured before two review fix rounds, which touch no per-frame path |
| Station download | Teardown and parser fixes: interface stop and driver unbind, IQK under the channel lock, the SA Query timer at station free, short WPA and RSN elements, the Order bit, callbacks through their real types (8 commits) | 24.79 MB/s | 25.03 MB/s | +1.0% | 3 / 3 | Same-session A/B, 3 interleaved rounds, HTTP download with a sha256 check, CPU 99-100% in both; a correctness series, read as no cost, not as a gain; measured before its review fix (the scan and IQK lock span), which touches no per-frame path; the landed form's own download is in the Current main table |

Every measured change on the main branch that the test log compares within one session; repeated or secondary readings of the same comparison are left out. n counts runs per build, or forced calibrations or rounds where the Evidence says so; rows with n = 1 are single runs and read as indications only. A row measured on an earlier form of its commits says so in the Evidence. Values are means unless shown as a range. As in the table above, every row here is history measured on a pre-v1 build.

</details>

<!-- glance:end -->

The v1 bar was measured with the Raspberry Pi on a different AP and channel (5 GHz channel 52, 80 MHz, -58 dBm) than the earlier bars (5 GHz channel 44, 80 MHz, -43 dBm), so the step down is the setup, not the driver: on the channel 52 setup an earlier build of v1 measured 24.08 MB/s (2026-12-04) and v1 23.92 MB/s (a787ca4, 2026-12-10). All bars will be re-measured in one session on one setup.

---

## Supported Features

<details>
<summary><b>WiFi capabilities</b> — 802.11 b/g/n/ac, security, interface modes</summary>

| Feature | Details |
|:---|:---|
| Standards | IEEE 802.11 b/g/n/ac |
| Security | 802.1x, WEP, WPA TKIP, WPA2 AES/Mixed (PSK & TLS/Radius) |
| Client Mode | Site survey, manual connect, power saving |
| Interface Modes | Managed, Monitor, AP |
| Controls | Log level, LED, power saving, VHT (80 MHz AP), USB mode, EDCCA adaptivity mode (`rtw_adaptivity_en`, switchable at runtime), holds on the 2 s phydm tuning (`rtw_phydm_hold`) — see [docs/options.md](docs/options.md) |

</details>

<details>
<summary><b>Compatible CPU architectures</b></summary>

| Architecture | Variants |
|:---|:---|
| x86 | i386, i686 |
| x86-64 | amd64 |
| ARM | armv6l, armv7l |
| ARM64 | aarch64 |

</details>

<details>
<summary><b>Compatible devices</b></summary>

| Device |
|:---|
| ALFA AWUS1900 |
| ASUS USB-AC68 AC1900 Dual-Band USB 3.0 WiFi Adapter |
| Edimax EW-7833 UAC AC1750 Dual-Band Wi-Fi USB 3.0 Adapter |
| COMFAST CF-958AC |
| Numerous adapters based on the RTL8814AU chipset |

See `supported-device-IDs` for full list.

</details>

---

## Installation

On Ubuntu, Debian or Kali (Arch, Fedora, openSUSE, Raspberry Pi OS and the rest, upgrading and removal:
[docs/install.md](docs/install.md)):

```bash
sudo apt install -y linux-headers-$(uname -r) build-essential dkms git libelf-dev rfkill iw
git clone https://github.com/Andrei-Dr/8814au.git
cd 8814au
sudo ./install-driver.sh
```

## Documentation

- [docs/install.md](docs/install.md): every distribution, upgrading and removal, tested distributions
- [docs/options.md](docs/options.md): module options and build options
- [docs/troubleshooting.md](docs/troubleshooting.md): when something does not work, and access point advice
- [docs/comparison.md](docs/comparison.md): this driver against the others, measured
- [docs/changes.md](docs/changes.md): what this fork changes, with commits and tests
- [docs/limitations.md](docs/limitations.md): known limitations
- [FAQ.md](FAQ.md): Secure Boot and other questions
- [skills/rtl8814au/SKILL.md](skills/rtl8814au/SKILL.md): the Python SDK and CLI, for scripts and agents
- [docs/API.md](docs/API.md): every operation of the SDK

---

## License and credits

- **The driver** (everything outside the SDK's files below) is licensed under the GNU General Public License,
  version 2; see [LICENSE](LICENSE). It is Realtek's driver, carried by
  [@morrownr](https://github.com/morrownr)'s [8814au](https://github.com/morrownr/8814au), with earlier fork work
  by [@joseguzman1337](https://github.com/joseguzman1337).
- **The Python SDK** (`python/`, `api/`, `tools/api-manifest/`, `skills/rtl8814au/`, AGENTS.md and docs/API.md) is
  licensed under the MIT License, Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors; see
  [python/LICENSE](python/LICENSE).
- **Except `api/vendor/`**: the nl80211 command and attribute names there are extracted from the kernel's
  `include/uapi/linux/nl80211.h` and keep that header's ISC license and copyright holders
  ([LICENSES/ISC.txt](LICENSES/ISC.txt), [REUSE.toml](REUSE.toml)). The Python package, which carries them, is
  `MIT AND ISC`.
- Each SDK file states its license: an SPDX header where the file can carry one, an entry in REUSE.toml where it
  cannot (generated JSON, for one).

---

<p align="center">
  Original project by <a href="https://github.com/morrownr">@morrownr</a><br>
  Includes earlier fork work by <a href="https://github.com/joseguzman1337">@joseguzman1337</a>
</p>
