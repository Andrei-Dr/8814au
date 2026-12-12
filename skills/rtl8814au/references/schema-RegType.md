<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# RegType

nl80211's regulatory domain types: what kind of domain a regulatory change set

Parent skill: rtl8814au

```json
{
  "description": "nl80211's regulatory domain types: what kind of domain a regulatory change set",
  "enum": [
    "country",
    "world",
    "custom_world",
    "intersection"
  ],
  "x-uapi-enum": "nl80211_reg_type"
}
```
