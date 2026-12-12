<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# ErrorEnvelope

The `ErrorEnvelope` schema of the catalog.

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "properties": {
    "api": {
      "$ref": "#/components/schemas/ApiVersions"
    },
    "error": {
      "additionalProperties": false,
      "properties": {
        "code": {
          "enum": [
            "not_found",
            "not_our_driver",
            "permission",
            "unsupported",
            "invalid_argument",
            "busy",
            "no_device",
            "timeout",
            "drift",
            "kernel",
            "wrong_state",
            "unavailable"
          ]
        },
        "errno": {
          "type": [
            "integer",
            "null"
          ]
        },
        "errno_name": {
          "type": [
            "string",
            "null"
          ]
        },
        "extack": {
          "type": [
            "string",
            "null"
          ]
        },
        "hint": {
          "type": [
            "string",
            "null"
          ]
        },
        "message": {
          "type": "string"
        },
        "retryable": {
          "type": "boolean"
        },
        "transport": {
          "type": [
            "object",
            "null"
          ]
        }
      },
      "required": [
        "code",
        "errno",
        "errno_name",
        "extack",
        "message",
        "hint",
        "retryable",
        "transport"
      ],
      "type": "object"
    },
    "ok": {
      "const": false
    },
    "op": {
      "type": "string"
    }
  },
  "required": [
    "ok",
    "op",
    "api",
    "error"
  ],
  "type": "object"
}
```
