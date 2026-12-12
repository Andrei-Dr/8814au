<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# ScanResults

The `ScanResults` schema of the catalog.

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "properties": {
    "bsses": {
      "items": {
        "$ref": "#/components/schemas/Bss"
      },
      "type": "array"
    },
    "ifname": {
      "type": "string"
    },
    "max_age_ms": {
      "minimum": 0,
      "type": "integer"
    }
  },
  "required": [
    "ifname",
    "max_age_ms",
    "bsses"
  ],
  "type": "object"
}
```
