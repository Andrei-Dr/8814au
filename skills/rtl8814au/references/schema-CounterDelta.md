<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# CounterDelta

The `CounterDelta` schema of the catalog.

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "properties": {
    "delta": {
      "description": "end - start; null when the window is not valid, never negative",
      "minimum": 0,
      "type": [
        "integer",
        "null"
      ]
    },
    "end": {
      "description": "null when the end read lacks the counter",
      "type": [
        "integer",
        "null"
      ]
    },
    "name": {
      "type": "string"
    },
    "start": {
      "type": "integer"
    },
    "unit": {
      "type": [
        "string",
        "null"
      ]
    }
  },
  "required": [
    "name",
    "unit",
    "start",
    "end",
    "delta"
  ],
  "type": "object"
}
```
