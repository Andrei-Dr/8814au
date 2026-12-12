<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# BssStatus

nl80211's BSS status: this interface is authenticated with, associated with, or joined to the BSS

Parent skill: rtl8814au

```json
{
  "description": "nl80211's BSS status: this interface is authenticated with, associated with, or joined to the BSS",
  "enum": [
    "authenticated",
    "associated",
    "ibss_joined"
  ],
  "x-uapi-enum": "nl80211_bss_status"
}
```
