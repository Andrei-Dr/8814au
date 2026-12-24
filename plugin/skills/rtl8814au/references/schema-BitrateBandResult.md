<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# BitrateBandResult

The `BitrateBandResult` schema of the catalog.

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "properties": {
    "gi": {
      "enum": [
        "default",
        "lgi",
        "sgi"
      ]
    },
    "ht_mcs": {
      "items": {
        "type": "integer"
      },
      "type": [
        "array",
        "null"
      ]
    },
    "legacy_mbps": {
      "items": {
        "type": "number"
      },
      "type": [
        "array",
        "null"
      ]
    },
    "legacy_raw": {
      "description": "NL80211_TXRATE_LEGACY as sent: 500 kbps units",
      "items": {
        "type": "integer"
      },
      "type": [
        "array",
        "null"
      ]
    },
    "vht_mcs": {
      "items": {
        "items": {
          "type": "integer"
        },
        "type": "array"
      },
      "type": [
        "array",
        "null"
      ]
    },
    "vht_raw": {
      "description": "NL80211_TXRATE_VHT as sent: the 16 bytes of struct nl80211_txrate_vht (__u16 mcs[8], host order)",
      "items": {
        "type": "integer"
      },
      "type": [
        "array",
        "null"
      ]
    }
  },
  "required": [
    "legacy_mbps",
    "legacy_raw",
    "ht_mcs",
    "vht_mcs",
    "vht_raw",
    "gi"
  ],
  "type": "object"
}
```
