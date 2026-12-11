<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# MonitorFlag

nl80211's monitor flags; which ones the loaded driver reads is its build's to say (monitor.profile flags, checked at call time)

Parent skill: rtl8814au

```json
{
  "description": "nl80211's monitor flags; which ones the loaded driver reads is its build's to say (monitor.profile flags, checked at call time)",
  "enum": [
    "fcsfail",
    "plcpfail",
    "control",
    "other_bss",
    "cook_frames",
    "active"
  ],
  "x-uapi-enum": "nl80211_mntr_flags"
}
```
