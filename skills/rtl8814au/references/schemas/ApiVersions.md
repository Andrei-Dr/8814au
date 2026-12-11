<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# ApiVersions

The `ApiVersions` schema of the catalog.

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "properties": {
    "driver": {
      "type": [
        "string",
        "null"
      ]
    },
    "match": {
      "anyOf": [
        {
          "$ref": "#/components/schemas/Match"
        },
        {
          "type": "null"
        }
      ]
    },
    "sdk": {
      "type": "string"
    }
  },
  "required": [
    "sdk",
    "driver",
    "match"
  ],
  "type": "object"
}
```
