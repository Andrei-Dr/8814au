<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# Channel

The `Channel` schema of the catalog.

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "properties": {
    "center_freq1": {
      "type": [
        "integer",
        "null"
      ]
    },
    "freq": {
      "type": "integer"
    },
    "ifname": {
      "type": "string"
    },
    "width": {
      "type": "integer"
    }
  },
  "required": [
    "ifname",
    "freq",
    "width"
  ],
  "type": "object"
}
```
