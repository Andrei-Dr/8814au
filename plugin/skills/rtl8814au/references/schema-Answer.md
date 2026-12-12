<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# Answer

One received frame the exchange took as an answer.

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "description": "One received frame the exchange took as an answer.",
  "properties": {
    "delta_ns": {
      "description": "ts_ns minus the host's estimated time of the last send at or before the frame's arrival (see Exchange)",
      "type": "integer"
    },
    "frame": {
      "$ref": "#/components/schemas/Frame"
    },
    "ts_ns": {
      "description": "the kernel's receive timestamp of the frame, nanoseconds since the epoch",
      "type": "integer"
    }
  },
  "required": [
    "ts_ns",
    "delta_ns",
    "frame"
  ],
  "type": "object"
}
```
