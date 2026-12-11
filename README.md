# 8814au

**Linux Driver for USB WiFi Adapters based on the RTL8814AU Chipset**

[![license](https://img.shields.io/badge/license-GPL-brightgreen.svg)](LICENSE) ![kernel](https://img.shields.io/badge/kernel-5.4%2B-blue.svg) ![arch](https://img.shields.io/badge/arch-x86__64%20%7C%20arm%20%7C%20arm64-orange.svg) ![dkms](https://img.shields.io/badge/DKMS-supported-purple.svg)

Fork of [morrownr/8814au](https://github.com/morrownr/8814au) that works through the whole driver for correctness,
stability and performance: monitor mode and packet injection, the receive and transmit paths in station and access
point modes, counters and status reporting, and builds across kernels and distributions. The changes below are tested
on real hardware (kernel 6.1 on a Raspberry Pi 1 with an ALFA AWUS1900) unless marked otherwise; see Known limitations
for which kernels the build is verified on.

## At a glance

<!-- glance:begin -->

Measured on the Raspberry Pi 1 named above: one core and USB 2, with its CPU the limit in every download test, so more MB/s there is also less CPU per MB. USB 3 is measured outside these tables: in the four-driver comparison under Compared with other drivers (non-debug 6.18 and 6.14 guests), and once at b5fca7c in a KVM guest (Linux 7.3 with KASAN, 4 vCPUs) on an x86 host, with the adapter passed through at 5 Gbit/s and a 1300 Mbit/s 5 GHz link, downloaded 40.6 to 41.2 MB/s and uploaded 151 to 180 Mbit/s in three 20 s rounds each; what limited those numbers was not measured.

**Current main (a787ca4, 2026-12-10)**

| Measurement | Value | n | How |
|:---|:---|:---|:---|
| Station download | 23.92 MB/s | 1 | one gate run, HTTP download with a sha256 check, CPU 99.2% busy |
| Station download, cost case | 24.48 MB/s | 3 | mean of the cost case's download windows, 24.28-24.70 MB/s |

```mermaid
xychart-beta
    title "Station download on main, per landing"
    x-axis ["e2e309e", "session fixes", "teardown fixes", "correctness fixes", "injection backpressure and -O2", "monitor RX fixes", "v1: security and SDK (downstairs, 5 GHz ch 52 VHT80)"]
    y-axis "MB/s" 0 --> 30
    bar [24.51, 24.79, 24.88, 25.87, 25.99, 26.01, 23.92]
```

One bar per landing on main, oldest first: the landed tip's own HTTP download with a sha256 check (its gate run, or the mean of its rounds as an A/B arm): e2e309e (2026-12-06) 24.51 MB/s, n=3; session fixes = bcee223 (2026-12-07) 24.79 MB/s, n=3; teardown fixes = fcedad2 (2026-12-07) 24.88 MB/s, n=1; correctness fixes = 555485d (2026-12-08) 25.87 MB/s, n=1; injection backpressure and -O2 = 92ecdbd (2026-12-08) 25.99 MB/s, n=1; monitor RX fixes = 4ab8489 (2026-12-09) 26.01 MB/s, n=1; v1: security and SDK (downstairs, 5 GHz ch 52 VHT80) = a787ca4 (2026-12-10) 23.92 MB/s, n=1. The bars come from different sessions, so they are not a same-session comparison; each landing's A/B against the main before it is.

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

Each row compares a build with the change against the same tree without it, on the same rig in the same session, or one build with the change switched off and on where the Evidence says so; the cross-driver comparison is under Compared with other drivers.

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

Every measured change on the main branch that the test log compares within one session; repeated or secondary readings of the same comparison are left out. n counts runs per build, or forced calibrations or rounds where the Evidence says so; rows with n = 1 are single runs and read as indications only. A row measured on an earlier form of its commits says so in the Evidence. Values are means unless shown as a range.

</details>

<!-- glance:end -->

The v1 bar was measured with the Raspberry Pi on a different AP and channel (5 GHz channel 52, 80 MHz, -58 dBm) than the earlier bars (5 GHz channel 44, 80 MHz, -43 dBm), so the step down is the setup, not the driver: on the channel 52 setup an earlier build of v1 measured 24.08 MB/s and v1 23.92 MB/s. All bars will be re-measured in one session on one setup.

<!-- cmp:begin -->
<!-- cmp:end -->

## Compared with other drivers

### x86 KVM guest, USB 3 passthrough

The same ALFA AWUS1900 with four drivers, measured on 2026-12-07 in one session of 3 interleaved rounds:

| Arm | Driver | Version measured | Guest kernel |
|:---|:---|:---|:---|
| This fork | this repository, main | `9cd3804` | 6.18.67 |
| Baseline | morrownr/8814au, the commit this fork branched from | `1840d7b` | 6.18.67 |
| rtw88 | lwfinger/rtw88, the out-of-tree mac80211 driver (five modules) | `f1dd7c3a5b87` | 6.18.67 |
| aircrack-ng | aircrack-ng/rtl8812au, branch v5.6.4.2 | `734485506a30` | 6.14.11, `CONFIG_WERROR` off |

None of the guest kernels tried (6.14, 6.18 and 7.3) builds all four unmodified: aircrack-ng v5.6.4.2 does not build
on 6.18 (it stops at its own headers, which its Makefile adds through `EXTRA_CFLAGS`), and the baseline does not build
on 6.14 (its cfg80211 callbacks do not match that kernel's prototypes). So aircrack-ng ran on 6.14.11 and the other three on 6.18.67; read the aircrack-ng
column, its CPU cells most of all, as measured on another kernel. Every tree was built in the guest with its own
Makefile and no source change.

Each cell is the mean of the 3 rounds with the lowest and highest round in brackets; within a round, the two windows of
a case are averaged. A difference smaller than the ranges is not a difference.

| Metric | This fork (6.18.67) | Baseline (6.18.67) | rtw88 (6.18.67) | aircrack-ng (6.14.11) |
|:---|:---|:---|:---|:---|
| **Throughput** | | | | |
| Download with a sha256 check (150 MB file), MB/s | 62.1 (57.0-65.5) | 66.0 (61.9-70.0) | 52.5 (50.1-56.7) | 63.4 (62.1-65.1) |
| Download, 20 s, MB/s | 67.3 (64.8-71.7) | 68.5 (63.4-77.6) | 63.1 (62.0-64.6) | 66.8 (65.9-67.5) |
| Upload, 20 s, MB/s received by the server | 66.4 (61.7-72.6) | 66.7 (60.8-72.4) | 71.8 (70.2-74.8) | 44.7 (40.8-47.6) |
| **Latency** | | | | |
| Ping idle, p50, ms | 2.9 (2.6-3.0) | 2.6 (2.6-2.6) | 3.2 (3.2-3.3) | 2.6 (2.6-2.7) |
| Ping idle, p99, ms | 4.2 (3.9-4.4) | 3.8 (3.7-3.9) | 11.8 (10.4-14.4) | 3.8 (3.5-4.0) |
| Ping beside a download, p50, ms | 28.2 (17.2-33.9) | 25.8 (15.5-39.1) | 27.7 (16.5-37.5) | 31.5 (23.2-39.4) |
| Ping beside a download, p99, ms | 62.5 (58.4-66.1) | 58.0 (49.6-73.7) | 73.1 (62.1-83.2) | 65.6 (58.1-71.1) |
| Ping loss beside a download, % | 0.2 (0.0-0.5) | 0.0 (0.0-0.0) | 0.0 (0.0-0.0) | 0.0 (0.0-0.0) |
| Association, s | 4.6 (4.5-4.7) | 4.5 (4.4-4.5) | 4.6 (4.6-4.6) | 4.0 (4.0-4.1) |
| **Resource use** | | | | |
| Guest CPU busy during the 20 s download, % of 4 vCPUs | 9.2 (8.2-10.3) | 9.9 (8.6-11.2) | 15.0 (14.6-15.3) | 7.0 (6.7-7.5) |
| CPU per MB downloaded, core-ms | 5.0 (4.6-5.3) | 5.3 (4.9-5.8) | 9.2 (9.1-9.4) | 3.8 (3.6-4.0) |
| CPU per MB uploaded, core-ms | 1.2 (1.1-1.3) | 1.1 (1.1-1.1) | 4.4 (4.3-4.5) | 1.2 (1.1-1.3) |
| CPU busy while associated and idle, % of 4 vCPUs | 0.8 (0.7-0.8) | 0.7 (0.7-0.8) | 0.7 (0.7-0.7) | 0.7 (0.6-0.7) |
| Loaded module size, KiB | 2936 | 2940 | 612 (five modules; the kernel's mac80211 not counted) | 2720 |
| **Stability** | | | | |
| Reconnects completed | 30 of 30 | 30 of 30 | 30 of 30 | 30 of 30 |
| Slowest of 10 reconnects, s | 4.5 (4.5-4.5) | 10.8 (9.4-13.6) | 4.6 (4.6-4.6) | 9.6 (9.5-9.6) |
| Kernel warnings | none in 3 runs | 1 in each run, when the monitor channel is set | none in 3 runs | 2 in each run, at unload |
| **Monitor mode and injection** | | | | |
| Monitor mode on a set channel | 3 of 3 | 0 of 3 (reports no channel after the set) | 3 of 3 | 3 of 3 |
| Injection, 100-byte frames at the default rate, frames/s seen by a second radio | 4,810 (4,770-4,860) | 4,818 (4,791-4,835) | 4,621 (4,599-4,635) | 4,817 (4,810-4,824) |
| Injected 100-byte frames seen, % of those the driver accepted | 99.3 (99.0-99.8) | 73.3 (73.0-73.6) | 99.5 (99.4-99.6) | 97.9 (97.6-98.1) |
| Injected 1500-byte frames seen, % of those the driver accepted | 99.0 (97.9-99.8) | 20.0 (19.9-20.1) | 99.7 (99.7-99.8) | 19.8 (19.2-20.2) |
| Injection with 24 Mbit/s requested in the radiotap header (100-byte frames), frames/s seen | 9,162 (9,112-9,208) | 4,932 (4,912-4,944) | 4,652 (4,627-4,678) | 9,041 (9,033-9,052) |
| Frames seen at the requested 24 Mbit/s, % | 100 in 3 runs | 0 (all at 6 Mbit/s) | 0 (all at 6 Mbit/s) | 100 in 3 runs |
| Injected at 24 Mbit/s requested, frames seen, % of those the driver accepted | 99.6 (99.3-99.8) | 74.1 (73.9-74.2) | 99.6 (99.5-99.7) | 94.7 (86.6-98.8) |
| Guest CPU busy while injecting 100-byte frames, % of 4 vCPUs | 0.9 (0.8-1.0) | 28.7 (28.5-28.9) | 8.2 (8.1-8.2) | 27.9 (27.9-28.0) |
| Monitor capture of a 10 s flood of 100-byte frames, frames received intact | 45,974 (45,239-46,524) | not determined (the frames arrived; the test tool's payload check failed on all of them, cause not established) | 0 (no frames received) | 46,059 (45,666-46,374) |

- After association the regulatory domain read DE (the access point's country) for this fork, the baseline and
  aircrack-ng, and stayed US for rtw88, in every run. In later upload-only runs the domain did not change this fork's
  transmit power, which on that channel is 3 dB above rtw88's under US; rtw88 set to DE uploaded at this fork's level
  (70.5 against 71.1 MB/s), and lowering this fork by 3 dB (`iw dev <if> set txpower fixed 1400`) raised its upload
  from 71.1 to 80.8 and from 73.2 to 81.4 MB/s in two rotations with rtw88 at 79.8 and 83.3, and from 69.5 to 73.1 MB/s
  in a third without rtw88.
- Setup: an x86-64 host runs each driver in a KVM guest (4 vCPUs, a non-debug kernel, gcc 14.2). QEMU passes the
  adapter through, and each driver moves it to USB 3 with its own option (`rtw_switch_usb_mode=1`; for rtw88
  `switch_usb_mode=1`); every run was at 5 Gbit/s. One access point on a 5 GHz DFS channel at 80 MHz, and a wired
  server on gigabit Ethernet. The round order was this fork, baseline, rtw88, aircrack-ng, then reversed, then forward
  again.
- A run loads the driver, scans and associates, downloads a 150 MB file twice with a sha256 check (all 24 matched), runs
  two 20 s downloads and two 20 s uploads, pings 200 times at 5 per second idle and 200 times beside a download, makes
  10 reconnects, puts the interface in monitor mode on a set channel, unloads the driver and counts the kernel log's
  warnings. MB/s is 10^6 bytes per second.
- CPU is the whole guest's busy time (driver, network stack, the HTTP client and the hash), summed over the 4 vCPUs;
  core-ms per MB is that busy time divided by the bytes moved.
- Load time is not compared: the guest sometimes has to re-attach the adapter after its switch to USB 3, which adds
  about 11 s to that load.
- The CPU is not the limit here (about 10% of the 4 vCPUs during a download), and all four drivers average 63 to
  69 MB/s in the 20 s downloads; what limits them (the link, the access point or the passthrough) was not measured.
  This fork and the baseline are level in throughput and CPU within these ranges. rtw88 uses nearly twice this fork's
  CPU per MB downloaded and over three times per MB uploaded, and its idle p99 ping is about 12 ms against about 4 ms
  for the others. aircrack-ng uploads about a third less than the others. This fork and rtw88 finish their slowest
  reconnect in about 4.5 s, the baseline and aircrack-ng in about 10.
- Injection and capture were measured in a second session the same day: 3 interleaved rounds in the same order, with the
  same builds, kernels and USB 3 switch. A second radio counts what each driver sends: an RTL8812AU adapter at USB 2 in
  its own guest, running aircrack-ng v5.6.4.2 (the driver of the aircrack-ng column, on another adapter) in monitor mode
  on the same 20 MHz channel in the 5 GHz band. Each run injects 10 s of 100-byte and 10 s of 1500-byte frames (the
  radiotap header included) at the driver's default rate, then 5 s of 100-byte frames whose radiotap header asks for
  24 Mbit/s, one `send()` per frame, as fast as the driver takes them. Every frame carries a sequence number and a CRC
  of its payload; the second radio counts each frame once, and only intact ones. No `send()` failed in any run, so the
  frames the driver accepted are all the frames the program tried to send. A frame the second radio missed may also
  have been lost on the air, so the percentages are lower bounds.
- At the default rate all four send at 6 Mbit/s and level off at about 4,600 to 4,800 100-byte frames/s and 475 to
  490 1500-byte frames/s. The second radio counted up to 9,208 frames/s with no drops at its socket, so it is not what
  holds them there.
- This fork and rtw88 hold the sending program back while their queue is full, so about 99% of what they accept
  reaches the air. The baseline and aircrack-ng accept frames faster than they can send them and drop the rest without
  an error: four in five 1500-byte frames never go out with either, and about a quarter of the 100-byte frames with
  the baseline (2% with aircrack-ng). While they inject, the guest is about 28% busy across its 4 vCPUs (this fork:
  about 1%, rtw88: about 8%). With 24 Mbit/s asked in the radiotap header, this fork and aircrack-ng send at 24
  Mbit/s; the baseline and rtw88 send at 6 Mbit/s.
- Monitor capture: the second radio floods 10 s of 100-byte frames while the driver under test counts them. rtw88's
  interface received no frames in monitor mode. The baseline's frames arrived, but the test tool's payload check
  failed on every one of them; the cause is not established, so its cell is left open. The baseline reports no channel
  after the channel set, yet its injected frames arrive on that channel.

### Bare metal, Ubuntu 24.04 (6.8)

The same adapter, access point and server on the x86-64 host itself (12 CPUs, Ubuntu 24.04's kernel 6.8.0-151, no
virtual machine), measured on 2026-12-07 in 3 interleaved rounds. This fork (`9cd3804`, built on the host with gcc 13.3)
runs at USB 3; rtw88 runs at USB 3 and at USB 2, its installed default. The rtw88 here is the host's installed DKMS
package, rtw88 0.6, not the `f1dd7c3a5b87` tree built for the guest table above. The baseline and aircrack-ng do not
build on this kernel: Ubuntu backported the three-argument `set_monitor_channel` callback to 6.8, and both trees choose
the two-argument form by kernel version.

Each cell is the mean of the 3 rounds with the lowest and highest round in brackets, as above; a difference smaller
than the ranges is not a difference.

| Metric | This fork, USB 3 | rtw88 0.6, USB 3 | rtw88 0.6, USB 2 (its default) |
|:---|:---|:---|:---|
| **Throughput** | | | |
| Download with a sha256 check (150 MB file), MB/s | 62.5 (59.9-65.1) | 57.8 (56.3-59.2) | 29.9 (29.6-30.0) |
| Download, 20 s, MB/s | 65.2 (62.4-68.4) | 59.6 (53.7-63.8) | 29.1 (28.8-29.4) |
| Upload, 20 s, MB/s received by the server | 62.6 (61.5-64.3) | 75.3 (74.9-75.8) | 38.8 (38.5-39.3) |
| **Latency** | | | |
| Ping idle, p50, ms | 2.6 (2.5-2.8) | 3.0 (2.8-3.2) | 2.8 (2.1-3.2) |
| Ping idle, p99, ms | 3.5 (3.3-4.1) | 10.9 (6.2-16.3) | 7.4 (4.7-12.2) |
| Ping beside a download, p50, ms | 38.2 (34.9-40.0) | 28.1 (14.2-43.5) | 94.1 (85.9-99.6) |
| Ping beside a download, p99, ms | 74.8 (65.7-86.3) | 62.1 (32.1-81.1) | 153.0 (138.0-162.0) |
| Ping loss beside a download, % | 0.0 (0.0-0.0) | 0.0 (0.0-0.0) | 0.0 (0.0-0.0) |
| **Resource use** | | | |
| Host CPU per MB downloaded, core-ms (whole host, server included) | 1.7 (1.6-1.8) | 2.7 (2.2-2.9) | 2.8 (2.5-3.0) |
| Host CPU per MB uploaded, core-ms (whole host, sink included) | 2.0 (1.9-2.1) | 3.3 (3.2-3.4) | 3.4 (3.3-3.5) |
| Loaded module size, KiB | 2984 | 680 (five modules; mac80211 not counted) | 680 (the same modules) |
| **Stability** | | | |
| Slowest of 10 reconnects, s | 4.2 (4.2-4.2) | 4.7 (4.6-4.7) | 4.6 (4.6-4.7) |
| Reconnects completed | 30 of 30 | 30 of 30 | 30 of 30 |
| Kernel warnings | none in 3 runs | none in 3 runs | none in 3 runs |
| **Monitor mode and injection** | | | |
| Monitor mode on a set channel | 3 of 3 | 3 of 3 | 3 of 3 |
| Injection, 100-byte frames at the default rate, frames/s seen by a second radio | 4,774 (4,767-4,783) | 0 (0-0) | 0 (0-0) |
| Injection, 100-byte frames at the default rate, frames/s handed to the interface | 5,057 (5,044-5,069) | 1,482,129 (1,478,528-1,486,387) | 1,491,866 (1,488,998-1,496,192) |
| Injected 100-byte frames seen, % of those handed to the interface | 94.4 (94.2-94.6) | 0.0 (0.0-0.0) | 0.0 (0.0-0.0) |
| Injection, 1500-byte frames at the default rate, frames/s seen by a second radio | 491 (491-492) | 0 (0-0) | 0 (0-0) |
| Injection, 1500-byte frames at the default rate, frames/s handed to the interface | 754 (753-755) | 257,340 (256,051-258,253) | 257,519 (257,280-257,818) |
| Injected 1500-byte frames seen, % of those handed to the interface | 65.1 (65.0-65.2) | 0.0 (0.0-0.0) | 0.0 (0.0-0.0) |
| Injection with 24 Mbit/s requested in the radiotap header (100-byte frames), frames/s seen | 8,845 (8,823-8,867) | 0 (0-0) | 0 (0-0) |
| Frames seen at the requested 24 Mbit/s, % | 100 in 3 runs | none seen | none seen |
| Injected at 24 Mbit/s requested, frames seen, % of those handed to the interface | 98.0 (97.9-98.0) | 0.0 (0.0-0.0) | 0.0 (0.0-0.0) |
| Host CPU busy while injecting 100-byte frames, % of 12 CPUs (whole host, the second radio's VM included) | 1.2 (1.2-1.3) | 8.5 (8.5-8.6) | 8.4 (8.4-8.4) |

- After association the regulatory domain read DE (the access point's country) for this fork and stayed US for rtw88
  at both speeds, in every run.
- CPU is the whole host: the download server and the upload sink run on the same machine and are counted in it, so the
  core-ms per MB give the direction between drivers, not the driver's own cost.
- Setup: the station interface runs in its own network namespace and reaches the server through the access point and
  the wired network. The round order was this fork, rtw88 at USB 3, rtw88 at USB 2, then reversed, then forward again.
  The cases are those of the guest table. Association time is left out: moving this fork's interface into the
  namespace adds a scan just before it.
- Against rtw88 at USB 3, this fork downloads more in the sha256-checked transfer (62.5 against 57.8 MB/s) and is
  level in the 20 s downloads; rtw88 uploads more (75.3 against 62.6 MB/s). This fork's idle p99 ping is lower (3.5
  against 10.9 ms), it uses less host CPU per MB in both directions, and its slowest reconnect is shorter (4.2 against
  4.7 s). Ping beside a download is level. At USB 2, rtw88 moves about half as much, and its p50 ping beside a
  download is 94 ms against 28 to 38 ms at USB 3.
- Injection was measured later the same day in 3 more interleaved rounds, in the same order, with the same builds and
  USB speeds. The second radio is the one from the guest table, still in its own guest with aircrack-ng, listening on
  a 20 MHz channel in the 5 GHz band while the driver under test runs on the host. The cases are those of the guest
  table, with two differences: these runs put the interface in monitor mode straight after loading the driver, without
  associating first, and they leave out the capture case.
- This fork sends at the same airtime limits as in the guest: about 4,800 100-byte and 490 1500-byte frames/s at the
  default 6 Mbit/s, and 24 Mbit/s when the radiotap header asks for it. The sending program handed over about 5,060
  100-byte and 754 1500-byte frames/s; 94% and 65% of them went out (99% in the guest). The rest never reached the
  driver: while the driver holds its queue stopped, the host's default queue discipline (`fq_codel`) drops what waits
  in it, and its drop count matches the missing frames exactly in every run (2,574 of 50,688 100-byte frames in 10 s,
  10,120 in 20 s: CoDel's drop rate grows with time, so the share depends on how long a run lasts). Under a plain
  `pfifo` nothing is lost: every frame handed over is sent and the sending program is paced to the airtime. The
  driver's own counters miss nothing; the second radio saw over 99% of the frames the interface counted as sent.
  These runs predate c8a6cd1: the driver now keeps the frames it has no room for itself, charged to the sending
  program's socket, so the queue discipline holds nothing to drop and the sending program waits in `send()` under
  `fq_codel` too (not yet measured on this host).
- Unicast injection, measured the next day in 4 runs with the same setup: a QoS data frame whose QoS Control field says No Ack is sent once and at the broadcast rate, 9,220 to 9,280
  100-byte frames/s at 24 Mbit/s against 8,780 to 8,800 for broadcast frames. A unicast frame that asks for no ACK
  only through the radiotap NOACK flag is sent once too, but the chip waits out its ACK timeout after it (4,320 to
  4,390 frames/s); without the flag the chip retries, about 12 copies of each frame on the air. The 8814A's transmit descriptor has no
  field that tells the chip not to expect an ACK, so the frame itself has to say it.
- rtw88 0.6 sent nothing the second radio could see, at USB 3 or at USB 2, also after associating with the access
  point first. The monitor interface was on the channel asked for (36, 20 MHz) before and during the send, every
  `send()` succeeded (about 1.5 million frames/s) and the interface counted no transmitted frames. Its wireless device
  marks every 5 GHz channel "No IR" on this host; mac80211 does not transmit monitor frames on such a channel (not
  confirmed with a 2.4 GHz run). The rtw88 of the guest table, a newer tree on 6.18, injected 99.5%.
- The CPU row is the whole host. It includes the second radio's VM, which takes about 0.13 of this fork's 0.14 cores,
  and the sending program. rtw88's 8.5% is the sending program looping on a driver that never makes it wait.

## What this fork changes

<details>
<summary><b>Monitor mode and injection</b></summary>

| Change | Commit |
|:---|:---|
| `get_channel` op: `iw dev <if> info` and `iwconfig` report the channel, width and center frequency (upstream #156) | b5f27b2 |
| No kernel WARNING on every monitor channel set (dropped a `cfg80211_ch_switch_notify` call) | 79e8fda |
| 80 MHz monitor channels tune the correct primary channel; invalid 80 MHz requests are refused | b82fafe |
| Monitor capture keeps third-party data frames after any `ip link set down/up`, injection selftest, scan attempt or module reload (the RX filters used to close) | 52bfd4d, 4f16fee, 0a9ef67; 2f96b33 (resume and first open in monitor, code review only) |
| A CRC/ICV error frame no longer aborts the rest of a USB RX aggregate | f66f5f3 |
| Radiotap signal and bandwidth of an A-MPDU are those of the MPDU that measured them, the first one; the MPDUs behind it carry no signal, bandwidth or A-MPDU status by default, because nothing in the RX descriptor proves which PPDU they belong to (rtw88 and ath9k report no signal for such an MPDU either). `rtw_mon_ampdu_reuse=1`, set when the module is loaded, gives them the first MPDU's values, channel and A-MPDU reference when transmitter, rate and scrambler seed match, a match a sender can arrange; VHT MCS/NSS reported in the right user slot | a6a70e4 |
| Radiotap A-MPDU status field, on the first MPDU of an A-MPDU; on the MPDUs behind it only with `rtw_mon_ampdu_reuse=1` (the row above) | 75ed533 |
| Monitor frames are no longer dropped when the radiotap header did not fit (headroom reserved) | a2284f6 |
| Injection applies backpressure instead of silently dropping frames (`ENOBUFS` at first; how a sender is held back now: the row on injected frames that wait in the driver) | 81cf501 |
| Monitor RX byte and injected TX frame counters | 4ac1b41 |
| Injected frames with a malformed radiotap header (length below 8 or past the frame) or that are too large are dropped and counted in `tx_dropped`; a radiotap length below 8 used to hang the CPU | f33a1aa |
| An injected frame refused because TX is disabled counts in `tx_dropped`, not as sent (code review only) | 3bb3676 |
| Monitor frames that never reach the network stack (radiotap fill failure, full backlog) count as `rx_dropped`, not as received (backlog drop: code review only) | 0ce4099, b0b483f |
| The interface's `rx_packets` and `rx_bytes` count what was handed to the network stack, one per MSDU in Ethernet frame bytes: no management frames, an A-MSDU by its subframes, and a frame a full backlog refuses is dropped, not received (where the counts are taken checked in the source by `make check`; the counts themselves code review only) | 24dec98 |
| Radiotap carries the signal of each RX chain (one extended presence word per chain, the layout mac80211 uses) and leaves the signal out rather than report 0 dBm | 64cb723, 10ced75, 382ec16 |
| Injection through a monitor interface added with `iw ... type monitor` is memory safe and shares the bounded entry of the primary interface (code review only) | eb9b986, 40d6ada, 7ff2994 |
| Injected frames honor radiotap: the frame's own sequence number, no hardware retries unless `DATA_RETRIES` asks, and the requested `RATE`/`MCS`/`VHT` with width and coding (no rate fallback); verified on air with a second radio | 48a23d7, 4c5ef48, 384d2a3, aaf7b4a |
| Injected management frames are sent as given, never encrypted or PMF-protected with the driver's keys (code review only) | bf94985, fae5672 |
| An injected frame the driver has no room for waits in the driver, charged to the sending socket, not in the host's queue discipline: a blocking sender blocks and a non-blocking one gets `EAGAIN` whatever the qdisc, so the default `fq_codel` no longer drops frames the sender was told were accepted. A monitor interface added with `iw ... type monitor` has no qdisc (`noqueue`, as mac80211 sets up its interfaces). The frames that wait are bounded at 2048 and at the memory of 8 default send buffers; beyond either, the added monitor interface refuses the frame with `ENOBUFS` and the primary interface stops its queue until they are down to half. Frames that wait for an interface that is taken down, deleted or unplugged are dropped and counted in `tx_dropped` (the added interface's count no longer loses increments), and a queue stopped at the bound runs again when the interface leaves monitor mode (rules tested in user space against a model of the driver, with mutants, in `tools/mgnt-agg-test`. On hardware, injecting through the primary interface in monitor mode: 4,651 100-byte and 479 1500-byte frames/s, as before, with no frame accepted and then lost and no error other than `ENOBUFS`/`EAGAIN`; adding and deleting monitor interfaces logged no `Virtual device ... asks to queue packet`. A host whose default qdisc is `fq_codel` not yet measured) | c8a6cd1, 4ace9fd, 6999019, a9120a3, 1bd3506, 9562ccb, 92ecdbd |
| A monitor interface no longer stays deaf after a channel change that crosses the band (2.4 GHz <-> 5 GHz): the RF is retuned before the baseband changes band, and every retune ends by putting the RF sections back into receive. On a Raspberry Pi 1, 30 of 80 arrivals after a band change were deaf before; on the build that landed, 0 of 100, and 0 of 85 between channels 6 and 104 on its debug build. Not measured: arrivals on channel 140 and on 149 to 165, where nothing transmits at the test site (a second adapter transmitting there would settle it) | d6f017c, 682077d, 1808105, 8536fa0 |
| A monitor interface added with `iw phy <phy> interface add <name> type monitor` receives while the adapter's interface is in monitor mode (it received nothing before). The kernel log says when it stops and starts receiving with the interface's mode, a type or flags request on it no longer retypes the adapter's interface, and it is unregistered once, under RTNL, when the adapter goes (an unplug or a module unload could unregister it twice: read from the code; on hardware the module was removed 19 times with the interface present, 10 of them racing its delete, under receive load only and without KASAN). An added interface that is up and unread cost about 0.6% of one core at 115 to 275 frames/s, with no backlog drop | e7d7859, 60afa37, d82fd19, 7b8669d, c18efc3, b3da5d3 |
| Frames with an FCS error reach a monitor interface only when it asked for them (`iw dev <if> set monitor fcsfail`), per interface, as on a mac80211 driver, and the MAC hands them up only while an interface has the flag. A delivered one is still marked BADFCS in radiotap; one the adapter's interface did not ask for counts in `rx_skip_crc_err`, one an added monitor interface did not ask for in that interface's `rx_crc_errors`. Before, every one was delivered: about 5 to 28% of the frames in captures on one 2.4 GHz channel. On a Raspberry Pi 1, six 20 s rounds each: 0 such frames without the flag, 271 to 678 a round with it, good beacons a round within the spread in both. Open: an added interface that is down but has the flag keeps the MAC handing them up (CPU only); with `rtw_mon_ampdu_reuse=1` (without it no frame behind a first MPDU carries the signal fields), whether an A-MPDU whose first MPDU fails its FCS loses the signal fields of the frames behind it (4 such bursts in 1,403 with the flag, no good frame without signal in 7,078 without it, both captured while the fields were always reused: too few to decide; `rx_mon_ampdu_orphan` and `rx_mon_ampdu_orphan_burst` of `ethtool -S` count such frames in the driver now, and a capture on a link at the edge of its range settles it); frames with a good FCS and an ICV error are delivered as before (0 in 29,897 RX descriptors, none after a station session with keys, the case still to capture) | bea4d97, 8a717ff, f0c2e47 |

</details>

<details>
<summary><b>Stability</b></summary>

| Change | Commit |
|:---|:---|
| Adding or deleting a monitor interface no longer deadlocks (cfg80211 netdev registration) | 5ab57f7 |
| Monitor interface wdev freed in its destructor | 312a57f |
| Deleting the primary interface returns `-EOPNOTSUPP` instead of hanging; builds with `RTW_SINGLE_WIPHY` also add and delete station/AP netdevs without deadlocking (not tested on hardware) | 23e19fc |
| RX aggregate drops are counted and parsing continues after an skb allocation failure | cada676 |
| AP mode honors the VHT IEs from hostapd | cdb883a |
| `iw dev <if> scan` right after association returns: a scan answered from cache now completes after the scan request returns | f32465b |
| Module unload no longer logs RX URB warnings for the endpoints it disabled itself | acda77f |
| RX frames shorter than their FCS are dropped instead of wrapping the length (out-of-bounds read) | 1914162 |
| RX fragment reassembly is bounded by the first fragment's buffer and accepts only fragments that continue the same MSDU (heap overflow; which fragments join and what joining them may write tested in user space) | dbf022b, 43f8e94, d0adf5d, 0a0a992, 63b9b07 |
| The USB RX aggregate is walked by one bounds-checked parser and the length of a frame's header is decided in one place: packets with out-of-range descriptor fields, runts and frames shorter than their header or fixed fields are dropped alone, each counted by its reason, and the walk goes on. Tested in user space (`tools/rx-parser-test`) and on hardware by replaying 320 malformed transfers through a debug build | 7494cfe, fb4e090, 155c656, 1ffe8d6, f21de81, f3eb290, 41c104f, 4189570, cc7bc45 |
| One counter per RX drop reason in `ethtool -S`: the `rx_drop_*` add up to the driver's share of `rx_dropped`, the `rx_skip_*` count packets that never were frames for the stack (FCS errors nobody asked for: outside monitor mode, and in it without the monitor flag `fcsfail`, bad firmware reports, frames that fail software decryption, sequence numbers the reorder window skipped, frames whose association ended on their way, in a reorder queue, as a fragment to be queued, or before their TKIP MIC check (`rx_drop_assoc_end`), firmware reports past the bound of 64 waiting for the command thread (`rx_skip_c2h_queue`, 0 in every hardware run so far)) | 33f911f, 19aa96c, cc8770e, 7aa8f28, ecd5be3, 360d5a5, cff9c49 |
| `ethtool -S` also counts data frames other than EAPOL refused to a station whose 802.1X port is closed (`tx_drop_port`), and queued resets of the security state that found a newer connect's settings in place and left them (`sec_reset_stale`). Such a late reset used to clear the new settings, and the next association was rejected; on hardware 5 of 5 reassociations now connect at the first attempt | 2b6416c, ecc3c4f |
| A Block Ack Request, an unprotected control frame, moves a TID's reorder window only under the queue lock, only when the TID has a block ack session that a frame has placed, and only forward by less than half the sequence space, so a forged one can no longer make a station drop the frames that follow (host test only) | 923c5cd |
| Firmware reports in the RX stream are length-checked per report type and handled in place. A trace report could overflow a stack buffer, a rate report index past the station table and an IQK report complete an uninitialized completion (parser tested in user space; the handlers code review only) | 321a4f5, ce2a18c, d7b9b68, d3c4d01, 7c43a0a |
| Software decryption: a protected management frame is no longer used after its decryption failed and then freed twice; CCMP no longer overruns a 2 KB buffer for longer frames (tested in user space against known answers from OpenSSL's AES-CCM and against the driver's own encryption; software CCMP also run on hardware through the RX self-test of debug builds); a TKIP frame without its MIC and the packet number of an unprotected frame are no longer read past the frame (otherwise code review only) | 9f8bd6e, c8bd20c, d8d3b49, 47d48af |
| A reassembled frame that the reorder window refuses is freed instead of leaked; data frames without an LLC header are not converted to Ethernet; the EAPOL, session-tracking and A-MSDU subframe parsers stay inside the frame; the defrag queue is locked against station teardown; an A-MSDU subframe that gets no skb is counted and no longer takes the rest of the A-MSDU with it (the LLC header rule and the EAPOL, session-tracking and A-MSDU parsers tested in user space on buffers of exactly the frame's length; the reorder window, the defrag lock and the subframe skb code review only) | 2a326ec, ea17ddf, 0c2e750, ae1228e, ce56052, f7efb48, 78181fe |
| The session tracker reads TCP ports and flags only from a frame that carries them: IPv4 (version 4, an IHL of at least 5), not a later fragment of a datagram, whose IP header is followed by the middle of the segment, and a total length that covers both headers and ends inside the frame (host tests) | 9901a44, 6e26ad9, 34e5055 |
| TKIP Michael MIC: a frame whose station is gone is refused instead of taken unchecked, and one whose association ended on its way (station gone, its entry handed out again, or associated again) is dropped (`rx_drop_assoc_end`) and never reported as a MIC failure, so it cannot count toward TKIP countermeasures; the session is the one the station's lookup read, and a join that keeps the entry zeroes the pairwise key with that session ended; a unicast frame whose pairwise key is not in place (after such a join, before its handshake) is dropped, not checked with a zeroed MIC key; a failure names the frame's transmitter; every frame the check refuses is counted once; a unicast CCMP or TKIP frame, data or protected management, is decrypted and taken only while its station's pairwise key is in place; a join closes the 802.1X port, marks the key not installed and zeroes the TX key in one hold of the TX key lock, and drops the station's queued fragments after the session moved; while a replacement pairwise key waits for its set-key command a wrong MIC is dropped (`rx_drop_rekey`), not reported (host tests) | 292a3de, d2c8190, 360d5a5, b6be290, 4ab9f01, ba6b867, f1f2ef4, faeb944, 9875a1c, f4637e2, c2c67bd |
| A TKIP group key's RX MIC key changes with the RX walk held (on a station in one step with its key ID's RX key state) on every set-key path (cfg80211 and the wireless extensions, station and access point): a group-addressed frame is checked against the old MIC key or the new one, never against eight bytes half written, which an access point that rekeys its TKIP group key into the key ID in use could have reported as a MIC failure toward TKIP countermeasures. The WoWLAN GTK offload copy at resume, which no build of this tree makes, is not covered (source checks) | ddeaa96 |
| A key handed to the receive path is seen whole by the next frame on every CPU: the RX walk's lock bit is given up with the ordering of an unlock (it was a plain atomic clear, which orders nothing on multi-core ARM) (source checks) | d84bbe1 |
| With `CONFIG_TDLS=y`, software decrypts a TDLS peer's frames with the peer's key: it used the all-zero key of a new entry, which a forged frame could match (source checks; compile-checked with `CONFIG_TDLS=y`) | 6cb25c0 |
| An ad-hoc (IBSS) network that asks for encryption the driver cannot give is refused instead of joined open: a join that asks for privacy without static WEP keys or brings an RSN or a WPA element (a WPA-None network's join comes without the privacy flag), an ad-hoc network with WPA selected through the wireless extensions, and a key that is not a WEP key in ad-hoc mode. The driver installs no other keys for an ad-hoc network, and such a network's data went out in the clear or under an all-zero key (host test and source checks) | bd9efa3 |
| An ad-hoc (IBSS) network with static WEP keys is joined with its keys, not in the clear: the join put the open settings in place, and the kernel hands the keys to the driver only once the network is joined, so the station passed over the WEP network it was asked for, a network it started itself beaconed without privacy, and its frames went out unencrypted until the keys arrived. The keys are checked and put in place before the join; a key the driver refuses leaves none written and abandons the join with `-EINVAL`; an open ad-hoc network joins as before (source checks) | de7ef18 |
| Fast BSS transition (`CONFIG_RTW_80211R` builds; no default configuration has the code): a transition that finds no free station entry for the target AP changes nothing instead of writing through a NULL entry (source checks; compile-checked with `-DCONFIG_RTW_80211R`; the default build's 132 translation units preprocess to identical text with and without the change, `__LINE__` pinned) | 0af9617 |
| Fast BSS transition (`CONFIG_RTW_80211R` builds; no default configuration has the code): a station acts on an FT Action response only when it asked its AP for one, from that AP, protected when the link protects its management frames, naming the target AP it asked about, and only when the response fits whole into the copy handed to user space; one forged response ended the association, on a link that protects its management frames too. The target AP's entry gets the management frame protection flag from the RSN element the AP itself advertised in the scan, when both sides take part; nothing set it, so after a transition between two access points that protect their management frames the link sent robust management frames in the clear and took unprotected deauthentication, disassociation and robust action frames (both rules tested in user space with mutants, their call sites by source checks; compile-checked with `-DCONFIG_RTW_80211R`; the default build's 132 translation units preprocess to identical text with and without the changes, `__LINE__` pinned) | 024b9d9, 65867ef |
| Replay protection: a CCMP or TKIP frame (data, and unicast management frames under 802.11w) whose packet number is not above the last one its key accepted is dropped (`rx_drop_replay`). The number is checked where frames leave the reorder buffer, after decryption, for frames the MAC decrypted too; a key that replaces a key takes over once the hardware holds it, and for 1 s after that a frame the MAC decrypted whose packet number is not among the first 2^17 of the new key is taken for a leftover of the old key and dropped (`rx_drop_rekey`; a frame software decryption verified is judged by its own key; a leftover whose number falls inside that window can still be accepted once, and frames of the new key with a lower number are then replays); the fragments of one MSDU must carry consecutive numbers (state machine tested in user space; replays and fragment numbers run on hardware through the RX self-test of debug builds, with frames built from the session key; the key switch not yet run on hardware); a key handed over again while it is in place (same cipher and key bytes, as a retransmitted message 3 of the 4-way handshake brings it: the KRACK reinstall) keeps its packet numbers and is not written to the hardware again, the management group key (BIP, 802.11w) included, so a replayed handshake message cannot rewind the counter that protected broadcast deauthentication frames are checked against (the classification tested in user space; not run on hardware: a current wpa_supplicant never hands a key over twice); a block ack session that ends on our side (a DELBA we send, an idle session, a refused ADDBA) delivers its reorder queue before newer frames of the TID pass it, as one the peer ends does. `rx_drop_replay` also counts a retransmitted protected management frame, a duplicate that is dropped either way | cc55bbb, 2bce498, f8db684, 4c9b738, f6df91b, f1e1faa, 8077ce1 |
| FragAttacks class: unprotected data on a link with a key is dropped (`rx_drop_plaintext`), EAPOL is taken only when addressed to this station (an access point no longer forwards it), an A-MSDU to a group address, under WEP or TKIP, with subframes that do not add up or with a subframe addressed to an LLC/SNAP header is dropped as a whole (`rx_drop_amsdu`) and its subframes are checked for whom they are for, group-addressed fragments and protected frames without a cipher are dropped, a station's queued fragments are forgotten when it associates again or its key changes, and so are the frames that wait for its pairwise key on a WPA-PSK link (they were kept across the station's teardown, with pointers into it; only frames that software decryption verifies wait at all now); a group-addressed management frame is never decrypted with the group data key, and a frame counts as decrypted by the MAC only if the MAC names the cipher (gate, A-MSDU walk and the waiting rule tested in user space; plaintext, EAPOL, A-MSDU and fragment cases run on hardware through the RX self-test of debug builds; the waiting queue code review only) | 9dcdf1d, c66d3de, 9bd12c7, b79b05b, 071ea7a, aee3c14, 31475fa, 168152b, 97e37f5, 8f6e16e |
| Software CCMP authenticates the header fields the standard names: fragments other than the first and QoS frames with an HT Control field verify now (and are sent with a MIC a correct receiver accepts), the MIC of such a frame is no longer written 2 bytes past it, and a failed check no longer logs the MIC that would have passed (18 known-answer vectors from OpenSSL's AES-CCM, both directions) | c02dddf, b2ead10 |
| Management frame bodies: every search for an element or a WPS / Wi-Fi Direct / Wi-Fi Display attribute stays inside its buffer and copies out only what fits the destination (an attribute length near 65535 could hang the driver during a scan or copy about 4 GB; element lengths were copied unchecked into buffers of 2 to 255 bytes), action frames too short for the handler of their category are dropped (`rx_drop_mgmt_short`; a vendor-specific action of 4 to 6 bytes counts there too, though no handler would have read it), and the handlers that used a length or a count from the frame against their own buffers are bounded: authentication challenge text, HT capabilities in an association response, authentication fields behind an IV, the SSID of a probe request, the Wi-Fi Direct channel list, device info and group ID, the channel switch announcement, the Wi-Fi Display RTSP port and device information wherever they are read, the Wi-Fi Direct operating and listen channels, the channel-list walks of the one-channel concurrent configuration (one wrote into the received frame), the wildcard SSID of a Wi-Fi Direct probe request, the fixed fields of an FT Action response, the WPA and RSN dumps of a wireless extensions scan result (`CONFIG_RTW_LEGACY_IOCTL = y` builds). Software WEP decryption checks the ICV (it compared nothing). A beamforming report from an unknown station no longer dereferences NULL (walkers, the element and attribute getters built on them and the WEP ICV check tested in user space; the handlers code review only) | 3a8c0f6, 8f0b161, 298a620, 6775a23, 45bc9f5, 4eb8dd8, acdd637, 1276942, d5d3d52, e456134, fd2db9f, 415876c, 3b616d8, 60ec3e3, b964cb6, 4501c2b, 1bb2e44, 0fd2df1, c1ed0d6, 06722c1 |
| Shared-key authentication (access point): the answer to the challenge counts only if it came under WEP and decrypted with a key the access point holds, and the challenge is looked for behind the IV and before the ICV (a station without the key could answer unencrypted and be authenticated); the challenge is random for each attempt (it was the same 128 bytes for every station); a WEP frame naming a key ID that holds no key decrypts nothing, on the data path too (its RC4 key would be the IV alone, which the frame carries in clear). The decision is tested in user space; not run on hardware: the test rig has no shared-key client | e7b4dc2, fa7abac, 4a9e2ed |
| Element lengths outside the RX handlers: the Wi-Fi Display element of an association request or a P2P frame is searched in its whole length (it was cut to 8 bits, so the peer's RTSP port was not learned), the ERP element of the joined network inside its elements (12 bytes past them before), `dump_ies` hands its dumps only bytes of the buffer, merged P2P attributes keep a length past 255 bytes; as an access point the 802.11b-only rate filter no longer leaves 2 stale bytes in the beacon, the WMM element of the beacon is checked before it is written to, and a cfg80211 beacon without its fixed fields or a short `SET_AP_WPS_P2P_IE` private command is refused with `-EINVAL` instead of wrapping a length. Non-default builds (join-channel patch, 802.11r, repeater, TDLS): the DS, Mobility Domain, repeater and Wi-Fi Display elements are searched inside their frames (code review only) | e2a80f4, 37ca633, 9b7eb23, 0542b2a, 952db7c, dce8adb, c94560d, bd55d21, 4646ed2, da215d0, c958df5, b2f4ee6 |
| Lengths taken on trust beside the RX handlers. Frames and beacon data from user space: a management frame handed to cfg80211 for sending is refused with `-EINVAL` when it does not fit the management xmit buffer with what the driver appends (frames of up to 2304 bytes were copied into a 2048-byte buffer), and its action, Wi-Fi Direct, Wi-Fi Display and SAE fields are read only as far as the frame goes (a short public action frame wrapped a length to about 4 GB); beacon data shorter than its fixed fields, or with an SSID element of more than 32 bytes (it was copied over the stored element length), is refused before it replaces the staged network, its HT capabilities element is used only at its full length and kept at the size of the structure (up to 229 bytes were written past it), the VHT elements are appended only when they fit the element buffer, the WPA and VHT operation elements are read and written inside themselves, and the WPS element saved for the beacon and for probe responses is copied only as far as it was saved (the probe response took up to 255 bytes from behind it); the legacy hostapd and supplicant ioctls (`CONFIG_RTW_LEGACY_IOCTL = y` builds) refuse requests shorter than what their command reads and a WPS element no management frame has room for. Received frames: the beacon of the joined AP and the stored elements of a network being joined are walked inside their length, with the bytes each handler reads (WMM, HT operation, operating mode notification), the DTIM period is taken only from a TIM element that has it, the Notice of Absence and the one-byte Wi-Fi Direct attributes are read only when they have their bytes, a group owner lists only the secondary device types it kept and only the clients that fit one element in its own probe response (heap and stack overflow with three clients), a received Group ID is logged by its length. Non-default build: the repeater element is read only at its full length (the helpers these checks go through, and the driver's own width and action-frame parsers, tested in user space with mutants; received action frames with short bodies and beacons with short elements are part of the `rx_selftest` corpus and were replayed through the RX path on hardware, unassociated and in the name of the associated access point; the ioctl, send-frame and beacon-data paths are code review and compile only) | b0ccd42, 6b04199, 14a3ffc, 4f39e8d, fba25ca, a093c1e, 44269b2, da94817, 8478692, 9aafbee, 51ea7bf, bbe166e, e4621b8, 4605e15, 5145de2, 740c26e, 5af87a0, e6231a2, ec97727, 161cc91, 3f3c5d0, 95ce2b6, dbc339f, 250cb21, 192aa82, ed9ab80, b940250, 3500686, dca4188 |
| TX encrypts in software only when the registry asks for it or the key the frame uses is not in the hardware: a flag per station for its pairwise key and one per interface for the group key, kept by the code that writes and clears the key table. It followed the last received frame: one frame the MAC could not decrypt, from any sender, turned TX to software encryption, TX started in software until the first frame the MAC decrypted, and after a key left the hardware TX could still ask the MAC to encrypt with it, so the peer could decrypt nothing (on hardware: with the pairwise key cleared from the key table, pings pass without loss and their replies are decrypted in software) | ae989ef |
| An RX URB that fails to submit, to allocate or to complete is retried instead of lost; RX URB counters in `ethtool -S` (counters verified on hardware; retry paths code review only) | fc2f9fe, 04aabc9, 0883b86, 021b125, e8cf510 |
| A control frame whose transmitter address carries the bandwidth signaling bit (sounding announcements and PS-Polls of VHT peers) is matched to its station; it was dropped as from an unknown sender (helper tested in user space; run on hardware: a VHT access point's sounding announcements are matched to their station and counted in `bf_ndpa_rx`) | 309c79a |
| `ethtool -S` shows whether beamforming toward the station is in use: `bf_su_bfee` counts the beamformer peers the driver holds an entry for, `bf_ndpa_rx` the sounding announcements addressed to the interface (run on hardware against a VHT access point) | b807861 |
| The receive gain control's beacon-loss rule (the gain drops to its floor when a 2 s period brings too few of the AP's beacons) counts against the beacons due at the AP's beacon interval instead of a fixed 5. On a link that lost no beacon the fixed count took a growing share of the periods for a loss from an interval of 391 TU on (one in eight at 400 TU) and every period from 489 TU on, where the gain stayed at the floor for as long as the false alarms stayed under their limit. `rtw_dig_bcn_loss_pct` sets the share (25 by default, as before at 100 TU; 0 turns the rule off; writable while linked), and `ethtool -S` `dig_igi`, `dig_fa`, `dig_cca`, `dig_bcn`, `dig_bcn_loss_th`, `dig_bcn_loss` show the gain, the false alarms, the beacons and how often the rule fired (threshold, rule and hand-over tested in user space; the threshold and the percentage parameter run on hardware; the gain drop on real beacon loss is not yet run on hardware) | 64ca011, 7dc99de, 891a641, 24d996a |
| Closing or unplugging the adapter during a scan completes the scan instead of leaving cfg80211 a freed request (use after free; code review only); a scan on a monitor interface added with `iw` is refused with `-EOPNOTSUPP` | 0e7e8d3, 7076857, 03fdaec |
| A station freed in the middle of a fragmented frame returns its fragments to the pool (leak; code review only) | 42376e7 |
| An RX frame without an skb is dropped and counted; it used to be cloned from the USB aggregate, whose bytes the next transfer overwrote while the hardware checksum verdict still vouched for them (data corruption; code review only) | bce2915 |
| The interface rename private ioctl (`iwpriv <if> rereg_nd_name`) is removed from every build with the code behind it, which tore the interface down and registered it again; `ip link set <if> name` renames the interface (not yet run on hardware). 5acbac7 had bounded the name that ioctl copied (out-of-bounds read; code review only) | 5acbac7, 1d31bfc |
| TSSI trim values for 5 GHz channels 167-177 are no longer stored past their array (8822C/8812F calibration code built into this driver, not run on the 8814A; code review only) | 397d90f |
| Station downloads no longer stall at 0-3 MB/s when the driver's thermal calibration (IQK, 140-520 ms without RX or TX) runs during traffic: while linked, the station tells the AP it is away before the calibration and back after it, as a scan does, so the AP holds its frames instead of exhausting its retries and marking the station asleep; a channel switch from another thread waits for the calibration, and a signal no longer lets a thread skip the channel-switch or off-channel lock (calibrations forced under a same-AP flood on hardware, two runs: the AP exhausted its retries after 0 of 20 and 0 of 19 announced calibrations against 16 of 20 and 2 of 20 unannounced ones, and 0 of 10 against 3 of 10 and 0 of 10 downloads stalled until the keep-alive; in a TCP upload the AP held the station's ACKs for 9 s, until the step ended, after 0 of 5 announced against 5 of 5 unannounced calibrations; single-core host only). `ethtool -S` `rfk_away` counts the calibrations with an away/back due (device-wide: the same value on every interface) | d1cee07, 7cbfb42, 0a3b434 |
| A station that finds its AID in the TIM of its AP's beacons while it never announced power save tells the AP it is awake with a null frame: at each of the first 16 beacons of such a run, then every 16th, at most one per 50 ms counted in jiffies (up to one tick closer). `ethtool -S` `sta_tim_wake` counts the answers due (decisions, also when the frame could not be sent) | 1339fb2 |
| The keep-alive null frame goes out at once when a flow toward the station goes silent in both directions, and in the next two watchdog periods while the silence lasts (an AP that holds the station asleep without setting the TIM); no idle keep-alive is sent while a scan has the radio (the default build). `ethtool -S` `sta_flow_wake` counts the keep-alives due | 3e9adc8 |
| `iw dev <if> station dump` lists the AP on a station interface (it was empty); it and `iw dev <if> link` report the same fields, so the station entries of an AP or mesh interface gain the packet and failure counts (on hardware: a station interface lists its AP with the TX packet, retry and failure counts) | e3029c1, 5dcc704 |
| `iw dev <if> station dump` shows the station flags: as an access point or P2P group owner, a client's `authorized` (the 802.1X port the data path keeps, for an associated client), `authenticated`, `associated`, WMM/WME, MFP and short preamble; as a linked station the same for its AP without the preamble, which the driver does not keep for that entry; no flags in other roles, as before. Kernels before 4.0 are left as they were (rule tested in user space with mutants; not yet run on hardware) | 3470d00 |
| `tx bitrate` is the rate the firmware's rate adaptation uses now (legacy rate or HT/VHT MCS, streams, width, short GI), per station also in AP mode; it used to be the highest rate the association allows. Not reported until the firmware's first rate report for the station (on hardware: it changed between 780 and 650 Mbit/s during a run, VHT MCS 9 and MCS 7 with short GI on one 80 MHz link) | 01ca2c2 |
| `tx retries` and `tx failed` of a station come from the firmware's TX report in a default build. The firmware counts 16 bits per request and stops at 65535, so the driver asks on its own (`rtw_tx_report_poll=1`, the default): about a station once it has handed 16384 frames to the chip since its last request, sooner when the station retransmits a lot, so that no count reaches 65535 at any frame rate the air can carry (465,000 MPDUs a second), and not at all on an idle link. Asked every 100 ms instead, the round cost 5 % of a station download that keeps the CPU busy and was off by default; asked by frames it measured -0.5 % on hardware (three interleaved rounds), and `rtw_tx_report_poll=0` turns it off. Without it a query asks at most once a second, and the totals are a lower bound past 65535 frames between two queries. `ethtool -S` has `tx_acked`, `tx_retries`, `tx_failed` per interface and `tx_report_requests`, `tx_report_timeouts` per device. On hardware `tx_acked` + `tx_failed` grew by 79 to 99 % of the frames handed to the chip (`tx_packets`) over the same time, with no timeout and power save off. A counts report that arrives after its request was given up is still added to its station. A debug build's `tx_stat` proc file no longer keeps its wait context on the reader's stack and counts the firmware reports that no request took. A signal no longer lets a firmware command skip the command lock | 713d11b, f8ad8b5, 6ba5024, 0ee895c, b6b80ea, 4f2ec6b, 6c0ee83, e852293 |
| The station queries report the signal per RX chain (`signal: -52 [-54, -55, -60, -58] dBm` in `iw`), from the last OFDM, HT or VHT frame of the station (not yet run on hardware) | 26df929 |
| Data frames held back while a channel switch is pending, while a station interface links, or while the radar flag is set (`CONFIG_DFS_MASTER` builds) are started however the hold ends: a channel switch that is given up, a join that times out or is cut short, a radar flag cleared after its switch. They used to wait for the next transfer of any kind, a keep-alive null frame at worst. The device's interface state is read, counted and stored under one lock, so the end of one interface's linking is no longer lost to another interface's state change; a stopped monitor queue, and a transfer that collects injected frames, no longer wait for management buffers that are not on the bus (source checks and a model of the driver in `tools/mgnt-agg-test`; otherwise code review only) | 2ddedd7, 25bba3e, a3e8863, b89ea2c, 0e42c5c |
| A bulk-in transfer that goes on from one that filled the RX buffer is not walked: the RX walk read an RX descriptor from the middle of a packet, bytes of a frame's payload that its sender chooses. `ethtool -S` `rx_urb_after_full` counts the transfers that held frames and were given up, and the state is cleared when the chip is initialized again. A sender that keeps to the 802.11 length limit never fills the buffer (rule tested in user space with mutants in `tools/rx-parser-test`; debug builds apply it to the writes of `rx_selftest`. On hardware, over three saturated 60 s station downloads, `rx_urb_buf_full`, `rx_urb_after_full` and `rx_urb_bad_head` read 0: the completion handler's branch is not reached by standard traffic) | 1ba5378, 301b8b0, 0f10318, cf2c45a |

</details>

<details>
<summary><b>Performance</b></summary>

| Change | Commit |
|:---|:---|
| The MAC verifies RX TCP/UDP checksums (`ethtool -K <if> rx off` turns it off); STA download about +20% on a CPU-bound Raspberry Pi 1 | 5a494fa |
| Larger USB RX aggregates and 16 bulk-in URBs: about half the USB completions under heavy capture | c5da13c |
| Traffic LED updated at most once per tick | f72c977 |
| Fewer per-frame lookups and dispatches on the RX path | a00a139, b152581 |
| The files a frame passes through on its way in and out (the RX core, the USB walk, the station table, the transmit path) build at the kernel's -O2; the rest of the driver stays at -O1. CPU-bound station download on a Raspberry Pi: no regression (mean +2.5% over 3 interleaved rounds, inside the run-to-run spread) | 10b3747 |

</details>

<details>
<summary><b>Tooling</b></summary>

| Change | Commit |
|:---|:---|
| `tools/injection-selftest.sh --width 20\|40\|80` asserts channel, width and center frequency readback and fails on any kernel WARNING | 6955ff7 |
| `CONFIG_PROC_DEBUG=y` builds again (register dumps under `/proc/net/rtl8814au/`) | 683b4dd, c74c0f7 |
| The selftest also sends malformed frames and checks exact TX counts (`--malformed no` skips that phase) | 7f82b6f, 2a2bcf0 |
| The build reads kernel API shapes (cfg80211 ops, notify helpers, kthread, NAPI, USB driver fields) from the target kernel headers instead of version and RHEL checks, so kernels with backported changes build | 4559a40, eb280a4, 01a4179 |
| Builds on RHEL 8.10 and 9.9 and on mainline 7.2/7.3 (`wireless_dev` key/station ops, new remain-on-channel and mgmt-tx prototypes, `strncpy` removal); transmit callbacks have kCFI-correct prototypes | a45579d, 688e156, 57cc9d6, 87f8de9, b498e1d |
| Non-default builds: `CONFIG_TDLS=y` probes the `tdls_mgmt` link_id argument from the headers and builds without `CONFIG_TDLS_AUTOSETUP`; `CONFIG_RTW_WIFI_HAL=y` no longer uses `strncpy` | 9308a4f, 1fcb911, c4c3751 |
| `tools/rx-parser-test` builds the RX parser headers in user space under the address and undefined-behavior sanitizers and runs them against crafted, random and fuzzed input; `make mutants` removes each guard in turn and requires the tests to fail, `make pcap` has tshark check every radiotap header the driver can emit | 7c82ca4, 5d192f3, b1ef552 |
| `tools/sta-info-test` runs the TX rate decoder and its source order, the firmware TX report request, pacing and station re-check rules, the period of the driver's own round and the per-chain signal rule in user space under the sanitizers, over their inputs or against a model; `make mutants` removes each rule in turn and requires the tests to fail | 01ca2c2, f8ad8b5, b6b80ea, 26df929 |
| `tools/sec-epoch-test` runs the rule that a queued reset of the security state leaves a newer connect's settings alone, in user space under the sanitizers; `make mutants` removes each part of the rule in turn and requires the test to fail | ecc3c4f |
| `CONFIG_PROC_DEBUG=y` builds take RX transfers from `/proc/net/rtl8814au/<if>/rx_selftest` (needs `CAP_NET_ADMIN`), so the real RX path can be fed malformed input; `make corpus` in `tools/rx-parser-test` writes the transfers and what each must lead to | 5c03f48, 453c4a9 |
| Reproducible builds: no build-directory paths embedded in the module | 4ecd0bc |
| In station mode the crystal is tuned from the frequency offset of the two RX paths that report one; the average used to include two paths that always read zero, so tracking stopped with about half of the offset uncorrected | e2c8f9c |
| A robust management frame that needs protection (PMF) and cannot get it is dropped and counted as a TX drop; it used to be sent unprotected (code review only) | 58d4082 |
| A scan answered from cache no longer completes a newer scan request in its place, and each such scan gets its full completion delay (code review only) | abc5f9c, 1f3ede2 |
| Non-default builds: stopping the P2P device completes its pending scan (`RTW_P2P_GROUP_INTERFACE=1`); the SDIO management TX buffer ends at its allocated size (code review only) | f003698, ffbc0a9 |

</details>

## Known limitations

- 802.1X dynamic WEP is not supported: per-station WEP keys are refused with EINVAL on every path (nl80211, WEXT through cfg80211, the legacy ioctls), so a WEXT client does not fall back to installing one as a shared default key.
- An AP that falls back to 20 MHz for a legacy client does not switch back to 40/80 MHz.
- Little-endian hosts only. The build always defines `CONFIG_LITTLE_ENDIAN`, so a big-endian host would decode the PHY status bitfields in the wrong order. No big-endian target is supported or tested.
- Monitor captures carry no radiotap TSFT: the TSF the RX descriptor reports does not advance in monitor mode.
- Every interface the driver creates has a wiphy (phy) of its own (one wiphy for all only with
  `RTW_P2P_GROUP_INTERFACE=1`), so `iw ... interface add <name> type managed`
  (or `__ap`) is refused with `Operation not supported` (EOPNOTSUPP), as deleting one is. It never added one:
  it failed with `No such device` (ENODEV), and while the adapter was being plugged in or removed it could hang
  the host's networking (code review only). The interfaces are the ones the driver creates when it loads (two with
  `CONFIG_CONCURRENT_MODE`). A monitor interface can be added, one per adapter interface; a second one is refused
  with `Device or resource busy` (EBUSY).
- gcc builds of this tree are verified, 0 errors and 0 warnings, on RHEL 8.10 (4.18, gcc 8.5), RHEL 9.9 (5.14,
  gcc 11.5), Ubuntu 24.04's 6.8 and the Raspberry Pi's 6.1, and compile-only (no `Module.symvers`) on mainline 5.4,
  5.10, 5.15, 6.1, 6.6, 6.12, 6.14, 6.16, 6.18, 6.19, 7.2 and 7.3. Other RHEL 8/9 minor releases and mainline versions
  in between are not tested. Hardware testing covers the Raspberry Pi's 6.1, x86 KVM guests with the adapter passed
  through at USB 3 (mainline 6.18, and 7.3 with KASAN or kCFI), and Ubuntu 24.04's 6.8 on x86 bare metal at USB 3.
- clang (18, on 6.18) builds of this tree are verified with `CONFIG_CFI`, 0 errors and 0 warnings, also with warnings
  as errors (a kernel built with `CONFIG_WERROR`). That is a compile-time check, and a cast through `void *` hides a
  callback's type from it. The timer, work, tasklet and command-thread callbacks are therefore registered through
  typed parameters with no cast, so the compiler checks each one against the type it is called through. The module
  has also run on a kCFI kernel (mainline 7.3 built with clang 18 and `CONFIG_CFI`, in an x86 KVM guest with the
  adapter passed through at USB 3): load, association, downloads and uploads, and unload, with no CFI failure and no
  warning in the kernel log. clang covers the default configuration only.
- The Makefile no longer turns off the kernel's `-Werror=return-type`: a function that ends without its return value
  stops the build. The default configuration has none; should a non-default one stop there, `make
  KCFLAGS=-Wno-return-type` builds it as before. With DKMS (`install-driver.sh` uses it when it is installed), put the
  switch in the tree instead: add the line `ccflags-y += -Wno-return-type` to the top of the Makefile before running
  `install-driver.sh`, which copies the tree to `/usr/src`; DKMS builds from that copy, also for later kernels.
- Build options the default leaves off are compile-checked at most: see [Build options](#build-options). A build
  with `CONFIG_RTW_WIFI_HAL=y` is not verified on new kernels.
- The driver's own wireless extensions handlers and its device-private ioctls are compiled out by default
  (`CONFIG_RTW_LEGACY_IOCTL = n` in the Makefile); cfg80211 is the interface:
  - `iwconfig` works through the kernel's cfg80211 compatibility layer (`CONFIG_CFG80211_WEXT`). On an access point
    interface it no longer shows the ESSID, frequency or access point; `iw dev <if> info` does.
  - `iwconfig <if> txpower <value>`, and `iwconfig <if> power on|off` on a station, now reach the driver through the
    handlers of `iw dev <if> set txpower fixed` and `iw dev <if> set power_save`; they used to fail (code review
    only). The value is a fixed TX power in dBm, as with `iw dev <if> set txpower fixed`. `iwconfig <if> txpower off` blocks the
    radio through rfkill, which takes down every interface on the adapter; `txpower on` or a value unblocks it.
  - `iwpriv` lists no commands. Realtek's `rtl871xdrv` hostapd and wpa_supplicant drivers and the Android `DRIVER`
    commands lose their ioctls; only kernels that still pass device-private ioctls to the driver's `ndo_do_ioctl`
    reached them (the Raspberry Pi's 6.1 does not).
  - `CONFIG_RTW_LEGACY_IOCTL = y` builds them back in, and `CONFIG_MP_INCLUDED = y` turns it on; `iwpriv` also needs
    a kernel with `CONFIG_WIRELESS_EXT` and `CONFIG_WEXT_PRIV`. A build without `CONFIG_IOCTL_CFG80211` stops with an
    error unless it is on.
  - With those handlers, a join asked for while encryption was set is not made once a later setting turns
    encryption off before the scan ends (`iwconfig <if> essid X key off` after a protected network was asked for):
    the join would go out open. Ask again (`iwconfig <if> essid X`) to join on the settings now in place.
    A setting changed in the short window after the scan ends and before the join is sent still goes into that join:
    the join is made on the last settings asked for.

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
| Controls | Log level, LED, power saving, VHT (80 MHz AP), USB mode |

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

## Python SDK

`python/` holds `rtl8814au`, a Python client for this driver: one call per operation, JSON in and out, no `iw`,
`ethtool` or other program behind it. It reads and sets what scripts used to get from `iw` and `ethtool -S`
(adapters, interfaces, types, channels, monitor flags, counters, module parameters), says what the loaded build
supports before anything is sent, and reads monitor-mode frames with their radiotap fields. It needs Python
3.11 or newer and pyroute2.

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
  [capturing frames](skills/rtl8814au/references/capturing-frames.md), [tool export for LLM harnesses](skills/rtl8814au/references/llm-harness.md)
  and [the rest](skills/rtl8814au/references/index.md). [AGENTS.md](AGENTS.md) is its entry for coding agents.
- [docs/API.md](docs/API.md): every operation, generated from the catalog `api/openrpc.json`.

---

## Installation

<details>
<summary><b>Arch / Garuda / Manjaro</b> — pacman + DKMS</summary>

```bash
sudo pacman -S --noconfirm linux-headers dkms git iw
git clone https://github.com/Andrei-Dr/8814au.git
cd 8814au
sudo ./install-driver.sh
```

Note: If using Manjaro on RasPi4B/5B, use `linux-rpi4-headers` instead.

</details>

<details>
<summary><b>Ubuntu / Debian / Kali</b> — apt</summary>

```bash
sudo apt install -y linux-headers-$(uname -r) build-essential dkms git libelf-dev rfkill iw
git clone https://github.com/Andrei-Dr/8814au.git
cd 8814au
sudo ./install-driver.sh
```

For Kali on RasPi4B/5B, use `kalipi-kernel-headers` instead of `linux-headers-$(uname -r)`.

</details>

<details>
<summary><b>Fedora / CentOS</b> — dnf</summary>

```bash
sudo dnf -y install git dkms kernel-devel
git clone https://github.com/Andrei-Dr/8814au.git
cd 8814au
sudo ./install-driver.sh
```

</details>

<details>
<summary><b>openSUSE</b> — zypper</summary>

```bash
sudo zypper install -t pattern devel_kernel dkms
git clone https://github.com/Andrei-Dr/8814au.git
cd 8814au
sudo ./install-driver.sh
```

</details>

<details>
<summary><b>Raspberry Pi OS</b> — apt</summary>

```bash
sudo apt install -y raspberrypi-kernel-headers build-essential dkms git
git clone https://github.com/Andrei-Dr/8814au.git
cd 8814au
sudo ./install-driver.sh
```

</details>

<details>
<summary><b>Void Linux</b> — xbps</summary>

```bash
sudo xbps-install linux-headers dkms git make
git clone https://github.com/Andrei-Dr/8814au.git
cd 8814au
sudo ./install-driver.sh
```

</details>

<details>
<summary><b>Manual installation</b> — without install script</summary>

```bash
make clean
make
sudo make install    # if Secure Boot is OFF
sudo make sign-install  # if Secure Boot is ON
sudo reboot
```

To remove:

```bash
sudo make uninstall
sudo reboot
```

Note: Manual installs must be repeated after each kernel upgrade. Use `install-driver.sh` with DKMS for automatic rebuilds.

</details>

<details>
<summary><b>Secure Boot</b> — MOK enrollment</summary>

If Secure Boot is active, after `sudo make sign-install` you will be prompted for a password. On reboot:

1. MOK management screen appears → **Enroll key** → **Continue** → **Yes**
2. Enter the password from the install step

Fedora users may also need:

```bash
sudo mokutil --import /var/lib/dkms/mok.pub
```

See `FAQ.md` for more details.

</details>

---

## Driver Options

### Configuration

Module options go on one `options` line in `/etc/modprobe.d/8814au.conf`; the install script places that file, and
`sudo ./edit-options.sh` opens it. They are read when the module loads, so reboot or reload the module after a change:

```bash
# /etc/modprobe.d/8814au.conf
options 8814au rtw_switch_usb_mode=1 rtw_country_code=US

# one load with other values, without editing the file
sudo modprobe -r 8814au && sudo modprobe 8814au rtw_drv_log_level=4

# every option, and the values in use
ls /sys/module/8814au/parameters/
grep . /sys/module/8814au/parameters/rtw_tx_pwr_*
```

The options a monitor, injection or long-range setup needs most are in the table below. Every module parameter
the source has, with its default and one line on what it does, is in [`8814au.conf`](8814au.conf) under
"All module parameters"; `make check` fails when that list and the parameters in the code differ.

| Option | Default | What it does |
|:---|:---|:---|
| **Injection** | | |
| `rtw_inject_hold_us` | 0 (off) | Monitor injection: keep a frame up to this many microseconds (at most 5000) so that the frames behind it share its USB transfer. For a flood of small frames from a slow host. Read for every frame, so a write to `/sys/module/8814au/parameters/rtw_inject_hold_us` applies at once. |
| **TX power** | | |
| `rtw_tx_pwr_by_rate` | 0 (off) | The chip's power-by-rate table: 0 off, 1 on, 2 as the adapter's EEPROM says. Off, every rate of a rate section is sent at the section's calibrated power. |
| `rtw_tx_pwr_lmt_enable` | 0 (off) | The regulatory power limit tables: 0 off, 1 on, 2 as the adapter's EEPROM says. Off, no regulatory limit is applied to the TX power. |
| `iw dev <if> set txpower auto`, `limit <mBm>` or `fixed <mBm>` | auto | Not a module option: the TX power at run time, in dBm per transmit path (2000 is 20 dBm). `auto` is the calibrated power of each rate plus 1 dB, as this driver has always set it (with `rtw_tx_pwr_lmt_enable` on, that 1 dB is over the regulatory limit). `limit` keeps every rate at or under the value. `fixed` sets every rate to the value, also above its calibrated power, as far as the chip's power index goes. `iw dev` shows the power in force: that of the strongest rate on the current channel, as the calibration tables give it. |
| **Channels and country** | | |
| `rtw_country_code` | unset (no code) | Two-letter country code. It selects the driver's channel plan, unless the adapter's EEPROM enforces its own. |
| `rtw_channel_plan` | 0xFF (not set) | A Realtek channel plan ID, used when no country code is given. Not set, the plan is the one in the adapter's EEPROM, or the driver's default when it holds none. |
| `rtw_excl_chs` | 0 (none) | Channels the driver never uses, as a comma-separated list. |
| **Radio** | | |
| `rtw_switch_usb_mode` | 0 | 0 stay in the mode the adapter came up in, 1 switch from USB 2 to USB 3, 2 switch from USB 3 to USB 2. |
| `rtw_vht_enable` | 1 | 802.11ac: 0 off, 1 on, 2 forced on (the setting `8814au.conf` gives for an 80 MHz AP on 5 GHz). |
| `rtw_bw_mode` | 0x21 | Widest channel per band, 2.4 GHz in the low digit and 5 GHz in the high one: 0 is 20 MHz, 1 is 40 MHz, 2 is 80 MHz. |
| `rtw_join_narrow` | 1 (on) | Joining a 40 or 80 MHz AP: 1 listens for the AP's first beacon 20 MHz wide on its primary channel, as a scan does, and tunes the full width when one is heard; 0 tunes the full width at once. A beacon is a 20 MHz frame, and a receiver tuned wider takes in more noise: at one placement near the edge of an AP's range the adapter decoded some of that AP's beacons tuned 20 MHz wide and none tuned 80 MHz wide. Whether more joins succeed there with it is not measured yet. |
| **Throughput and logging** | | |
| `rtw_gro_flush_us` | 0 (off) | Lets GRO merge TCP segments across NAPI polls on a slow host (kernel 5.0 or later). See below. |
| `rtw_drv_log_level` | 1 | Kernel log detail, 0 (none) to 6 (everything). |
| `rtw_led_ctrl` | 1 | LED: 0 off, 1 blink, 2 on. |

On a slow host whose CPU limits downloads (a Raspberry Pi 1), `rtw_gro_flush_us=2000` (kernel 5.0 or later) lets GRO
merge TCP segments across NAPI polls: about 2.5% more download throughput in one download test and under 1% in
another (5 interleaved rounds), for up to a jiffy (10 ms at HZ=100) more latency on TCP data and milliseconds more on
a short TCP transfer. It is off by default; see `8814au.conf`.

### Build options

The Makefile and `include/autoconf.h` carry feature switches that the default build leaves off. This table says what
each one is worth in this fork:

- **supported**: the default configuration. It is built on every change and run on hardware.
- **compile-only**: the tree builds with the switch on (0 errors against the Raspberry Pi's 6.1 kernel). It is not
  run on hardware, and nothing here says that it works.
- **unsupported**: it does not compile. The build stops with an `#error` that names the switch and the reason
  (`include/drv_conf.h`).

| Switch | How to set it | Status |
|:---|:---|:---|
| (none: the default configuration) | `make` | supported |
| `CONFIG_CONCURRENT_MODE` (two interfaces on one adapter) | `make KCFLAGS=-DCONFIG_CONCURRENT_MODE` | compile-only |
| `CONFIG_TDLS` | `make CONFIG_TDLS=y` | compile-only |
| `CONFIG_RTW_80211R` (fast BSS transition), also with `CONFIG_RTW_WNM` | `make KCFLAGS="-DCONFIG_RTW_80211R -DCONFIG_RTW_WNM"` | compile-only |
| `CONFIG_MP_INCLUDED` (manufacturing test mode) | `make CONFIG_MP_INCLUDED=y` | compile-only |
| `CONFIG_MCC_MODE` (multi-channel concurrency; needs concurrent mode) | `make CONFIG_MCC_MODE=y KCFLAGS=-DCONFIG_CONCURRENT_MODE` | compile-only |
| `CONFIG_POWER_SAVING` | `make CONFIG_POWER_SAVING=y` | compile-only |
| `CONFIG_RTW_REPEATER_SON` | `make CONFIG_RTW_REPEATER_SON=y` | compile-only |
| `CONFIG_WOWLAN` (wake on WLAN) | | unsupported: the code does not compile and has never been run |
| `CONFIG_BT_COEXIST` | | unsupported: the Bluetooth coexistence sources are not in the tree |
| `CONFIG_FW_C2H_REG` | | unsupported: it does not compile for this chip, whose firmware reports arrive as packets |
| `CONFIG_RTW_MESH` | | unsupported: the mesh code does not compile against current kernels and has never been run |

Switches that are not in the table are not covered by it.

---

## Upgrading & Removal

<details>
<summary><b>Upgrade</b> — pull latest and reinstall</summary>

```bash
cd ~/src/8814au
sudo ./remove-driver.sh
git pull
sudo ./install-driver.sh
```

</details>

<details>
<summary><b>Remove</b> — uninstall driver</summary>

```bash
cd ~/src/8814au
sudo ./remove-driver.sh
```

</details>

---

## Troubleshooting

<details>
<summary><b>Arch/modern kernel binding conflict (AWUS1900/RTL8814AU)</b></summary>

Some modern kernels include an in-kernel `rtw88_8814au` driver that may bind to the same USB IDs as this out-of-tree `8814au` driver.
If both are active, behavior can be inconsistent.

Check current runtime state without changing anything:

```bash
./tools/runtime-healthcheck.sh
```

If the report shows both `8814au` and `rtw88_8814au` loaded, your system is in a mixed-driver state.
This repo now installs a blacklist file for `rtw88_8814au` during `install-driver.sh` to avoid future conflicts.

For maintenance windows where reboot is not allowed, you can hot-switch USB binding between drivers:

```bash
sudo ./tools/hot-switch-driver.sh --to native
sudo ./tools/hot-switch-driver.sh --to oot
```

The script captures pre/post snapshots for each action step under `/tmp/rtl8814au-switch-*`.

</details>

<details>
<summary><b>Zero-reboot runtime validation (multi-host)</b></summary>

Tools that check a running system without a reboot:

- `tools/runtime-healthcheck.sh`: baseline interface/driver/USB/rfkill/NetworkManager checks
- `tools/hot-switch-driver.sh`: live bind switch between native `rtw88_8814au` and out-of-tree `8814au` with pre/post snapshots
- `tools/injection-selftest.sh`: monitor channel readback and injection checks, including malformed radiotap frames the
  driver must drop (`--malformed no` skips those on drivers without the length checks)

All scripts preserve current kernel version and avoid reboot as part of normal operation.

</details>

<details>
<summary><b>`iw dev &lt;if&gt; info` missing channel/bandwidth fields</b></summary>

If channel fields are missing, first confirm link state:

```bash
ip -br link
iw dev
```

Some kernel/driver combinations omit channel details while the interface is `DOWN`.
The runtime healthcheck script prints this hint and the current interface state.

</details>

---

## WiFi Router Recommendations

<details>
<summary><b>Best practices</b> — security, channels, placement</summary>

| Setting | Recommendation |
|:---|:---|
| Security | WPA2-AES, WPA2/WPA3 mixed, or WPA3 — avoid WPA/TKIP |
| 2.4 GHz Width | 20 MHz fixed — avoid 40 MHz or auto |
| 2.4 GHz Channel | 1, 6, or 11 (check local congestion) — avoid auto |
| 2.4 GHz Mode | N-only if no legacy B/G devices remain |
| 5 GHz Channel | 36–48 or 149–165 for broadest device compat (US) |
| Network Names | Use different SSIDs for 2.4 GHz and 5 GHz |
| Router Placement | Centered, elevated, away from walls |

</details>

<details>
<summary><b>USB tips</b></summary>

- Try different USB ports if you encounter issues (rear ports preferred on desktops)
- Use USB 3.0 ports for USB 3 adapters
- Avoid USB 3.1 Gen 2 ports — most adapters tested with Gen 1 only
- Extension cables must match USB version; test without cable if issues arise
- RTL8814AU adapters draw significant power — a powered USB hub may help

</details>

<details>
<summary><b>Tx power expectations (RTL8814AU)</b></summary>

- Driver/module settings cannot legally override country regulatory limits.
- Reported dBm values are not a direct “watt slider”; adapter firmware, regulatory domain, and AP environment all affect effective range.
- For range improvements, prioritize antenna placement, USB 3.0 signal quality, and channel planning before changing power-related options.

</details>

<details>
<summary><b>Linux Mint connection stability hint</b></summary>

If roaming instability appears after driver upgrades, test pinning BSSID for the target network in NetworkManager and verify MAC randomization settings for that connection profile.

</details>

---

## Tested Distributions

This fork's own testing is listed under [Known limitations](#known-limitations): gcc builds on RHEL 8.10 and 9.9,
Ubuntu 24.04 and mainline 5.4 to 7.3, clang 18 builds on 6.18, and hardware tests on the Raspberry Pi's 6.1, in x86
KVM guests on mainline 6.18 and 7.3, and on x86 bare metal with Ubuntu 24.04's 6.8.

<details>
<summary><b>Distributions reported for the upstream driver</b> (morrownr/8814au's list, not retested on this fork)</summary>

| Distribution | Kernel(s) |
|:---|:---|
| Arch Linux | 5.4, 5.11, 6.6 |
| Debian | 5.10, 5.15, 6.1, 6.6 |
| Fedora 38 | 6.2 |
| Manjaro | 5.15 |
| openSUSE Tumbleweed | 5.15 |
| Raspberry Pi OS | 2023-12-05 (ARM 32/64) |
| Ubuntu 22.04 / 22.10 | 5.15, 5.19, 6.2, 6.5 |
| Void Linux | 5.18 |

</details>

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
