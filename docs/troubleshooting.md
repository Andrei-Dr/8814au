# Troubleshooting

When the adapter does not work as expected, and the access points it works best with. Back to the [README](../README.md).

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
