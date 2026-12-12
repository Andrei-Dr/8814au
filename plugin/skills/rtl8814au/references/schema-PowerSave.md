<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# PowerSave

The `PowerSave` schema of the catalog.

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "properties": {
    "enabled": {
      "description": "the power save state cfg80211 keeps for the interface, read back after the request (GET_POWER_SAVE); null when the kernel reports none",
      "type": [
        "boolean",
        "null"
      ]
    },
    "ifname": {
      "type": "string"
    }
  },
  "required": [
    "ifname",
    "enabled"
  ],
  "type": "object"
}
```
