# Benchmarks

Every measured change of this fork on the Raspberry Pi 1, with its evidence, the charts, and main's station
download per landing. This driver against the others: [comparison.md](comparison.md). Back to the
[README](../README.md).

## Measured changes

<!-- glance:begin -->

Measured on a Raspberry Pi 1 (kernel 6.1) with an ALFA AWUS1900: one core and USB 2, with its CPU the limit in every download test, so more MB/s there is also less CPU per MB. USB 3 is measured outside these tables: in the four-driver comparison of [comparison.md](comparison.md) (non-debug 6.18 and 6.14 guests), and on the v1 module (159f0bbf, 2026-12-12) in a KVM guest on an x86_64 host: non-debug Linux 7.3, 4 vCPUs, the adapter enumerated at USB 3 (5 Gbit/s) on the host and passed through to the guest, the same 5 GHz AP as the earlier run (channel 52, 1300 Mbit/s link), downloaded 76.9 to 80.9 MB/s and uploaded 519 to 584 Mbit/s in three 20 s rounds each; what limited those numbers was not measured. The numbers published here before (at b5fca7c, 40.6 to 41.2 MB/s down and 151 to 180 Mbit/s up) were measured in a KASAN debug guest and are retired by this run.

**Current main (1932338, 2026-12-24)**

| Measurement | Value | n | How |
|:---|:---|:---|:---|
| Station download | 25.95 MB/s | 1 | one gate run, HTTP download with a sha256 check, CPU 99.8% busy |
| Station download, cost case | 26.28 MB/s | 2 | mean of the cost case's download windows, 26.19-26.38 MB/s |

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

Each row compares a build with the change against the same tree without it, on the same rig in the same session, or one build with the change switched off and on where the Evidence says so; the cross-driver comparison is in [comparison.md](comparison.md). Every row here and in the full table below it is development history: each was measured on the build of the change it names before the v1 batch landed (each landing's date is in the note under the per-landing chart below); the v1 module's own numbers in this block are the USB 3 measurements at the top and the Current main table.

```mermaid
xychart-beta horizontal
    title "Station download on the Raspberry Pi 1, original driver to 2f45a4b"
    x-axis ["original driver", "before the parser", "RX parser", "RX CPU series", "48K aggregation", "adaptive", "2f45a4b"]
    y-axis "MB/s" 0 --> 30
    bar [17.90, 19.69, 20.30, 22.19, 24.66, 24.78, 25.95]
```

HTTP download with a sha256 check; the Pi's CPU is the limit in every bar. The bars come from different sessions, so the chart is a progression, not one comparison. The first and last bars are single runs, each with its setup and date in the list below. The bars between are landed steps, each an A/B pair measured in its own session (mean of 3 interleaved rounds per build); the pairs do not join up: a step's After and the next step's Before are different runs, as the pair list shows. Earlier steps (the checksum offload, the larger RX batches) were measured in sessions that share no build with this chain, so they are not chained in. Each pair measured in one session, MB/s: 19.69 → 20.30 (RX parser, n=3); 20.05 → 22.19 (RX CPU series, n=3); 22.17 → 24.66 (48K aggregation, n=3); 24.71 → 24.78 (adaptive, n=3). Single bars, MB/s: original driver 17.90 (morrownr/8814au at 1840d7b as it ships, RX checksums left to the CPU, CPU 99.7% busy, 5 GHz channel 44, 80 MHz, measured 2026-12-19, n=1); 2f45a4b 25.95 (2f45a4b (5 GHz channel 44, 80 MHz) = 1932338, landed 2026-12-24, n=1).

**Same session, the original driver against this fork's main**: 5 GHz download from the router: 16.85 MB/s → 22.82 MB/s (+35.4%); 2.4 GHz download from the router: 14.05 MB/s → 13.85 MB/s (-1.4%); CPU busy during the 2.4 GHz download: 89.5% → 62.8% (-26.7 points); reassociations completed: 1 of 40 → 40 of 40 (+39); case rows with kernel WARNING splats: 32 of 32 → 0 of 32 (-32), n=4 per build. One session on the Raspberry Pi 1 on 2026-12-08, 2 ABBA blocks per band, 4 runs per build: download from the router (not the chart's sha256 download), 5 GHz channel 44 at 80 MHz and 2.4 GHz. At 5 GHz every main run was above every original-driver run, both CPU-bound; at 2.4 GHz the two are level within the runs' spread. A Wi-Fi source shared the air, so the absolute MB/s are bound by it: compare the two builds only. The original driver hit two kernel WARNING splats (rtw_get_scch_by_cch_offset, cfg80211_ch_switch_notify) in every case row, main none. Main is a pre-v1 build.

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

```mermaid
xychart-beta horizontal
    title "Station download on main, per landing"
    x-axis ["e2e309e", "session", "teardown", "correctness", "injection", "monitor RX", "security+SDK", "v1", "v1.0.1", "v1.1.0", "v1.2.0", "v1.2.1", "v1.2.2", "2f45a4b"]
    y-axis "MB/s" 0 --> 30
    bar [24.51, 24.79, 24.88, 25.87, 25.99, 26.01, 23.92, 24.75, 24.69, 26.47, 26.45, 26.18, 26.51, 25.95]
```

One bar per landing on main, oldest first: the landed tip's own HTTP download with a sha256 check (its gate run, or the mean of its rounds as an A/B arm): e2e309e (2026-12-06) 24.51 MB/s, n=3; session fixes = bcee223 (2026-12-07) 24.79 MB/s, n=3; teardown fixes = fcedad2 (2026-12-07) 24.88 MB/s, n=1; correctness fixes = 555485d (2026-12-08) 25.87 MB/s, n=1; injection backpressure and -O2 = 92ecdbd (2026-12-08) 25.99 MB/s, n=1; monitor RX fixes = 4ab8489 (2026-12-09) 26.01 MB/s, n=1; v1: security and SDK (5 GHz channel 52, 80 MHz) = a787ca4 (2026-12-10) 23.92 MB/s, n=1; v1 (5 GHz channel 52, 80 MHz) = 9ef1bb1 (2026-12-12) 24.75 MB/s, n=1; v1.0.1 = 1d905e6 (2026-12-13) 24.69 MB/s, n=1; v1.1.0 = 703ce5b (2026-12-19) 26.47 MB/s, n=1; v1.2.0 = 311026d (2026-12-20) 26.45 MB/s, n=1; v1.2.1 = 6fe17b3 (2026-12-21) 26.18 MB/s, n=1; v1.2.2 = 1c94220 (2026-12-24) 26.51 MB/s, n=1; 2f45a4b = 1932338 (2026-12-24) 25.95 MB/s, n=1. The bars come from different sessions, so they are not a same-session comparison; each landing's A/B against the main before it is.

<details>
<summary><b>All measured changes</b> (38 rows)</summary>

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
| The original driver against this fork | This fork's main at 0c16dec4 (pre-v1) against the original driver, morrownr/8814au at 1840d7b as it ships | 16.85 MB/s; 14.05 MB/s; 89.5%; 1 of 40; 32 of 32 | 22.82 MB/s; 13.85 MB/s; 62.8%; 40 of 40; 0 of 32 | +35.4% MB/s; -1.4% MB/s; -26.7 points; +39 of 40; -32 of 32 | 4 / 4 | One session on the Raspberry Pi 1 on 2026-12-08, 2 ABBA blocks per band, 4 runs per build: download from the router (not the chart's sha256 download), 5 GHz channel 44 at 80 MHz and 2.4 GHz. At 5 GHz every main run was above every original-driver run, both CPU-bound; at 2.4 GHz the two are level within the runs' spread. A Wi-Fi source shared the air, so the absolute MB/s are bound by it: compare the two builds only. The original driver hit two kernel WARNING splats (rtw_get_scch_by_cch_offset, cfg80211_ch_switch_notify) in every case row, main none. Main is a pre-v1 build |
| Latency | v1.2.2 against v1.2.1: ping round trip beside a download, a check of the driver comparison's load-latency row | 46.6 ms p99; 7.85 ms p50 | 35.5 ms p99; 7.83 ms p50 | -23.8% p99; -0.2% p50 | 4 / 4 | One session, the two releases interleaved (v1.2.1, v1.2.2, v1.2.2, v1.2.1, v1.2.1, v1.2.2, v1.2.2, v1.2.1), one run each: a 25 s HTTP download with pings 0.2 s apart; v1.2.2's p99 was lower in 4 of 4 adjacent pairs; a check, not a code change |

Every measured change on the main branch that the test log compares within one session; repeated or secondary readings of the same comparison are left out. n counts runs per build, or forced calibrations or rounds where the Evidence says so; rows with n = 1 are single runs and read as indications only. A row measured on an earlier form of its commits says so in the Evidence. Values are means unless shown as a range. As in the table above, every row here is history measured on a pre-v1 build.

</details>

<!-- glance:end -->

The correctness, injection and monitor RX bars were measured with the Raspberry Pi beside a different AP, on 5 GHz channel 44, 80 MHz (the injection bar also with a stand-in HTTP source), and do not compare with the other bars. The security+SDK and v1 bars were measured on 5 GHz channel 52, 80 MHz; the first three bars most likely were too, before the Raspberry Pi moved (inferred from their signal level; their gate outputs record no channel). Those five read 24.51 MB/s (e2e309e, mean of 3 rounds), 24.79 MB/s (session fixes, mean of 3 rounds), 24.88 MB/s (teardown fixes, one run), 23.92 MB/s (security+SDK, one run) and 24.75 MB/s (v1, one run). All bars will be re-measured in one session on one setup.
