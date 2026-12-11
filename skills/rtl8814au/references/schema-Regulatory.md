<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# Regulatory

The `Regulatory` schema of the catalog.

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "properties": {
    "adapters": {
      "items": {
        "$ref": "#/components/schemas/RegAdapter"
      },
      "type": "array"
    },
    "global": {
      "$ref": "#/components/schemas/RegDomain"
    }
  },
  "required": [
    "global",
    "adapters"
  ],
  "type": "object"
}
```
