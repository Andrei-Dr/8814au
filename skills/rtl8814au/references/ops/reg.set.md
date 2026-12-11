<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# reg.set

Tell the kernel the country to use, as iw reg set ALPHA2 (00 = world): a user regulatory hint, system-wide, for every wireless adapter of the machine. The kernel applies a hint asynchronously and may drop it (a code its regulatory database lacks, a hint that comes while an earlier one is not yet applied); the op sends it, waits for the global domain to change and for each adapter that reports its channel plan to take the country, then reads the domain back with the adapters' channels. The result says what the kernel has in force, not what was asked.

Parent skill: rtl8814au

The hint is always sent, also when its country is in force already: the kernel decides (it drops a hint for the country in force as already set, unless an AP's country was intersected), and the op reports what is in force after it. in_force says whether the global domain read back is the one asked; changed is true when the domain read back differs from the one before and null when it does not (the hint was dropped, or changed nothing visible), with a warning. A change by the deadline that is not the one asked (98, an intersection with an AP's country, or another hint at the same time) is reported, not taken for the one asked. An adapter whose module reports its channel plan (the ethtool -S rows reg_chplan and reg_country, written last, after the channels and the TX power followed) is read until its rows show the country, so the channels read after are the ones the driver applied; the wait for the rows is bounded from the moment the domain moved. When they do not take the country, a warning names why: rtw_regd_user_hint at 0 (read before the hint; the op then does not wait for the rows, and the warning says how to let the driver follow: the parameter at 1, then the country again after another one, since the kernel drops a hint for the country in force), or else an EEPROM-enforced plan, no plan for the country, or the adapter suspended (the driver applies the country when it resumes; nothing the SDK reads tells this from the others). A warning also says when the country asked is in force already but an adapter's plan is not it (the same sequence fixes it), and when an adapter's rows could not be read back. A 00 hint brings back the load-time plan. For an adapter whose module has no such rows, a warning says when its channel flags did not change: the driver keeps the channel plan of its load-time parameters (rtw_country_code, rtw_channel_plan) and only the kernel's power limits follow the hint. changed is also true when an adapter's plan moved. The wait leaves room for the read-back, and a hint whose read-back the time left cannot cover is not sent (timeout, nothing sent); if the op's time still runs out after the hint was sent, the result carries the last domain read and no adapters, with a warning, never an error that loses previous.

| | |
|:---|:---|
| Safety | persistent |
| Privilege | CAP_NET_ADMIN |
| Idempotent | yes |
| Since | 1.0 |
| Conformance case | `reg_set` |
| Python | `client().reg.set(alpha2, *, dry_run=False, allow=(), timeout_ms=None)` |
| Tool | `rtl8814au_reg_set`; options: dry_run, allow, timeout_ms |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_REG_ALPHA2"], "cmd": "NL80211_CMD_REQ_SET_REG"}` |
| Transport | nl80211 `{"attrs": [], "cmd": "NL80211_CMD_GET_REG"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_SPLIT_WIPHY_DUMP"], "cmd": "NL80211_CMD_GET_WIPHY"}` |
| Transport | nl80211 `{"attrs": [], "cmd": "NL80211_CMD_GET_INTERFACE"}` |
| Transport | ethtool `{"requests": ["ETHTOOL_GDRVINFO", "ETHTOOL_GSSET_INFO", "ETHTOOL_GSTRINGS", "ETHTOOL_GSTATS"]}` |
| Transport | sysfs `{"paths": ["/sys/class/ieee80211/*/device/driver/module", "/sys/module/MODULE/parameters/rtw_regd_user_hint"]}` |
| Errors | `permission`, `invalid_argument`, `no_device`, `timeout`, `drift`, `kernel`, `unavailable` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `alpha2` | yes | [Alpha2](../schemas/Alpha2.md) | set by the SDK (the SDK takes a country in capitals, the regulatory database's own form (the kernel's check also lets lowercase letters through)): any |

Result `regulatory`: [RegulatorySet](../schemas/RegulatorySet.md)

What it replaced (`previous`): `{"additionalProperties": false, "properties": {"alpha2": {"type": "string"}}, "required": ["alpha2"], "type": "object"}`

Examples: [reg.set-examples.md](reg.set-examples.md).
