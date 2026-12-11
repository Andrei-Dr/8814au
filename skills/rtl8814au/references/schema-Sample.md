<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# Sample

The `Sample` schema of the catalog.

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "properties": {
    "capture": {
      "$ref": "#/components/schemas/CaptureReport"
    },
    "frames": {
      "items": {
        "$ref": "#/components/schemas/Frame"
      },
      "type": "array"
    }
  },
  "required": [
    "frames",
    "capture"
  ],
  "type": "object"
}
```
