# Known limitations

What this driver does not do, or does only in part. Back to the [README](../README.md).

- 802.1X dynamic WEP is not supported: per-station WEP keys are refused with EINVAL on every path (nl80211, WEXT through cfg80211, the legacy ioctls), so a WEXT client does not fall back to installing one as a shared default key.
- An AP that falls back to 20 MHz for a legacy client does not switch back to 40/80 MHz.
- Little-endian hosts only. The build always defines `CONFIG_LITTLE_ENDIAN`, so a big-endian host would decode the PHY status bitfields in the wrong order. No big-endian target is supported or tested.
- A scan that names a dwell per channel (`iw dev <if> scan duration N`) while the station is associated keeps the station off its own channel for that time on each channel it visits: the driver takes the dwell as given and does not shorten it.
- Monitor captures carry no radiotap TSFT: the TSF the RX descriptor reports does not advance, on a station link as in monitor mode, so the driver writes none.
- The TX status of a management frame user space sends (nl80211 `NL80211_CMD_FRAME`, answered with
  `NL80211_CMD_FRAME_TX_STATUS`) is not the peer's acknowledgment in the default build. The driver parses no transmit
  report from the chip (`CONFIG_XMIT_ACK` is not set), so "acked" says that the frame's write to the bus completed,
  and nothing about whether the peer received or acknowledged it. "Not acked" does not say that the frame stayed in
  the driver: it is also the answer when the write completed with an error, or had no completion within 500 ms, and
  such a frame may have gone out or may still go out. A client that sends the frame again on "not acked" can put two
  copies on the air.
- The transmit stamp of an injected frame (`SO_TIMESTAMPING` with `SOF_TIMESTAMPING_TX_SOFTWARE` on the sending
  socket) is a software stamp of the moment the driver submits the USB transfer that carries the frame
  (`SCM_TSTAMP_SND`; frames that share a transfer share its moment). It is not the time the frame went on the air, and
  it carries no retry count and no completion status: whether the frame was sent, retried or acknowledged is not
  reported. A frame the driver drops before the submit (the interface going down, the adapter removed) gets no stamp.
  The driver parses no transmit report from the chip, so there is no `SCM_TSTAMP_ACK` and no `SO_WIFI_STATUS` answer
  (`api/radiotap.json` `tx.status_reports` is `[]`). The SDK's `monitor.inject` asks for it with
  `tx.timestamp` and answers the stamps that came as `tx_times_ns`; such a call sends one `send(2)` per frame, never
  through the transmit ring, and `monitor.exchange` refuses the field.
- The baseband's CRC32 counts per PHY type are in `ethtool -S` as `crc_ok_*` and `crc_err_*`, the counts of the
  last 2 s tick only, not running totals; the MAC's own receive counters are running totals (`mac_rx_*`) only
  while `rtw_mac_rx_counters=1`. Which selector of the MAC's counter register holds which count on this chip
  follows the generic debug dump and the newer chips' headers, not a datasheet, and so does the counters'
  width (20 bits): neither is confirmed on hardware counter by counter yet.
- A transmit rate mask (`iw dev <if> set bitrates`) is a set of rates the firmware's rate control picks among, per
  interface. A mask for one peer, and a forced short guard interval (`sgi-2.4`, `sgi-5`: the firmware can be allowed
  it, not made to use it), are refused with EOPNOTSUPP; a long guard interval (`lgi-2.4`, `lgi-5`) holds for
  every peer of the band, also one that keeps its own rates. A mask of one rate family (`vht-mcs-5` alone) is
  taken. A peer the mask leaves no rate it can take (an HT peer under that mask, a two-stream peer under a
  three-stream-only mask; on 5 GHz a VHT peer, which the rate control gives only 6 Mb/s of the legacy rates,
  under a legacy-only mask) keeps its own rates: the firmware takes no empty mask. On 2.4 GHz, where nl80211
  carries no VHT MCS, a VHT peer is cut to the HT MCS asked for on the VHT rates of the same streams (HT MCS
  8s+n as VHT MCS n of s+1 streams; VHT MCS 8 and 9 follow MCS 7).
- `iw phy <phy> set retry short <n> long <m>` sets the retry limit of the device (1 to 63 each, the width of
  the hardware's fields; more is refused with EINVAL): every interface of the adapter sends with it, and every
  wiphy of the adapter shows it. It stays until the module is reloaded; the driver's own limit (48, and 7 in
  ad-hoc) comes back only then. Injected frames keep the retry limit of their own descriptor.
- `iw phy <phy> set rts <n>` adds RTS/CTS to frames longer than n bytes; `off` adds it to none. It only
  adds: ERP or HT protection and A-MPDU aggregation send RTS/CTS (or CTS-to-self) whatever the threshold
  is. A threshold above the longest frame (2346 bytes) adds RTS to no frame, and the module's default,
  2347, reads off in `iw phy`.
- `iw phy <phy> set frag` takes only the maximum (2346) or `off`: the driver sends every frame as one MPDU, and
  a lower threshold is refused with EOPNOTSUPP, as on wireless extensions. `set distance` (the coverage class)
  is refused with EOPNOTSUPP: the driver does not change its ACK timeout.
- These three were taken and ignored before: a fragmentation threshold below the maximum, a coverage class
  and a change the driver does not know are refused now, so a hostapd `fragm_threshold` under 2346 meets the
  refusal where it used to be accepted and not applied (leave it unset, or -1 for off).
- No power save in the default build (`CONFIG_POWER_SAVING = n`: no LPS, no IPS): `iw dev <if> set power_save on`
  and `iwconfig <if> power on` are accepted, as they always were, and nothing sleeps. `get power_save` then answers
  `on`: the kernel answers it from the last request it accepted, not from the radio (see "Power save" in
  [options.md](options.md)). A build with power save enters LPS only as a station linked to an AP.
- In `iw dev <if> station dump`, `rx bitrate` names no short guard interval: the chip's receive status carries
  none, so a frame sent with it shows the long one's bitrate (about 10% low). `rx bytes` counts the data frames
  as they arrived, before reordering and the replay check, so a duplicate the reorder window drops counts
  twice; `rx packets` counts what reached the network stack.
- The TX status of a management frame user space sends (nl80211 `NL80211_CMD_FRAME`, the SDK's
  `iface.send_frame`) is not an over-the-air acknowledgment in the default build, where the chip reports no ACK:
  "acked" means the frame's USB write completed; "not acked" means the frame was refused before it reached the
  bus, its write failed, or no completion came within 500 ms (it may still go out). The build with
  `CONFIG_XMIT_ACK` keeps its wait for the ACK. The driver has no off-channel transmit (its wiphy does not
  advertise `NL80211_ATTR_OFFCHANNEL_TX_OK`), so cfg80211 refuses a request for off-channel transmit and one for a
  wait on the channel after the frame (`NL80211_ATTR_DURATION`), and the SDK refuses a wait before sending; a
  frequency other than the interface's goes to the driver without the off-channel flag, as cfg80211 passes it on,
  and the driver's answer comes back.
- The adapter cannot wake the host. `iw phy` lists Wake-on-WLAN "wake up on anything" and
  `iw phy <phy> wowlan enable any` is taken (so is NetworkManager's `wake-on-wlan`), but that entry is a stub: the
  default build has no WoWLAN (`CONFIG_WOWLAN` is unsupported) and no suspend op. With it enabled, cfg80211 skips
  its disconnect at system suspend, and the driver disassociates, reports the disconnect itself and powers the chip
  down, after marking the link to be roamed back to at resume; without it, cfg80211 disconnects at suspend. Either way
  nothing the adapter receives wakes the machine.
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
- Build options the default leaves off are compile-checked at most: see [Build options](options.md#build-options). A build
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
    encryption off before the join is sent (`iwconfig <if> essid X key off` after a protected network was asked for):
    the join would go out open. Ask again (`iwconfig <if> essid X`) to join on the settings now in place.
