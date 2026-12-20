<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# driver.doctor

What this process can do here: its capabilities, the module, the pyroute2 in use, and for each op whether it may run or why not.

Parent skill: rtl8814au

| | |
|:---|:---|
| Safety | read |
| Privilege | none |
| Idempotent | yes |
| Since | 1.0 |
| Conformance case | `driver_doctor` |
| Python | `client().driver.doctor(*, timeout_ms=None)` |
| Tool | `rtl8814au_driver_doctor`; options: timeout_ms |
| Transport | local |
| Transport | sysfs `{"paths": ["/sys/module/MODULE", "/sys/class/ieee80211/*/device/driver/module"]}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_SPLIT_WIPHY_DUMP"], "cmd": "NL80211_CMD_GET_WIPHY"}` |
| Transport | procfs `{"paths": ["/proc/self/status"]}` |
| Errors | `invalid_argument`, `no_device`, `timeout`, `kernel`, `unavailable` |

Parameters: none.

Result `doctor`: [Doctor](schema-Doctor.md)

Examples: [op-driver.doctor-examples.md](op-driver.doctor-examples.md).
