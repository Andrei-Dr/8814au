<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# IfaceList

The `IfaceList` schema of the catalog.

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "properties": {
    "interfaces": {
      "items": {
        "$ref": "#/components/schemas/IfaceType"
      },
      "type": "array"
    }
  },
  "required": [
    "interfaces"
  ],
  "type": "object"
}
```
