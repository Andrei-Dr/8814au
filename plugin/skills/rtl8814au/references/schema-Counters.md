<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# Counters

The `Counters` schema of the catalog.

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "properties": {
    "counters": {
      "items": {
        "additionalProperties": false,
        "properties": {
          "domain": {
            "type": [
              "string",
              "null"
            ]
          },
          "kind": {
            "type": [
              "string",
              "null"
            ]
          },
          "name": {
            "type": "string"
          },
          "scope": {
            "type": [
              "string",
              "null"
            ]
          },
          "unit": {
            "type": [
              "string",
              "null"
            ]
          },
          "value": {
            "minimum": 0,
            "type": "integer"
          }
        },
        "required": [
          "name",
          "value"
        ],
        "type": "object"
      },
      "type": "array"
    },
    "epoch": {
      "$ref": "#/components/schemas/Epoch"
    },
    "labeled": {
      "type": "boolean"
    },
    "read_from": {
      "type": "string"
    }
  },
  "required": [
    "read_from",
    "labeled",
    "counters",
    "epoch"
  ],
  "type": "object"
}
```
