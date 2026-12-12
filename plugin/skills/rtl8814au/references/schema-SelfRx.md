<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# SelfRx

Whether the radio heard the frames this call sent: frames received inside the window whose bytes are one of the frames sent (the FCS the hardware appends not counted).

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "description": "Whether the radio heard the frames this call sent: frames received inside the window whose bytes are one of the frames sent (the FCS the hardware appends not counted).",
  "properties": {
    "count": {
      "description": "echoes heard inside the window",
      "minimum": 0,
      "type": "integer"
    },
    "first_ts_ns": {
      "anyOf": [
        {
          "type": "integer"
        },
        {
          "type": "null"
        }
      ],
      "description": "the kernel timestamp of the first echo heard, null when heard is false"
    },
    "heard": {
      "type": "boolean"
    }
  },
  "required": [
    "heard",
    "count",
    "first_ts_ns"
  ],
  "type": "object"
}
```
