# 8814au

**Linux Driver for USB WiFi Adapters based on the RTL8814AU Chipset**

[![license](https://img.shields.io/badge/license-GPL-brightgreen.svg)](LICENSE) ![kernel](https://img.shields.io/badge/kernel-5.4%2B-blue.svg) ![arch](https://img.shields.io/badge/arch-x86__64%20%7C%20arm%20%7C%20arm64-orange.svg) ![dkms](https://img.shields.io/badge/DKMS-supported-purple.svg)

Fork of [morrownr/8814au](https://github.com/morrownr/8814au) that works through the whole driver for correctness,
stability and performance: monitor mode and packet injection, the receive and transmit paths in station and access
point modes, counters and status reporting, and builds across kernels and distributions. In a four-driver comparison at
`9cd3804` (pre-v1, KVM guests over USB 3, below) with its base, rtw88 and aircrack-ng's rtl8812au, it was the only
one of the four to put a mean 99.3% of the 100-byte and 99.0% of the 1500-byte frames it accepted for injection on
the air (no round below 97.9%), send them at the rate the radiotap header asked for, and use 0.9% of 4 vCPUs
while injecting the 100-byte frames. The changes are tested on real hardware (kernel 6.1 on a Raspberry Pi 1 with an ALFA AWUS1900) unless marked
otherwise, with the numbers behind them, shortfalls included, in [docs/benchmarks.md](docs/benchmarks.md);
[Known limitations](docs/limitations.md) says which kernels the build is verified on.

## What changed, measured

<!-- highlights:begin -->

Each line is one change measured on the Raspberry Pi 1 in one session: against the same tree without it, or, for the stalls, one test build with its fixes switched off and on. n is runs per build (for the stalls, forced calibrations per arm); all were pre-v1 builds.

- **Upload stalls during the thermal calibration**: 5 of 5 stalled → 0 of 5 stalled (-5 stalled), n=5.
- **TCP upload, 128 KB writes**: 5,355 frames/s → 8,999 frames/s (1.68x frames/s); 129.3k cycles/frame → 63.0k cycles/frame (0.49x cycles/frame), n=3; 1448-byte writes show no change beyond noise.
- **Injection, frames sharing a USB transfer**: 88.7k cycles/frame → 50.2k cycles/frame (-43.4% cycles/frame); 56.2% CPU → 32.3% CPU (-23.9 points CPU), n=3; at 100% CPU no change; measured before its review fixes.
- **Injection, the stopped queue woken early**: 120.6k cycles/frame → 88.6k cycles/frame (-26.5% cycles/frame); 77.5% CPU → 57.1% CPU (-20.4 points CPU), n=3.
- **Station download, the RX CPU series**: 20.05 MB/s → 22.19 MB/s (+10.7%), n=3.
- **Station download, 48K RX aggregation**: 22.17 MB/s → 24.66 MB/s (+11.2% MB/s); 3.33 ms idle ping (min) → 4.24 ms idle ping (min) (+0.9 ms idle ping (min)), n=3.
- **Monitor capture under a downlink flood**: mean 17,025 drops → mean 1,484 drops (11.5x fewer drops), n=3.
- **Idle ping, RX aggregation off while idle**: 4.46 ms min → 1.83 ms min (-2.6 ms min), n=3; the Before is the 48K build; measured before its review fixes.

Each with its evidence, and every other measured change, including the ones that cost something: [docs/benchmarks.md](docs/benchmarks.md#measured-changes).

<!-- highlights:end -->

## How it compares

### On the Raspberry Pi 1, from the original driver to the newest landing on main

<!-- progression:begin -->

```mermaid
xychart-beta horizontal
    title "Station download on the Raspberry Pi 1, original driver to 4448428"
    x-axis ["original driver", "before the parser", "RX parser", "RX CPU series", "48K aggregation", "adaptive", "4448428"]
    y-axis "MB/s" 0 --> 30
    bar [17.90, 19.69, 20.30, 22.19, 24.66, 24.78, 26.06]
```

HTTP download with a sha256 check; the Pi's CPU is the limit in every bar. The bars come from different sessions, so the chart is a progression, not one comparison. The first and last bars are single runs, each with its setup and date in the list below. The bars between are landed steps, each an A/B pair measured in its own session (mean of 3 interleaved rounds per build); the pairs do not join up: a step's After and the next step's Before are different runs, as the pair list shows. Earlier steps (the checksum offload, the larger RX batches) were measured in sessions that share no build with this chain, so they are not chained in. Each pair measured in one session, MB/s: 19.69 → 20.30 (RX parser, n=3); 20.05 → 22.19 (RX CPU series, n=3); 22.17 → 24.66 (48K aggregation, n=3); 24.71 → 24.78 (adaptive, n=3). Single bars, MB/s: original driver 17.90 (morrownr/8814au at 1840d7b as it ships, RX checksums left to the CPU, CPU 99.7% busy, 5 GHz channel 44, 80 MHz, measured 2026-12-19, n=1); 4448428 26.06 (4448428 (5 GHz channel 44, 80 MHz) = 4448428, landed 2026-12-25, n=1).

**Same session, the original driver against this fork's main**: 5 GHz download from the router: 16.85 MB/s → 22.82 MB/s (+35.4%); 2.4 GHz download from the router: 14.05 MB/s → 13.85 MB/s (-1.4%); CPU busy during the 2.4 GHz download: 89.5% → 62.8% (-26.7 points); reassociations completed: 1 of 40 → 40 of 40 (+39); case rows with kernel WARNING splats: 32 of 32 → 0 of 32 (-32), n=4 per build. One session on the Raspberry Pi 1 on 2026-12-08, 2 ABBA blocks per band, 4 runs per build: download from the router (not the chart's sha256 download), 5 GHz channel 44 at 80 MHz and 2.4 GHz. At 5 GHz every main run was above every original-driver run, both CPU-bound; at 2.4 GHz the two are level within the runs' spread. A Wi-Fi source shared the air, so the absolute MB/s are bound by it: compare the two builds only. The original driver hit two kernel WARNING splats (rtw_get_scch_by_cch_offset, cfg80211_ch_switch_notify) in every case row, main none. Main is a pre-v1 build.

<!-- progression:end -->

<!-- cmp:begin -->
### Compared with other drivers on the Raspberry Pi

The same Raspberry Pi 1 (one ARMv6 core at 700 MHz, USB 2, kernel 6.1), the same ALFA AWUS1900 and the same access point for every driver. 3 rounds with a reboot before every driver, the driver order a Latin square (every driver once in every position).

**802.11ac router, 5 GHz channel 44, 80 MHz**

| Metric | this fork (4448428) | morrownr/8814au (fork point) | rtw88_8814au (lwfinger, out of tree) |
|:---|---:|---:|---:|
| Station download, 40 s over HTTP (MB/s) | 26.06 (n=3) | 17.57 (n=3) | 13.91 (n=3) |
| CPU busy during that download (%) | 99.9 (n=3) | 99.7 (n=3) | 97.4 (n=3) |
| 150 MB downloads that failed their sha256 check | 0 of 3 | 0 of 3 | 0 of 3 |
| Upload (MB/s) | 12.16 (n=3) | 9.02 (n=3) | 10.02 (n=3) |
| CPU busy during the upload (%) | 99.9 (n=3) | 100.0 (n=3) | 99.9 (n=3) |
| Ping RTT idle, p50 (ms) | 3.17 (n=3) | 4.17 (n=3) | 3.19 (n=3) |
| Ping RTT idle, p99 (ms) | 18.10 (n=3) | 18.20 (n=3) | 7.30 (n=3) |
| Ping RTT during a download, p50 (ms) | 8.12 (n=3) | 7.50 (n=3) | 4.92 (n=3) |
| Ping RTT during a download, p99 (ms) | 23.20 (n=3) | 38.30 (n=3) | 37.30 (n=3) |
| Association time (s) | 5.7 (n=3) | 5.7 (n=3) | 9.2 (n=3) |
| Scans that failed | 0 of 15 | 0 of 15 | 0 of 15 |
| CPU busy, associated and idle (%) | 1.2 (n=3) | 2.1 (n=3) | 1.5 (n=3) |
| Kernel warnings per test (lines) | 0 (n=3) | 2 (n=3) | 0 (n=3) |

Median over valid runs; * fewer than 3 runs. aircrack-ng rtl8812au v5.6.4.2 is not in this run: it hung the Pi in 2 of 2 runs on 2026-12-13 (hardware watchdog reset). This fork and morrownr/8814au ran with the test rig's load option rtw_adaptivity_en=0 (EDCCA/adaptivity off), which for morrownr/8814au is not exactly as it ships; rtw88 ran as it ships, with EDCCA on (adaptivity mode 1, ETSI rules), which may cost it throughput. Power save off for all; receive checksum offload and USB buffers as each driver ships them. Where the CPU row of the download is near fully busy, the CPU is the limit and a difference in MB/s is a difference in work per byte. Against the v1.2.2 rounds of 2026-12-24 on the same setup, every round of this run had a lower download for this fork and a higher one for morrownr/8814au and for rtw88. Two interleaved checks, each in one session, ran v1.2.2 against an earlier version of this batch and had the batch version lower in most pairs (rows "v1.2.2 against 2f45a4b: station download, the two interleaved in one session" and "v1.2.2 against 4e1dafc: station download, the two interleaved in one session" in [All measured changes](docs/benchmarks.md#measured-changes)). Every round of this run also had a lower ping round trip during a download, p99, for this fork than any round of v1.2.1 or v1.2.2. A shorter interleaved check of v1.2.1 against v1.2.2 had v1.2.2 lower at that p99 in every pair (row "v1.2.2 against v1.2.1: ping round trip beside a download" in [All measured changes](docs/benchmarks.md#measured-changes)).
<!-- cmp:end -->

### Four drivers in KVM guests over USB 3

The same ALFA AWUS1900 with four drivers in KVM guests over USB 3, mean of 3 interleaved rounds, measured on
2026-12-07 with this fork at `9cd3804` (pre-v1; the v1 module's own numbers are in
[docs/benchmarks.md](docs/benchmarks.md)). aircrack-ng v5.6.4.2 does not build on 6.18, so it ran on 6.14.11
and the other three on 6.18.67. rtw88 is lwfinger/rtw88, the out-of-tree mac80211 driver, at `f1dd7c3a5b87`.
Ranges, method and a bare-metal run against rtw88: [docs/comparison.md](docs/comparison.md).

| Metric | This fork | morrownr/8814au (its base) | rtw88 (lwfinger, out-of-tree) | aircrack-ng rtl8812au (6.14.11) |
|:---|:---|:---|:---|:---|
| CPU busy while injecting 100-byte frames, % of 4 vCPUs | 0.9 | 28.7 | 8.2 | 27.9 |
| Injected frames seen on the air, % of those the driver accepted (100 / 1500 bytes) | 99.3 / 99.0 | 73.3 / 20.0 | 99.5 / 99.7 | 97.9 / 19.8 |
| Frames sent at the 24 Mbit/s requested in the radiotap header, % | 100 in 3 runs | 0 (all at 6 Mbit/s) | 0 (all at 6 Mbit/s) | 100 in 3 runs |
| Monitor capture of a 10 s flood of 100-byte frames, frames received intact | 45,974 | not determined | 0 (no frames received) | 46,059 |
| Monitor mode on a set channel | 3 of 3 | 0 of 3 (reports no channel after the set) | 3 of 3 | 3 of 3 |
| Slowest of 10 reconnects, s | 4.5 | 10.8 | 4.6 | 9.6 |
| Kernel warnings | none in 3 runs | 1 in each run, when the monitor channel is set | none in 3 runs | 2 in each run, at unload |
| Injection, 100-byte frames at the default rate, frames/s seen by a second radio | 4,810 | 4,818 | 4,621 | 4,817 |
| Guest CPU busy during the 20 s download, % of 4 vCPUs | 9.2 | 9.9 | 15.0 | 7.0 |
| CPU per MB downloaded, core-ms | 5.0 | 5.3 | 9.2 | 3.8 |
| CPU per MB uploaded, core-ms | 1.2 | 1.1 | 4.4 | 1.2 |
| CPU busy while associated and idle, % of 4 vCPUs | 0.8 | 0.7 | 0.7 | 0.7 |
| Loaded module size, KiB | 2936 | 2940 | 612 (five modules; the kernel's mac80211 not counted) | 2720 |
| Ping idle, p50, ms | 2.9 | 2.6 | 3.2 | 2.6 |
| Ping idle, p99, ms | 4.2 | 3.8 | 11.8 | 3.8 |
| Ping beside a download, p50, ms | 28.2 | 25.8 | 27.7 | 31.5 |
| Ping beside a download, p99, ms | 62.5 | 58.0 | 73.1 | 65.6 |
| Ping loss beside a download, % | 0.2 | 0.0 | 0.0 | 0.0 |
| Association, s | 4.6 | 4.5 | 4.6 | 4.0 |
| Download, 20 s, MB/s | 67.3 | 68.5 | 63.1 | 66.8 |
| Download with a sha256 check (150 MB file), MB/s | 62.1 | 66.0 | 52.5 | 63.4 |
| Upload, 20 s, MB/s received by the server | 66.4 | 66.7 | 71.8 | 44.7 |

On every injection, monitor and stability row this fork leads, or is level with the best of the other three
within the rounds' ranges (rtw88's delivered means are higher: 99.5 and 99.7 against 99.3 and 99.0%; aircrack-ng's
capture mean is higher: 46,059 against 45,974 frames), and none of them does that. Where it does not lead in this
table: the base and aircrack-ng have lower idle pings (p50 2.6 against 2.9 ms, p99 3.8 against 4.2 ms); beside a
download the base has the lowest pings (p50 25.8 against 28.2 ms, p99 58.0 against 62.5 ms) and this fork is the
only one that lost pings (0.2%, 0.0-0.5 over the rounds); aircrack-ng associates faster (4.0 against 4.6 s; the
base 4.5), uses less CPU during the download (7.0 against 9.2%) and per MB downloaded (on its other kernel), and
downloads more with the sha256 check (63.4 against 62.1 MB/s); the base and aircrack-ng inject at the default rate
a few frames/s faster (4,818 and 4,817 against 4,810); the base uses less CPU per MB uploaded (1.1 against 1.2) and
the other three less CPU while idle (0.7 against 0.8%); rtw88 and aircrack-ng load smaller modules (612 KiB for
rtw88's five, the kernel's mac80211 not counted, and 2720 against 2936 KiB); rtw88 uploads more; and this fork and
the base are level in throughput within the rounds' ranges, with the base's means higher. A difference smaller than the ranges is not a difference; the base's capture cell is open
because the test tool's payload check failed on all of its frames, cause not established. The ranges and the rows
left out here (the frame rate and delivery with 24 Mbit/s requested, reconnect counts) are in
docs/comparison.md.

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
sends frames and collects the answers that match them in one timed window (`monitor.exchange`). It sends one
management frame through cfg80211's own transmit path, the one wpa_supplicant and hostapd use, and answers its TX
status (`iface.send_frame`; it registers nothing, so it works beside wpa_supplicant or hostapd; monitor injection
is another path and is untouched, and what the status means on this driver is in
[docs/limitations.md](docs/limitations.md)). It joins and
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
| MCP server | `python -m rtl8814au mcp`, local or over ssh |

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

## The numbers

<!-- numbers:begin -->

**Current main (4448428, 2026-12-25)**

| Measurement | Value | n | How |
|:---|:---|:---|:---|
| Station download | 26.06 MB/s | 1 | one gate run, HTTP download with a sha256 check, CPU 99.9% busy |
| Station download, cost case | 26.12 MB/s | 2 | mean of the cost case's download windows, 26.04-26.21 MB/s |

Measured on the Raspberry Pi 1, one core and USB 2, its CPU the limit in every download. Every measured change with its evidence (the ones that cost something included), the charts, main's station download per landing and the v1 module over USB 3: [docs/benchmarks.md](docs/benchmarks.md).

<!-- numbers:end -->

---

## Supported Features

<details>
<summary><b>WiFi capabilities</b> — 802.11 b/g/n/ac, security, interface modes</summary>

| Feature | Details |
|:---|:---|
| Standards | IEEE 802.11 b/g/n/ac |
| Security | 802.1x, WEP, WPA TKIP, WPA2 AES/Mixed (PSK & TLS/Radius) |
| Client Mode | Site survey, manual connect, power saving |
| Interface Modes | Managed, Monitor, AP (client isolation: hostapd's `ap_isolate=1` keeps the driver from relaying frames between associated stations) |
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
- [docs/benchmarks.md](docs/benchmarks.md): every measured change on the Raspberry Pi 1, charts, main per landing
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
  by [@joseguzman1337](https://github.com/joseguzman1337). The driver work of this fork (the fixes and hardening
  across the driver, monitor mode and packet injection, the performance work, the tests under `tools/` and the
  documentation) is Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors, under the same
  license.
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
  This fork's driver work and Python SDK by <a href="https://github.com/Andrei-Dr">@Andrei-Dr</a><br>
  Original project by <a href="https://github.com/morrownr">@morrownr</a><br>
  Includes earlier fork work by <a href="https://github.com/joseguzman1337">@joseguzman1337</a>
</p>
