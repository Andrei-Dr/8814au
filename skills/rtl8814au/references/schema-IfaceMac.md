<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# IfaceMac

The `IfaceMac` schema of the catalog.

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "properties": {
    "ifname": {
      "type": "string"
    },
    "mac": {
      "description": "the address the interface reports after the request (GET_INTERFACE), lowercase",
      "type": [
        "string",
        "null"
      ]
    }
  },
  "required": [
    "ifname",
    "mac"
  ],
  "type": "object"
}
```
