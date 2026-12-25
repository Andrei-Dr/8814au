<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# ReceiveFilter

whether the interface read takes frames with an FCS error (the gauges mon_fcsfail_if and mon_fcsfail_vif, read with each read of the counters), which changes what head and orphan count

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "description": "whether the interface read takes frames with an FCS error (the gauges mon_fcsfail_if and mon_fcsfail_vif, read with each read of the counters), which changes what head and orphan count",
  "properties": {
    "changed": {
      "description": "a gauge differed between the two reads: the estimate is then null",
      "type": [
        "boolean",
        "null"
      ]
    },
    "mon_fcsfail_if": {
      "type": [
        "integer",
        "null"
      ]
    },
    "mon_fcsfail_vif": {
      "type": [
        "integer",
        "null"
      ]
    },
    "state": {
      "description": "fcsfail when mon_fcsfail_if is 1 at the end read, default when it is 0, null when the module reports no such gauge",
      "enum": [
        "default",
        "fcsfail",
        null
      ]
    }
  },
  "required": [
    "state",
    "changed",
    "mon_fcsfail_if",
    "mon_fcsfail_vif"
  ],
  "type": "object"
}
```
