<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# Bitrates

The `Bitrates` schema of the catalog.

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "properties": {
    "bands": {
      "additionalProperties": {
        "$ref": "#/components/schemas/BitrateBandResult"
      },
      "description": "each band given, as sent (null: the field was not given and keeps every rate of the band)",
      "type": "object"
    },
    "cleared": {
      "description": "true: no bands were given, every rate is back",
      "type": "boolean"
    },
    "ifname": {
      "type": "string"
    },
    "scope": {
      "description": "the driver keeps one mask per interface",
      "enum": [
        "interface"
      ]
    },
    "standing": {
      "description": "requested: the mask as the driver took it (its ACK); nl80211 has no read path for the mask in force",
      "enum": [
        "requested"
      ]
    }
  },
  "required": [
    "ifname",
    "scope",
    "cleared",
    "bands",
    "standing"
  ],
  "type": "object"
}
```
