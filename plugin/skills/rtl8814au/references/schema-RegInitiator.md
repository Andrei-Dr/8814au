<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# RegInitiator

nl80211's regulatory initiators: who asked for the regulatory change an event reports

Parent skill: rtl8814au

```json
{
  "description": "nl80211's regulatory initiators: who asked for the regulatory change an event reports",
  "enum": [
    "core",
    "user",
    "driver",
    "country_ie"
  ],
  "x-uapi-enum": "nl80211_reg_initiator"
}
```
