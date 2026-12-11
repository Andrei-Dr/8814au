<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# reg.get

The regulatory domain in force, as iw reg get: the kernel's global domain (alpha2, DFS region, rules), and per adapter of this driver the domain the wiphy holds of its own (this driver registers a custom domain) and its channels as the kernel has them now (disabled, no_ir, radar, the limit flags, max TX power, DFS state), with the driver's channel plan in force (plan) when the module reports it.

Parent skill: rtl8814au

This driver applies its own channel plan to its channels. A module that reports its plan (the ethtool -S rows reg_chplan and reg_country) takes a country a user tells the kernel into that plan, unless its EEPROM enforces one, it has no plan for the country, or its parameter rtw_regd_user_hint is 0; a module without the rows keeps the plan of its load-time parameters (rtw_country_code, rtw_channel_plan), and only the kernel's limits follow a later country. The channels list is therefore what to read for what an adapter may use.

| | |
|:---|:---|
| Safety | read |
| Privilege | none |
| Idempotent | yes |
| Since | 1.0 |
| Conformance case | `reg_get` |
| Python | `Adapter(adapter).reg.get(*, timeout_ms=None)` |
| Python, client | `client().reg.get(*, adapter=None, timeout_ms=None)` |
| Tool | `rtl8814au_reg_get`; options: timeout_ms |
| Transport | nl80211 `{"attrs": [], "cmd": "NL80211_CMD_GET_REG"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_SPLIT_WIPHY_DUMP"], "cmd": "NL80211_CMD_GET_WIPHY"}` |
| Transport | nl80211 `{"attrs": [], "cmd": "NL80211_CMD_GET_INTERFACE"}` |
| Transport | ethtool `{"requests": ["ETHTOOL_GDRVINFO", "ETHTOOL_GSSET_INFO", "ETHTOOL_GSTRINGS", "ETHTOOL_GSTATS"]}` |
| Transport | sysfs `{"paths": ["/sys/class/ieee80211/*/device/driver/module"]}` |
| Errors | `not_found`, `not_our_driver`, `invalid_argument`, `no_device`, `timeout`, `kernel`, `unavailable` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `adapter` | no | [AdapterRef](../schemas/AdapterRef.md) | - |

Result `regulatory`: [Regulatory](../schemas/Regulatory.md)

Examples: [reg.get-examples.md](reg.get-examples.md).
