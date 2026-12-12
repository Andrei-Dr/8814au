<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# RegChannel

The `RegChannel` schema of the catalog.

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "properties": {
    "dfs_cac_ms": {
      "type": [
        "integer",
        "null"
      ]
    },
    "dfs_state": {
      "anyOf": [
        {
          "$ref": "#/components/schemas/DfsStateResult"
        },
        {
          "type": "null"
        }
      ]
    },
    "flags": {
      "description": "the channel's flags as the kernel has them: each NL80211_FREQUENCY_ATTR_* flag attribute the map types (disabled, no_ir, radar, the limit flags, ...), lowercase without the prefix, in uAPI order",
      "items": {
        "type": "string"
      },
      "type": "array"
    },
    "freq": {
      "type": "integer"
    },
    "max_tx_power_mbm": {
      "type": [
        "integer",
        "null"
      ]
    }
  },
  "required": [
    "freq",
    "flags",
    "max_tx_power_mbm",
    "dfs_state",
    "dfs_cac_ms"
  ],
  "type": "object"
}
```
