# Known limitations

What this driver does not do, or does only in part. Back to the [README](../README.md).

- 802.1X dynamic WEP is not supported: per-station WEP keys are refused with EINVAL on every path (nl80211, WEXT through cfg80211, the legacy ioctls), so a WEXT client does not fall back to installing one as a shared default key.
- An AP that falls back to 20 MHz for a legacy client does not switch back to 40/80 MHz.
- Little-endian hosts only. The build always defines `CONFIG_LITTLE_ENDIAN`, so a big-endian host would decode the PHY status bitfields in the wrong order. No big-endian target is supported or tested.
- Monitor captures carry no radiotap TSFT: the TSF the RX descriptor reports does not advance, on a station link as in monitor mode, so the driver writes none.
- The transmit stamp of an injected frame (`SO_TIMESTAMPING` with `SOF_TIMESTAMPING_TX_SOFTWARE` on the sending
  socket) is a software stamp of the moment the driver submits the USB transfer that carries the frame
  (`SCM_TSTAMP_SND`; frames that share a transfer share its moment). It is not the time the frame went on the air, and
  it carries no retry count and no completion status: whether the frame was sent, retried or acknowledged is not
  reported. A frame the driver drops before the submit (the interface going down, the adapter removed) gets no stamp.
  The driver parses no transmit report from the chip, so there is no `SCM_TSTAMP_ACK` and no `SO_WIFI_STATUS` answer
  (`api/radiotap.json` `tx.status_reports` is `[]`). The SDK's `monitor.inject` asks for it with
  `tx.timestamp` and answers the stamps that came as `tx_times_ns`; such a call sends one `send(2)` per frame, never
  through the transmit ring, and `monitor.exchange` refuses the field.
- The baseband keeps CRC32 error counters of its own, but this driver does not expose them: `ethtool -S` carries
  the driver's receive error counters only (FCS errors it dropped, short frames, length mismatches, USB drops).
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
