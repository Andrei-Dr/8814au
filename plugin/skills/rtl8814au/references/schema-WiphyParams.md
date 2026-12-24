<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# WiphyParams

The `WiphyParams` schema of the catalog.

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "properties": {
    "coverage_class": {
      "description": "the 802.11 coverage class; null when the kernel reports none",
      "type": [
        "integer",
        "null"
      ]
    },
    "frag_threshold": {
      "description": "bytes; null is off (or none reported: raw tells which)",
      "type": [
        "integer",
        "null"
      ]
    },
    "phy": {
      "type": [
        "string",
        "null"
      ]
    },
    "raw": {
      "additionalProperties": false,
      "description": "the values as nl80211 carries them (u8 retry limits and coverage class, u32 thresholds, 4294967295 = off); null when absent from the dump",
      "properties": {
        "coverage_class": {
          "type": [
            "integer",
            "null"
          ]
        },
        "frag_threshold": {
          "type": [
            "integer",
            "null"
          ]
        },
        "retry_long": {
          "type": [
            "integer",
            "null"
          ]
        },
        "retry_short": {
          "type": [
            "integer",
            "null"
          ]
        },
        "rts_threshold": {
          "type": [
            "integer",
            "null"
          ]
        }
      },
      "required": [
        "retry_short",
        "retry_long",
        "rts_threshold",
        "frag_threshold",
        "coverage_class"
      ],
      "type": "object"
    },
    "retry_long": {
      "description": "transmissions of a frame over the RTS threshold, in force; null when the kernel reports none",
      "type": [
        "integer",
        "null"
      ]
    },
    "retry_short": {
      "description": "transmissions of a frame at or under the RTS threshold, in force; null when the kernel reports none",
      "type": [
        "integer",
        "null"
      ]
    },
    "rts_threshold": {
      "description": "bytes; null is off (or none reported: raw tells which)",
      "type": [
        "integer",
        "null"
      ]
    },
    "standing": {
      "description": "reported: the kernel's read-back of the values the driver programs (from rtw_api 1.5), not a measurement of the air",
      "enum": [
        "reported"
      ]
    },
    "wiphy": {
      "type": "integer"
    }
  },
  "required": [
    "wiphy",
    "phy",
    "retry_short",
    "retry_long",
    "rts_threshold",
    "frag_threshold",
    "coverage_class",
    "raw",
    "standing"
  ],
  "type": "object"
}
```
