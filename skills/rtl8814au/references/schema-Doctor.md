<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# Doctor

The `Doctor` schema of the catalog.

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "properties": {
    "capabilities": {
      "additionalProperties": false,
      "properties": {
        "CAP_NET_ADMIN": {
          "type": "boolean"
        },
        "CAP_NET_RAW": {
          "type": "boolean"
        }
      },
      "required": [
        "CAP_NET_ADMIN",
        "CAP_NET_RAW"
      ],
      "type": "object"
    },
    "module": {
      "additionalProperties": false,
      "properties": {
        "loaded": {
          "type": "boolean"
        },
        "match": {
          "$ref": "#/components/schemas/Match"
        },
        "rtw_api": {
          "type": [
            "string",
            "null"
          ]
        }
      },
      "required": [
        "loaded",
        "rtw_api",
        "match"
      ],
      "type": "object"
    },
    "ops": {
      "additionalProperties": {
        "additionalProperties": false,
        "properties": {
          "may_run": {
            "type": "boolean"
          },
          "reason": {
            "type": [
              "string",
              "null"
            ]
          }
        },
        "required": [
          "may_run",
          "reason"
        ],
        "type": "object"
      },
      "description": "every catalog op: may this process run it now, else why not",
      "type": "object"
    },
    "problems": {
      "items": {
        "type": "string"
      },
      "type": "array"
    }
  },
  "required": [
    "capabilities",
    "module",
    "ops",
    "problems"
  ],
  "type": "object"
}
```
