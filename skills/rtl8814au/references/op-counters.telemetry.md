<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# counters.telemetry

The phydm tick's computed values for an interface: per-PHY-type FA/CCA/CRC32 counts, the noise histogram, channel load, carrier frequency offset and the gain they were measured at, each raw as the baseband computed it plus what the SDK derives from it (per-second rates, error percentages, kHz), with the state they were computed in and the diff against a previous read.

Parent skill: rtl8814au

The driver's periodic analysis tick (phydm) computes these every tick (the tick's own period, the phydm_period_ms row) from the baseband's own reports; it copies them into a per-device record the reader reads without waiting, so a read never makes the chip do anything: it is the ethtool -S telemetry rows (the rows the manifest names fa_*, cca_*, crc_*, nhm_*, clm_*, cfo_*, phydm_*, edcca_on), gathered and made readable. raw is those rows only, named and scaled as the table documents them (a row the manifest marks signed comes back signed, not as ethtool's u64); derived is what the SDK computes from raw with no other input: per-second rates (fa and cca counts over the tick's period: the span between two reads only when previous names the immediately preceding tick, else the nominal period, which the answer flags when the reads are further apart), CRC pass/fail shares per PHY type, busy and noise percentages, the histogram bins on a percent scale, and the offset phydm itself averaged, in signed kHz, with the crystal cap it produced. age says how long ago the tick that filled these values ran (the tick stamps CLOCK_BOOTTIME, /proc/uptime counts in the same clock): a stopped tick keeps its last values, and age.stale says when that is what you are reading. The rows are per-tick gauges: two reads see different values even with no traffic change, and a gauge that went down between reads is not a counter wrap (since says what the difference means). cfo is tracked only while a station interface is associated: unavailable says when it means nothing. in_force names the state the values were computed in (interface type, link, association, channel, the baseband's energy-detect flag, what the module parameters asked for) so a reader can tell a telemetry value from a measurement of the live channel.

| | |
|:---|:---|
| Safety | read |
| Privilege | none |
| Idempotent | yes |
| Since | 1.3 |
| Conformance case | `counters_telemetry` |
| Python | `Interface(ifname).counters.telemetry(*, previous=None, timeout_ms=None)` |
| Python, client | `client().counters.telemetry(ifname, *, previous=None, timeout_ms=None)` |
| Tool | `rtl8814au_counters_telemetry`; options: timeout_ms |
| Transport | ethtool `{"requests": ["ETHTOOL_GDRVINFO", "ETHTOOL_GSSET_INFO", "ETHTOOL_GSTRINGS", "ETHTOOL_GSTATS"]}` |
| Transport | rtnetlink |
| Transport | sysfs `{"paths": ["/sys/module/MODULE/srcversion", "/sys/module/MODULE/parameters/rtw_adaptivity_en", "/sys/module/MODULE/parameters/rtw_phydm_hold", "/sys/class/ieee80211/*/device/driver/module", "/sys/class/ieee80211/*/device/../devnum"]}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_IFINDEX"], "cmd": "NL80211_CMD_GET_STATION"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_IFINDEX"], "cmd": "NL80211_CMD_GET_INTERFACE"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_IFINDEX"], "cmd": "NL80211_CMD_GET_STATION"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_SPLIT_WIPHY_DUMP"], "cmd": "NL80211_CMD_GET_WIPHY"}` |
| Transport | procfs `{"paths": ["/proc/sys/kernel/random/boot_id", "/proc/uptime"]}` |
| Errors | `not_found`, `not_our_driver`, `invalid_argument`, `no_device`, `timeout`, `kernel`, `unavailable` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `ifname` | yes | [Ifname](schema-Ifname.md) | - |
| `previous` | no | `{"additionalProperties": false, "properties": {"epoch": {"$ref": "#/components/schemas/Epoch"}, "raw": {"additionalProperties": {"type": "integer"}, "type": "object"}, "tick": {"type": ["integer", "null"]}, "tick_ns": {"type": ["integer", "null"]}}, "required": ["tick", "tick_ns", "raw", "epoch"], "type": "object"}` | - |

Result `telemetry`: [Telemetry](schema-Telemetry.md)

Examples: [op-counters.telemetry-examples.md](op-counters.telemetry-examples.md).
