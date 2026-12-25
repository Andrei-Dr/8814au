<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# CountersWatch

The `CountersWatch` schema of the catalog.

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "properties": {
    "counters": {
      "items": {
        "$ref": "#/components/schemas/CounterDelta"
      },
      "type": "array"
    },
    "elapsed_ms": {
      "description": "the time between the two reads, on the monotonic clock",
      "minimum": 0,
      "type": "integer"
    },
    "epoch": {
      "$ref": "#/components/schemas/Epoch"
    },
    "head_loss": {
      "$ref": "#/components/schemas/HeadLoss"
    },
    "invalid_reason": {
      "type": [
        "string",
        "null"
      ]
    },
    "read_from": {
      "description": "the interface whose counters were read: the one named, or for a monitor vif (no ethtool statistics of its own) the adapter interface on its wiphy",
      "type": "string"
    },
    "receive_filter": {
      "$ref": "#/components/schemas/ReceiveFilter"
    },
    "valid": {
      "description": "false when the two reads do not count in one record: the epoch changed (the module reloaded, the interface was recreated, the machine rebooted) or a counter went backward; every delta and estimate is then null",
      "type": "boolean"
    }
  },
  "required": [
    "read_from",
    "elapsed_ms",
    "valid",
    "invalid_reason",
    "counters",
    "head_loss",
    "receive_filter",
    "epoch"
  ],
  "type": "object"
}
```
