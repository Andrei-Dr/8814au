<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# AdapterList

The `AdapterList` schema of the catalog.

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "properties": {
    "adapters": {
      "items": {
        "additionalProperties": false,
        "properties": {
          "interfaces": {
            "items": {
              "type": "string"
            },
            "type": "array"
          },
          "phy": {
            "type": "string"
          },
          "wiphy": {
            "type": "integer"
          }
        },
        "required": [
          "wiphy",
          "phy",
          "interfaces"
        ],
        "type": "object"
      },
      "type": "array"
    },
    "other_drivers": {
      "minimum": 0,
      "type": "integer"
    }
  },
  "required": [
    "adapters",
    "other_drivers"
  ],
  "type": "object"
}
```
