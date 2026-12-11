<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# OpsList

The `OpsList` schema of the catalog.

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "properties": {
    "ops": {
      "items": {
        "additionalProperties": false,
        "properties": {
          "available": {
            "type": "boolean"
          },
          "name": {
            "type": "string"
          },
          "privilege": {
            "type": "string"
          },
          "reason": {
            "type": [
              "string",
              "null"
            ]
          },
          "safety": {
            "$ref": "#/components/schemas/Safety"
          },
          "summary": {
            "type": "string"
          }
        },
        "required": [
          "name",
          "summary",
          "safety",
          "privilege",
          "available",
          "reason"
        ],
        "type": "object"
      },
      "type": "array"
    }
  },
  "required": [
    "ops"
  ],
  "type": "object"
}
```
