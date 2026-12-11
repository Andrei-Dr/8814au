<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# IfaceType

The `IfaceType` schema of the catalog.

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "properties": {
    "ifindex": {
      "type": "integer"
    },
    "ifname": {
      "type": "string"
    },
    "iftype": {
      "$ref": "#/components/schemas/IftypeResult"
    },
    "mac": {
      "type": [
        "string",
        "null"
      ]
    },
    "wiphy": {
      "type": "integer"
    }
  },
  "required": [
    "ifname",
    "ifindex",
    "wiphy",
    "iftype"
  ],
  "type": "object"
}
```
