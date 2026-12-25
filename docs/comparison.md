# Compared with other drivers

The same adapter with this driver and others, measured side by side. Back to the [README](../README.md).

## x86 KVM guest, USB 3 passthrough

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

## Bare metal, Ubuntu 24.04 (6.8)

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

## Raspberry Pi 1, USB 2

<!-- cmppi:begin -->
The same ALFA AWUS1900 and the same access point on a Raspberry Pi 1 (one ARMv6 core at 700 MHz, USB 2, kernel 6.1), measured on 2026-12-25 with this fork at 4448428. Where the Pi's CPU is the limit (the CPU rows), a higher MB/s is also less CPU work per byte. The charts of this fork's download per landing are in the [README](../README.md#how-it-compares) and [benchmarks.md](benchmarks.md); this section is the cross-driver table. The download server is wired.

| Arm | Driver | Version measured |
|:---|:---|:---|
| This fork | this repository, 4448428 | `4448428` |
| Baseline | morrownr/8814au, the commit this fork branched from | `1840d7b` |
| rtw88 | lwfinger/rtw88, the out-of-tree mac80211 driver (rtw88_8814au) | `f1dd7c3a5b87` |
| aircrack-ng | aircrack-ng/rtl8812au, branch v5.6.4.2 | not run, see below |

3 rounds with a reboot before every driver, the driver order a Latin square (every driver once in every position). Each cell is the median of the rounds, with the lowest and highest round in brackets where measured. Access point: 802.11ac router, 5 GHz channel 44, 80 MHz.

| Metric | This fork (4448428) | Baseline | rtw88 |
|:---|:---|:---|:---|
| **Throughput** | | | |
| Station download, 40 s over HTTP, MB/s | 26.06 (25.13-26.18) | 17.57 (17.19-18.02) | 13.91 (13.86-14.65) |
| CPU busy during that download, % | 99.9 (97.1-99.9) | 99.7 (99.6-99.9) | 97.4 (96.7-99.6) |
| 150 MB downloads that failed their sha256 check | 0 of 3 | 0 of 3 | 0 of 3 |
| Upload, MB/s | 12.16 (12.07-12.33) | 9.02 (9.01-9.41) | 10.02 (9.81-10.12) |
| CPU busy during the upload, % | 99.9 | 100.0 (99.8-100.0) | 99.9 (99.9-100.0) |
| **Latency** | | | |
| Ping RTT idle, p50, ms | 3.17 (3.17-3.18) | 4.17 | 3.19 (3.18-3.19) |
| Ping RTT idle, p99, ms | 18.10 (17.80-19.80) | 18.20 (18.00-19.40) | 7.30 (7.18-9.68) |
| Ping RTT during a download, p50, ms | 8.12 (7.79-9.06) | 7.50 (4.71-8.68) | 4.92 (4.70-5.98) |
| Ping RTT during a download, p99, ms | 23.20 (18.10-31.80) | 38.30 (38.00-84.40) | 37.30 (36.50-37.80) |
| Association time, s | 5.7 | 5.7 | 9.2 (9.2-9.3) |
| **Resource use and stability** | | | |
| Scans that failed | 0 of 15 | 0 of 15 | 0 of 15 |
| CPU busy, associated and idle, % | 1.2 (1.2-2.2) | 2.1 (1.3-2.6) | 1.5 (0.5-1.6) |
| Kernel warnings per test, lines | 0 | 2 | 0 |

Where this fork is behind, in these runs (a difference counts when the lowest-highest ranges of at least 3 rounds do not overlap):

- Ping RTT idle, p99: 18.10 ms against 7.30 (rtw88, 2.5 times higher).
- Ping RTT during a download, p50: 8.12 ms against 4.92 (rtw88, +65%).

Where it is ahead:

- Station download, 40 s over HTTP: 26.06 MB/s against 17.57 (Baseline, +48%) and 13.91 (rtw88, +87%).
- Upload: 12.16 MB/s against 9.02 (Baseline, +35%) and 10.02 (rtw88, +21%).
- Ping RTT idle, p50: 3.17 ms against 4.17 (Baseline, -24%).
- Ping RTT during a download, p99: 23.20 ms against 38.30 (Baseline, -39%) and 37.30 (rtw88, -38%).
- Association time: 5.7 s against 9.2 (rtw88, -38%).
- Kernel warnings per test: 0 lines against 2 (Baseline).

Level within the rounds' spread: Ping RTT idle, p50 (rtw88); Ping RTT idle, p99 (Baseline); Ping RTT during a download, p50 (Baseline); Association time (Baseline); CPU busy, associated and idle (Baseline, rtw88); Kernel warnings per test (rtw88).

- aircrack-ng v5.6.4.2 was not run again: it hung the Pi in 2 of 2 runs on 2026-12-13 (a hardware watchdog reset, inferred from the log stopping with no shutdown lines). The same build completed once on 2026-12-04 with an earlier revision of the test scripts; that run is not pooled. No cause is claimed.
- This fork and the baseline ran with the test rig's load option `rtw_adaptivity_en=0` (EDCCA, the energy-detect channel-busy check, off), which for the baseline is not exactly as it ships. rtw88 ran as it ships, with EDCCA on (adaptivity mode 1, ETSI rules), which may cost it throughput. Power save was off for all. Receive checksum offload and USB buffers are as each driver ships them: the offload is on for this fork, off for the baseline and rtw88.
- MB/s is 10^6 bytes per second.
- Against the v1.2.2 rounds of 2026-12-24 on the same setup, every round of this run had a lower download for this fork and a higher one for morrownr/8814au and for rtw88. Two interleaved checks, each in one session, ran v1.2.2 against an earlier version of this batch and had the batch version lower in most pairs (rows "v1.2.2 against 2f45a4b: station download, the two interleaved in one session" and "v1.2.2 against 4e1dafc: station download, the two interleaved in one session" in [All measured changes](benchmarks.md#measured-changes)). Every round of this run also had a lower ping round trip during a download, p99, for this fork than any round of v1.2.1 or v1.2.2. A shorter interleaved check of v1.2.1 against v1.2.2 had v1.2.2 lower at that p99 in every pair (row "v1.2.2 against v1.2.1: ping round trip beside a download" in [All measured changes](benchmarks.md#measured-changes)).

<!-- cmppi:end -->

### The original driver against this fork, two bands

A separate session on the same Pi on 2026-12-08, with this fork's main at a pre-v1 build (`0c16dec4`) against the
baseline as it ships: 2 ABBA blocks per band, 4 runs per build, download from the router (not the HTTP download above),
5 GHz channel 44 at 80 MHz and 2.4 GHz. A Wi-Fi source shared the air, so compare the two builds only.

| Band | This fork (main, pre-v1) | Baseline | Reassociations completed, this fork / baseline, of 20 |
|:---|:---|:---|:---|
| 5 GHz, MB/s, mean (range) | 22.82 (21.28-23.55) | 16.85 (16.21-17.27) | 20 / 0 |
| 2.4 GHz, MB/s, mean (range) | 13.85 (13.27-15.30) | 14.05 (13.28-15.05) | 20 / 1 |

At 5 GHz every run of this fork was above every baseline run, both CPU-bound. At 2.4 GHz the two are level within the
runs' spread (this fork -1.4%), at 62.8% CPU against 89.5%. The baseline hit two kernel warnings in every case row;
this fork none.

A later single run on 2026-12-19 gave the baseline 17.90 MB/s on 5 GHz channel 44 at 80 MHz (CPU 99.7% busy); this
fork's v1.2.0 landing gate, a single run on 2026-12-20, gave 26.45 MB/s (99.6% busy). These are two single runs in
different sessions, so they are not a head-to-head.
