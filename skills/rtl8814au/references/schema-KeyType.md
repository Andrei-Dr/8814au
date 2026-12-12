<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# KeyType

nl80211's MIC key types; the MIC failure event names the key type that failed

Parent skill: rtl8814au

```json
{
  "description": "nl80211's MIC key types; the MIC failure event names the key type that failed",
  "enum": [
    "group",
    "pairwise",
    "peerkey"
  ],
  "x-uapi-enum": "nl80211_key_type"
}
```
