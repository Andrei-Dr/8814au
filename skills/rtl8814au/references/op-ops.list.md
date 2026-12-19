<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# ops.list

Every op of this catalog with its safety class, privilege and, against the loaded module and this process, available true or the reason it is not.

Parent skill: rtl8814au

| | |
|:---|:---|
| Safety | read |
| Privilege | none |
| Idempotent | yes |
| Since | 1.0 |
| Conformance case | `ops_list` |
| Python | `client().ops.list(*, available_only=False, safety=None, timeout_ms=None)` |
| Tool | `rtl8814au_ops_list`; options: timeout_ms |
| Transport | local |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_SPLIT_WIPHY_DUMP"], "cmd": "NL80211_CMD_GET_WIPHY"}` |
| Transport | sysfs `{"paths": ["/sys/class/ieee80211/*/device/driver/module"]}` |
| Errors | `invalid_argument`, `no_device`, `timeout`, `kernel`, `unavailable` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `available_only` | no | `{"default": false, "type": "boolean"}` | - |
| `safety` | no | [Safety](schema-Safety.md) | set by the SDK (the SDK's safety classes): one of "read", "reversible", "disruptive", "transmit", "persistent" |

Result `ops`: [OpsList](schema-OpsList.md)

Examples: [op-ops.list-examples.md](op-ops.list-examples.md).
