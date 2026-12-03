# 8814au

**Linux Driver for USB WiFi Adapters based on the RTL8814AU Chipset**

[![license](https://img.shields.io/badge/license-GPL-brightgreen.svg)](LICENSE) ![kernel](https://img.shields.io/badge/kernel-5.4%2B-blue.svg) ![arch](https://img.shields.io/badge/arch-x86__64%20%7C%20arm%20%7C%20arm64-orange.svg) ![dkms](https://img.shields.io/badge/DKMS-supported-purple.svg)

Fork of [morrownr/8814au](https://github.com/morrownr/8814au) focused on monitor mode, packet injection and the
receive path. The changes below are tested on real hardware (kernel 6.1 on a Raspberry Pi 1 with an ALFA AWUS1900)
unless marked otherwise; see Known limitations for kernel versions that do not build yet.

## What this fork changes

<details open>
<summary><b>Monitor mode and injection</b></summary>

| Change | Commit |
|:---|:---|
| `get_channel` op: `iw dev <if> info` and `iwconfig` report the channel, width and center frequency (upstream #156) | b5f27b2 |
| No kernel WARNING on every monitor channel set (dropped a `cfg80211_ch_switch_notify` call) | 79e8fda |
| 80 MHz monitor channels tune the correct primary channel; invalid 80 MHz requests are refused | b82fafe |
| Monitor capture keeps third-party data frames after any `ip link set down/up`, injection selftest, scan attempt or module reload (the RX filters used to close) | 52bfd4d, 4f16fee, 0a9ef67; 2f96b33 (resume and first open in monitor, code review only) |
| A CRC/ICV error frame no longer aborts the rest of a USB RX aggregate | f66f5f3 |
| Radiotap signal and bandwidth are correct for every MPDU of an A-MPDU, not only the first; VHT MCS/NSS reported in the right user slot | a6a70e4 |
| Radiotap A-MPDU status field | 75ed533 |
| Monitor frames are no longer dropped when the radiotap header did not fit (headroom reserved) | a2284f6 |
| Injection applies backpressure (`ENOBUFS`) instead of silently dropping frames | 81cf501 |
| Monitor RX byte and injected TX frame counters | 4ac1b41 |

</details>

<details open>
<summary><b>Stability</b></summary>

| Change | Commit |
|:---|:---|
| Adding or deleting a monitor interface no longer deadlocks (cfg80211 netdev registration) | 5ab57f7 |
| Monitor interface wdev freed in its destructor | 312a57f |
| Deleting the primary interface returns `-EOPNOTSUPP` instead of hanging; builds with `RTW_SINGLE_WIPHY` also add and delete station/AP netdevs without deadlocking (not tested on hardware) | 23e19fc |
| RX aggregate drops are counted and parsing continues after an skb allocation failure | cada676 |
| AP mode honors the VHT IEs from hostapd | cdb883a |

</details>

<details open>
<summary><b>Performance</b></summary>

| Change | Commit |
|:---|:---|
| The MAC verifies RX TCP/UDP checksums (`ethtool -K <if> rx off` turns it off); STA download about +20% on a CPU-bound Raspberry Pi 1 | 5a494fa |
| Larger USB RX aggregates and 16 bulk-in URBs: about half the USB completions under heavy capture | c5da13c |
| Traffic LED updated at most once per tick | f72c977 |
| Fewer per-frame lookups and dispatches on the RX path | a00a139, b152581 |

</details>

<details open>
<summary><b>Tooling</b></summary>

| Change | Commit |
|:---|:---|
| `tools/injection-selftest.sh --width 20\|40\|80` asserts channel, width and center frequency readback and fails on any kernel WARNING | 6955ff7 |
| `CONFIG_PROC_DEBUG=y` builds again (register dumps under `/proc/net/rtl8814au/`) | 683b4dd, c74c0f7 |

</details>

## Known limitations

- `iw dev <if> scan` issued within about 3 s of association (or right after EAPOL/DHCP traffic) never returns: the driver
  reports the scan done synchronously with cached results and `iw` misses the event. `wpa_supplicant` and
  NetworkManager are not affected.
- An AP that falls back to 20 MHz for a legacy client does not switch back to 40/80 MHz.
- Radiotap TSFT comes from a TSF that does not advance in monitor mode, so it is not a usable timestamp.
- The build fails on kernels whose cfg80211 prototypes differ from what the version checks expect: distro
  kernels with backported changes (for example Ubuntu 24.04's 6.8) and mainline 6.14 to 6.16.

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

<details>
<summary><b>Configuration</b> — runtime options via modprobe.d</summary>

The install script places `8814au.conf` in `/etc/modprobe.d/`. Edit with:

```bash
sudo ./edit-options.sh
```

Documentation for all options is included in `8814au.conf`.

</details>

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

To reassess issue-sensitive behavior one-by-one across native vs out-of-tree binding:

```bash
sudo ./tools/hotplug-issue-suite.sh
```

This produces a Markdown report plus per-step artifacts under `/tmp/rtl8814au-issue-suite-*`.

</details>

<details>
<summary><b>Zero-reboot runtime validation (multi-host)</b></summary>

This repository now includes a zero-reboot validation path for issue-focused diagnostics in certified environments where kernel/OS state must remain unchanged.

Available tools:

- `tools/runtime-healthcheck.sh`: baseline interface/driver/USB/rfkill/NetworkManager checks
- `tools/hot-switch-driver.sh`: live bind switch between native `rtw88_8814au` and out-of-tree `8814au` with pre/post snapshots
- `tools/hotplug-issue-suite.sh`: issue-oriented hot-switch regression run
- `tools/runtime-issue-suite.sh`: runtime reassessment for upstream reports focused on runtime failures (#120, #117, #115, #106)
- `tools/injection-selftest.sh`: non-destructive monitor/injection smoke test with time-windowed kernel log checks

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

<details>
<summary><b>Community-verified distros</b></summary>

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

Kernels 5.4–6.18.x supported. Compilers: gcc 12, 13, 14, 15.

</details>

---

<p align="center">
  Original project by <a href="https://github.com/morrownr">@morrownr</a><br>
  Includes earlier fork work by <a href="https://github.com/joseguzman1337">@joseguzman1337</a>
</p>

## Maintenance Workflow

### Import upstream issues into this fork and auto-close via one PR

Because PR auto-close keywords only close issues in the same repository, this fork includes a workflow that imports upstream issues first, then generates close-keyword lines for your single fix PR.

1. Open **Actions → Backlog reset (fork-safe) → Run workflow**.
2. Run with `dry_run=true` to preview.
3. Optionally set `max_issues` (for phased imports), then run again with `dry_run=false` to create imported issues in this fork.
4. Download `auto-close-keywords.md` from workflow artifacts and paste its `Closes #...` lines into your PR description.

The workflow uses `tools/import_upstream_issues.py` (note the `.py` extension) and `GITHUB_TOKEN` (`issues: write`).
