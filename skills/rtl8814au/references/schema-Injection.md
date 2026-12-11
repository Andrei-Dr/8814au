<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# Injection

What one monitor.inject call put on the air. sent counts the frames the kernel accepted; a frame the driver dropped after accepting it is in the interface's statistics, not here. bytes is the 802.11 payload of those frames, the radiotap header not counted. pps is null when elapsed_ns is 0: the kernel took every frame without the loop ever waiting.

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "description": "What one monitor.inject call put on the air. sent counts the frames the kernel accepted; a frame the driver dropped after accepting it is in the interface's statistics, not here. bytes is the 802.11 payload of those frames, the radiotap header not counted. pps is null when elapsed_ns is 0: the kernel took every frame without the loop ever waiting.",
  "properties": {
    "bytes": {
      "minimum": 0,
      "type": "integer"
    },
    "elapsed_ns": {
      "description": "nanoseconds from the first send to the last",
      "minimum": 0,
      "type": "integer"
    },
    "pps": {
      "anyOf": [
        {
          "type": "number"
        },
        {
          "type": "null"
        }
      ],
      "description": "frames per second over elapsed_ns"
    },
    "sent": {
      "minimum": 0,
      "type": "integer"
    },
    "stopped_at_deadline": {
      "description": "the call's timeout_ms stopped the loop; the rest of the plan was not sent",
      "type": "boolean"
    }
  },
  "required": [
    "sent",
    "bytes",
    "elapsed_ns",
    "stopped_at_deadline",
    "pps"
  ],
  "type": "object"
}
```
