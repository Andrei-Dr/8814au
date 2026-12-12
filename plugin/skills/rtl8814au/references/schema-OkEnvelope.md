<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# OkEnvelope

changed and previous on write ops (changed null when the state before is unknown); dry_run and would_send on a dry run of a write op, whose result is null (nothing happened) while changed and previous say what the write would do

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "description": "changed and previous on write ops (changed null when the state before is unknown); dry_run and would_send on a dry run of a write op, whose result is null (nothing happened) while changed and previous say what the write would do",
  "properties": {
    "api": {
      "$ref": "#/components/schemas/ApiVersions"
    },
    "changed": {
      "type": [
        "boolean",
        "null"
      ]
    },
    "dry_run": {
      "const": true
    },
    "ok": {
      "const": true
    },
    "op": {
      "type": "string"
    },
    "previous": {
      "type": [
        "object",
        "null"
      ]
    },
    "result": {},
    "warnings": {
      "items": {
        "type": "string"
      },
      "type": "array"
    },
    "would_send": {
      "items": {
        "type": "object"
      },
      "type": "array"
    }
  },
  "required": [
    "ok",
    "op",
    "api",
    "result",
    "warnings"
  ],
  "type": "object"
}
```
