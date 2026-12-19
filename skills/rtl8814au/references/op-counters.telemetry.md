<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# counters.telemetry

The phydm tick's computed values for an interface: per-PHY-type FA/CCA/CRC32 counts, the noise histogram, channel load, carrier frequency offset and the gain they were measured at, each raw as the baseband computed it plus what the SDK derives from it (per-second rates, error percentages, kHz), with the state they were computed in and the diff against a previous read.

Parent skill: rtl8814au

The driver's periodic analysis tick (phydm) computes these every ~2 s from the baseband's own reports; it copies them into a per-device record the reader reads without waiting, so a read never makes the chip do anything: it is the ethtool -S telemetry rows (the rows the manifest names fa_*, cca_*, crc_*, nhm_*, clm_*, cfo_*, phydm_tick*, edcca_on), gathered and made readable. raw is those rows only, values and units exactly as the table documents them; derived is what the SDK computes from raw with no other input: per-second rates (fa and cca counts over the tick period, observed between two reads when previous is given, else the 2 s the tick is built for), CRC pass/fail shares per PHY type, busy and noise percentages, the histogram bins on a percent scale, and each path's average offset in kHz (its tail times 2.5 kHz over the reports summed into it, the driver's own arithmetic). The rows are per-tick gauges: two reads see different values even with no traffic change, and a gauge that went down between reads is not a counter wrap (derived.since says what the difference means). cfo is tracked only while a station interface is linked: unavailable says when it means nothing. in_force names the state the values were computed in (interface type, link, channel, the baseband's energy-detect flag, the hold) so a reader can tell a telemetry value from a measurement of the live channel.

| | |
|:---|:---|
| Safety | read |
| Privilege | none |
| Idempotent | yes |
| Since | 1.2 |
| Conformance case | `counters_telemetry` |
| Python | `Interface(ifname).counters.telemetry(*, previous=None, timeout_ms=None)` |
| Python, client | `client().counters.telemetry(ifname, *, previous=None, timeout_ms=None)` |
| Tool | `rtl8814au_counters_telemetry`; options: timeout_ms |
| Transport | ethtool `{"requests": ["ETHTOOL_GDRVINFO", "ETHTOOL_GSSET_INFO", "ETHTOOL_GSTRINGS", "ETHTOOL_GSTATS"]}` |
| Transport | rtnetlink |
| Transport | sysfs `{"paths": ["/sys/module/MODULE/srcversion", "/sys/module/MODULE/parameters/rtw_adaptivity_en", "/sys/module/MODULE/parameters/rtw_phydm_hold", "/sys/class/ieee80211/*/device/driver/module", "/sys/class/ieee80211/*/device/../devnum"]}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_IFINDEX"], "cmd": "NL80211_CMD_GET_INTERFACE"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_SPLIT_WIPHY_DUMP"], "cmd": "NL80211_CMD_GET_WIPHY"}` |
| Transport | procfs `{"paths": ["/proc/sys/kernel/random/boot_id"]}` |
| Errors | `not_found`, `not_our_driver`, `invalid_argument`, `no_device`, `timeout`, `kernel`, `unavailable` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `ifname` | yes | [Ifname](schema-Ifname.md) | - |
| `previous` | no | `{"additionalProperties": false, "properties": {"epoch": {"$ref": "#/components/schemas/Epoch"}, "raw": {"additionalProperties": {"type": "integer"}, "type": "object"}, "tick": {"minimum": 0, "type": "integer"}, "tick_ms": {"minimum": 0, "type": "integer"}}, "required": ["tick", "tick_ms", "raw", "epoch"], "type": "object"}` | - |

Result `telemetry`: [Telemetry](schema-Telemetry.md)

Examples: [op-counters.telemetry-examples.md](op-counters.telemetry-examples.md).
