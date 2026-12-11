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
| `rtw_adaptivity_en` | 0 (normal) | EDCCA mode: 0 normal (non-ETSI threshold that tracks the gain; still defers on strong non-Wi-Fi energy), 1 ETSI adaptivity, 2 auto (1 when the channel plan in force is ETSI, else 0; default). normal still defers on strong non-Wi-Fi energy: there is no setting that turns energy detection off. |
| **Throughput and logging** | | |
| `rtw_gro_flush_us` | 0 (off) | Lets GRO merge TCP segments across NAPI polls on a slow host (kernel 5.0 or later). See below. |
| `rtw_drv_log_level` | 1 | Kernel log detail, 0 (none) to 6 (everything). |
| `rtw_led_ctrl` | 1 | LED: 0 off, 1 blink, 2 on. |

On a slow host whose CPU limits downloads (a Raspberry Pi 1), `rtw_gro_flush_us=2000` (kernel 5.0 or later) lets GRO
merge TCP segments across NAPI polls: about 2.5% more download throughput in one download test and under 1% in
another (5 interleaved rounds), for up to a jiffy (10 ms at HZ=100) more latency on TCP data and milliseconds more on
a short TCP transfer. It is off by default; see `8814au.conf`.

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

Switches that are not in the table are not covered by it.
