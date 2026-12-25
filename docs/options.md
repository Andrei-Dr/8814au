# Driver options

The module options and the build options. Back to the [README](../README.md).

## Configuration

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
the source has, with its default and one line on what it does, is in [`8814au.conf`](../8814au.conf) under
"All module parameters"; `make check` fails when that list and the parameters in the code differ.

| Option | Default | What it does |
|:---|:---|:---|
| **Injection** | | |
| `rtw_inject_hold_us` | 0 (off) | Monitor injection: keep a frame up to this many microseconds (at most 5000) so that the frames behind it share its USB transfer. For a flood of small frames from a slow host. Read for every frame as the driver places it: a write to `/sys/module/8814au/parameters/rtw_inject_hold_us` applies to every frame placed from then on, frames that waited in the driver for a buffer included. |
| `rtw_inject_raw` | 0 (off) | For testing other stations: inject frames the driver refuses as invalid, one bit per relaxed rule. 1 = frames of 1 to 9 bytes are handed to the chip (the shortest valid frame has 10); what the chip transmits for each of these lengths has not been measured. 2 = VHT rates are accepted on the 2.4 GHz band, 4 = the VHT rates the standard leaves undefined are accepted: MCS 9 at 20 MHz with 1, 2 or 4 streams (4 is still refused on the 8814A: three TX chains), MCS 6 at 80 MHz with 3. Neither is measured on air yet. It can put invalid frames on air. A radiotap header the driver cannot parse, a frame cut off inside its FCS, a frame of no bytes and a frame over 2000 bytes are always refused, and so is every frame on a channel the channel plan in force does not have; carrier sense stays on. Read for every frame as the driver places it: a write to `/sys/module/8814au/parameters/rtw_inject_raw` applies to every frame placed from then on, frames handed over earlier that waited in the driver for a buffer included. |
| **Monitor capture** | | |
| `rtw_mon_phy_quality` | 0 (off) | What the chip measured of a captured frame beyond its power: 1 puts the signal-to-noise ratio of each receive path, the error vector magnitude of each spatial stream (of the signal field for a legacy OFDM frame) and the carrier frequency offset of paths A and B behind the frame's radiotap fields, in a radiotap vendor namespace a reader that does not know it skips. Only a frame with a PHY status of its own has them: no CCK frame, and of an A-MPDU the first MPDU only. Each value has a bit that says it is a measurement. Layout and units: `include/rtw_rx_radiotap.h`, `api/radiotap.json`. Can be changed at run time. |
| `rtw_mon_rx_stamp` | 0 (off) | The time of a captured frame. Off, the kernel dates a frame when it reaches the capture socket: behind the completion of its USB transfer, the wait for the receive walk and the walk of the frames ahead of it, a delay that grows with the load. 1 = the driver reads the host clock once when a USB transfer completes and dates every monitor frame of that transfer with it, so the delay of the host's scheduling is out of the timestamps; the frames of one transfer then share one time and keep their order. The chip dates no frame, so what remains is the time the chip collected the transfer: `ethtool -S <if>` shows the largest and the mean time between two dated transfers in a row (`rx_urb_gap_ns_max`, `rx_urb_gap_ns_mean`, in ns), which is how late a frame's time can be. Costs one clock reading per transfer, only while a monitor interface is up. A write to `/sys/module/8814au/parameters/rtw_mon_rx_stamp` applies to the transfers that complete after it and starts the two gauges afresh. |
| **TX power** | | |
| `rtw_tx_pwr_by_rate` | 0 (off) | The chip's power-by-rate table: 0 off, 1 on, 2 as the adapter's EEPROM says. Off, every rate of a rate section is sent at the section's calibrated power. |
| `rtw_tx_pwr_lmt_enable` | 0 (off) | The regulatory power limit tables: 0 off, 1 on, 2 as the adapter's EEPROM says. Off, no regulatory limit is applied to the TX power. |
| `iw dev <if> set txpower auto`, `limit <mBm>` or `fixed <mBm>` | auto | Not a module option: the TX power at run time, in dBm per transmit path (2000 is 20 dBm). `auto` is the calibrated power of each rate plus 1 dB, as this driver has always set it (with `rtw_tx_pwr_lmt_enable` on, that 1 dB is over the regulatory limit). `limit` keeps every rate at or under the value. `fixed` sets every rate to the value, also above its calibrated power, as far as the chip's power index goes. `iw dev` shows the power in force: that of the strongest rate on the current channel, as the calibration tables give it. |
| **Channels and country** | | |
| `rtw_country_code` | unset (no code) | Two-letter country code. It selects the driver's channel plan, unless the adapter's EEPROM enforces its own. |
| `rtw_channel_plan` | 0xFF (not set) | A Realtek channel plan ID, used when no country code is given. Not set, the plan is the one in the adapter's EEPROM, or the driver's default when it holds none. |
| `rtw_excl_chs` | 0 (none) | Channels the driver never uses, as a comma-separated list. |
| `rtw_csa_tx_drop` | 1 (on) | What the chip holds when a channel switch has no channel of the plan in force to go to (every channel it may use is passive or in a radar waiting time): 1 = the driver powers the chip down and up again after the switch has disconnected the links and before it wakes their MAC IDs — the USB transfers on their way in are canceled and the TX queues are taken away without being sent — so those frames end with the links instead of leaving later on the channel the switch abandoned, which may be one we may not transmit on first. 0 = the old behavior: those frames go out on that channel. A write takes effect at the next such switch. The chip's transmit is held before the first link is disconnected (disconnecting a link wakes its MAC ID, and a wake with the chip unheld sends what it holds right there), and the hold is released by the power-on of the bring-up. An interface the switch does not end that still uses the chip — a monitor interface in either of its two forms, another link, a BSS of ours, a scan on its way, WPS running, a Wi-Fi Direct (P2P) device listening — skips the cycle, and so does a monitor vif on an interface it does end, so injection is never held off. The cycle it runs is the power down/up pair power save itself runs, and it works with power save configured or not; a power save transition in flight at the switch skips the cycle once, and says so. If the bring-up fails the chip stays powered down with its transmit off, the MAC IDs are not woken, and `ip link set <if> down` and `up` brings the chip back. Where the driver builds with `/proc/net/rtl8814au` (CONFIG_PROC_DEBUG), `echo 1 > /proc/net/rtl8814au/<if>/csa_tx_drop` asks for such a switch on demand: it enqueues the shipped channel-switch command carrying a force that takes that command's switch to this tail whatever the plan holds, without ever naming a channel and without arming anything that outlives the command — a second write asks for a second switch, and a switch dropped instead of run forces nothing later; the forced run ends its links as quietly as a radar switch ends its own. Refused (-EBUSY) while a switch is already on its way — one just asked for included, its command still queued — and by a write whose interface is not up and linked. |
| **Radio** | | |
| `rtw_switch_usb_mode` | 0 | 0 stay in the mode the adapter came up in, 1 switch from USB 2 to USB 3, 2 switch from USB 3 to USB 2. |
| `rtw_vht_enable` | 1 | 802.11ac: 0 off, 1 on, 2 forced on (the setting `8814au.conf` gives for an 80 MHz AP on 5 GHz). |
| `rtw_bw_mode` | 0x21 | Widest channel per band, 2.4 GHz in the low digit and 5 GHz in the high one: 0 is 20 MHz, 1 is 40 MHz, 2 is 80 MHz. |
| `rtw_stbc_cap` | 0x13 | STBC the driver offers and uses, one bit each, read at load: bit 0 VHT RX, bit 1 VHT TX, bit 4 HT RX, bit 5 HT TX. The default leaves HT TX STBC off; `rtw_stbc_cap=0x33` turns it on, for HT (802.11n) peers that advertise STBC receive: their one-stream frames go out as two space-time streams over two chains, a diversity gain where a weak link runs one-stream rates. A bit the chip does not support stays off; a bit outside these four is logged at load and dropped. |
| `rtw_tx_nss` | 0 (all the chip has) | The most spatial streams to transmit with. With each peer, a side's count is the smaller of ours and the peer's. |
| `rtw_rx_nss` | 0 (all the chip has) | The most spatial streams to receive with, counted as for `rtw_tx_nss`. A pair of counts with no MIMO type of its own (fewer receive than transmit streams, or one transmit stream with three or more receive streams) takes the even type of its smaller side on both: transmit 3 and receive 2 runs as 2T2R. The driver logs such a pair each time it applies one, rate limited (a peer's notifications can apply it again). |
| `rtw_join_narrow` | 1 (on) | Joining a 40 or 80 MHz AP: 1 listens for the AP's first beacon 20 MHz wide on its primary channel, as a scan does, and tunes the full width when one is heard; 0 tunes the full width at once. A beacon is a 20 MHz frame, and a receiver tuned wider takes in more noise: at one placement near the edge of an AP's range the adapter decoded some of that AP's beacons tuned 20 MHz wide and none tuned 80 MHz wide. Whether more joins succeed there with it is not measured yet. |
| `rtw_adaptivity_en` | 2 (auto) | EDCCA mode: 0 normal (non-ETSI threshold that tracks the gain; still defers on strong non-Wi-Fi energy), 1 ETSI adaptivity, 2 auto (1 when the channel plan in force is ETSI, else 0; default); can be changed at runtime: a write takes effect within one watchdog tick (2 s) while the interface is up and out of power save (a CONFIG_POWER_SAVING=y build: an idle link in power save takes it when it next leaves power save), a value outside 0-2 is ignored. At load a value outside 0-2 runs normal and the config message says INVALID (before v1 the driver ran its low byte: 257 ran ETSI adaptivity). normal still defers on strong non-Wi-Fi energy: no value of `rtw_adaptivity_en` turns energy detection off. A `rtw_phydm_hold` hold of `edcca=7f:7f` (below) holds the thresholds where energy no longer defers; preamble carrier sense defers either way. (In power save the 2 s tick does not run, and register writes have to wait for the radio to wake.) |
| `rtw_phydm_hold` | none | Holds subsystems of the radio's 2 s tuning at a value you write, and reads the registers back: see [Holding the radio's tuning](#holding-the-radios-tuning). |
| **Throughput and logging** | | |
| `rtw_gro_flush_us` | 0 (off) | Lets GRO merge TCP segments across NAPI polls on a slow host (kernel 5.0 or later). See below. |
| `rtw_mac_rx_counters` | 0 (off) | 1: every 2 s the watchdog reads the MAC's own receive counters into `ethtool -S` totals: `mac_rx_ok_*` and `mac_rx_crc_err_*` per PHY type (CCK, OFDM, HT, VHT), `mac_rx_fifo_drop` (frames the MAC dropped with its receive FIFO full, before the host saw them) and `mac_rx_reads` (the reads so far). In monitor mode the OK totals against what a capture got say how complete the capture is. A read is 19 USB control transfers; with 0 no register is touched. A write takes effect at the next 2 s tick, and the totals start from a base again then and at every hardware init, so they cover the time the parameter was 1. |
| `rtw_drv_log_level` | 1 | Kernel log detail, 0 (none) to 6 (everything). |
| `rtw_led_ctrl` | 1 | LED: 0 off, 1 blink, 2 on. |

On a slow host whose CPU limits downloads (a Raspberry Pi 1), `rtw_gro_flush_us=2000` (kernel 5.0 or later) lets GRO
merge TCP segments across NAPI polls: about 2.5% more download throughput in one download test and under 1% in
another (5 interleaved rounds), for up to a jiffy (10 ms at HZ=100) more latency on TCP data and milliseconds more on
a short TCP transfer. It is off by default; see `8814au.conf`.

## Holding the radio's tuning

Every 2 s the driver's radio code (phydm) re-tunes the receive gain, the energy detection thresholds, the CCK
detection threshold, the crystal and the rate masks. `rtw_phydm_hold` takes one of these out of that loop: the value
you write goes to the register at once, the 2 s tick leaves the register alone until you release it, and a read
prints what the register holds.

```bash
P=/sys/module/8814au/parameters/rtw_phydm_hold
echo edcca=7f:7f | sudo tee $P        # hold the energy detection thresholds: energy no longer defers (preamble carrier sense still does)
echo igi=30 | sudo tee $P             # hold the gain too; edcca stays held
cat $P                                # edcca=7f:7f,igi=30   (read back from the registers)
echo edcca=auto | sudo tee $P         # release edcca; igi stays held
echo none | sudo tee $P               # release everything
```

A write is `none`, or items joined by commas: `NAME=VALUE` holds, `NAME=auto` releases. It names only the subsystems
it changes; the others stay as they are. There is no whitespace, and names and words are lowercase (hex digits may
be either case; one newline at the end, as `echo` adds, is accepted). A write is taken whole or not at all: if any
part is invalid (an unknown name, a name twice, a value outside the range, `none` beside items, more than 128
bytes), the write fails with `EINVAL`, nothing new is held and no register is written.

| Subsystem | Value | What is written | Paused by |
|---|---|---|---|
| `edcca` | `L2H:H2L`, two hex bytes, `00`-`ff` each | The energy detection thresholds, bytes 0 and 1 of BB `0x8a4`, through `phydm_set_edcca_val()` (`hal/phydm/phydm_adaptivity.c:440`). `7f:7f` is the driver's own "no link" value: the MAC no longer defers on energy; preamble carrier sense still defers. | `ODM_BB_ADAPTIVITY` |
| `igi` | one hex byte, `00`-`7f` | The initial gain of all four paths (BB `0xc50` and its siblings, 7 bits), through `phydm_write_dig_reg()` (`hal/phydm/phydm_dig.c:525`). The read prints path A. | `ODM_BB_DIG` |
| `cckpd` | one hex byte, `00`-`ff` | The CCK packet detection threshold, BB `0xa0a`, through `phydm_write_cck_pd_type1()` (`hal/phydm/phydm_cck_pd.c:35`). | `ODM_BB_CCK_PD` |
| `cfo` | one hex byte, `00`-`3f` | The crystal cap, MAC `0x2c` bits 26:15 (the 6-bit cap twice), through `phydm_set_crystal_cap_reg()` (`hal/phydm/phydm_cfotracking.c:207`). | `ODM_BB_CFO_TRACKING` |
| `ra` | `hold` only | Nothing: the 2 s tick stops updating the per-station rate mask and the response rate set (MAC `0x440`). The rate mask takes no value here: a transmit rate mask is set through nl80211 (`iw dev <if> set bitrates`), and one set while held is still sent to every peer: the user's request wins over the hold. | `ODM_BB_RA_MASK` |
| `dtp` | `hold` only | Nothing. Dynamic TX power is compiled out of this build (`CONFIG_DYNAMIC_TX_TWR`, `hal/phydm/phydm_features_ce.h:146`), so nothing moves and there is nothing to write; the hold sets its pause bit for a build that enables it. | `ODM_BB_DYNAMIC_TXPWR` |

The ranges are the widths of the register fields, so a value is never cut down on its way to the register.

- **What a read prints.** Every held subsystem with the value read from the register of the first adapter at that
  moment (not the value you wrote), `ra=hold` or `dtp=hold` for the two without a value, or `none`. A subsystem
  prints `NAME=?` while its register cannot be read: the interface is down, no adapter is plugged in, or (in a
  build with `CONFIG_POWER_SAVING = y`, off by default) the radio is powered down while the interface is up and idle;
  the hardware init that leaves that power save writes the hold again. With two adapters the read shows the registers
  of the first one.
- **The holds belong to the module, not to an adapter.** They can be set as a module option
  (`options 8814au rtw_phydm_hold=edcca=7f:7f`), before any adapter is there, and every adapter of the module takes
  them. An invalid value there fails the module load with `EINVAL`. They survive `ip link set down` and `up`: each
  hardware init writes them again.
- **A hold only pauses.** It sets the subsystem's pause bit and never changes what the chip supports
  (`support_ability`). While a subsystem is held, the driver's own temporary pauses of it (the scan's gain, a noise
  measurement) are refused, so they cannot move the held value or release it; a held gain is not written by a scan
  at all.
- **Releasing.** `NAME=auto` hands the register back: the next tick re-tunes it.
- **Not covered.** A hold is about the 2 s tick and the driver's own pauses. These write the same registers
  outside both; the read shows what the register holds then, and writing the hold again puts the value back:
  - `ra`: a join still writes the response rate set of the new BSS (`rtw_var_set_basic_rate()`, `hal/hal_com.c`),
    the short preamble setting writes its byte of `0x440`, and a new station still gets its first rate mask. The
    hold stops the periodic update only.
  - `igi`: the receiver re-arm that ends a retune (`phy_rx_rearm_8814a()`, `hal/rtl8814a/rtl8814a_phycfg.c`) writes
    the gain one step off and then back to what it read, so the held value moves for the time of two register writes
    on each channel or bandwidth change.
  - `igi` and `cfo`: the test (MP) mode (`CONFIG_MP_INCLUDED`, off by default) sets the gain and the crystal cap on
    its own.
  - `igi`: the legacy debug ioctl (`CONFIG_RTW_LEGACY_IOCTL`, off by default) can write the gain register directly.

## Power save

`iw dev <if> set power_save on|off` (NetworkManager's power save setting, the SDK's `iface.set_power_save`) is
accepted by every build. What it does depends on the build:

- **The default build (`CONFIG_POWER_SAVING = n`) cannot sleep.** "On" is accepted and recorded, and the radio stays
  awake. `iw dev <if> get power_save` then answers `on`: the kernel answers that read by itself, from the last
  request it accepted, and never asks the driver. Read it as "what was asked for", not as "what the radio does". A
  new interface starts `off` in this build, whatever `rtw_power_mgnt` was given at load.
- **A build with `CONFIG_POWER_SAVING = y`** (compile-only, see the table below) enters its low power state only
  while the interface is a station linked to an AP, the module was loaded with `rtw_power_mgnt` other than 0, and
  power save was not turned off; `get power_save` answers `on` outside those conditions too, for the same reason.
- **Where the true state is read.** The driver answers it itself, in `ethtool -S <if>`: the row `power_save` is 1
  when power save can run on the interface (the build has it, the module was loaded with `rtw_power_mgnt` other
  than 0, it is asked for, and the interface is a station), and 0 otherwise; in the default build it is always 0.
  The SDK's `iface.info` reports that row as `power_save` and the kernel's read as `power_save_requested`; from a
  module built before the row, `power_save` is null (unknown). The result of `iface.set_power_save` is the request.

## Build options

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
| `CONFIG_LPS_CHK_BY_TP` (leave power save by throughput) | | unsupported: the thresholds it reads are defined nowhere in the tree |

Switches that are not in the table are not covered by it.
