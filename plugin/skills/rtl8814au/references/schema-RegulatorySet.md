<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# RegulatorySet

The `RegulatorySet` schema of the catalog.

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
    },
    "in_force": {
      "description": "the global domain read back is the one asked for",
      "type": "boolean"
    },
    "requested": {
      "$ref": "#/components/schemas/Alpha2"
    }
  },
  "required": [
    "requested",
    "in_force",
    "global",
    "adapters"
  ],
  "type": "object"
}
```
