<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# Identity

The `Identity` schema of the catalog.

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "properties": {
    "adapters": {
      "items": {
        "$ref": "#/components/schemas/AdapterIdentity"
      },
      "type": "array"
    },
    "capture_engine": {
      "$ref": "#/components/schemas/CaptureEngine"
    },
    "kernel": {
      "type": [
        "string",
        "null"
      ]
    },
    "match": {
      "$ref": "#/components/schemas/Match"
    },
    "module": {
      "additionalProperties": false,
      "properties": {
        "loaded": {
          "type": "boolean"
        },
        "rtw_api": {
          "type": [
            "string",
            "null"
          ]
        },
        "srcversion": {
          "type": [
            "string",
            "null"
          ]
        },
        "version": {
          "type": [
            "string",
            "null"
          ]
        }
      },
      "required": [
        "loaded",
        "version",
        "srcversion",
        "rtw_api"
      ],
      "type": "object"
    }
  },
  "required": [
    "module",
    "kernel",
    "match",
    "adapters",
    "capture_engine"
  ],
  "type": "object"
}
```
