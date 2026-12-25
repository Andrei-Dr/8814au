<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# HeadLoss

the share of A-MPDUs the interface received whose first MPDU did not arrive or came without its PHY status, from the deltas of rx_mon_ampdu_head, _hit, _orphan and _orphan_burst

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "description": "the share of A-MPDUs the interface received whose first MPDU did not arrive or came without its PHY status, from the deltas of rx_mon_ampdu_head, _hit, _orphan and _orphan_burst",
  "properties": {
    "absent": {
      "description": "the four counters this module does not have (its live string set); the estimate is null while any is absent",
      "items": {
        "type": "string"
      },
      "type": "array"
    },
    "b": {
      "description": "orphan_burst / n, a lower bound on the share",
      "type": [
        "number",
        "null"
      ]
    },
    "b_high": {
      "description": "its high end; with no burst seen (b = 0) the most the share can be, z^2 / (n + z^2)",
      "type": [
        "number",
        "null"
      ]
    },
    "b_low": {
      "description": "the Wilson 95 % interval of b (z = 1.96), low end",
      "type": [
        "number",
        "null"
      ]
    },
    "m": {
      "description": "orphan / (head + hit + orphan): the MPDUs without a PHY status of their own and without a match, among the aggregated MPDUs counted; a point estimate",
      "type": [
        "number",
        "null"
      ]
    },
    "mpdus_per_burst": {
      "description": "(head + hit + orphan) / n",
      "type": [
        "number",
        "null"
      ]
    },
    "n": {
      "description": "the A-MPDUs counted: head + orphan_burst",
      "minimum": 0,
      "type": [
        "integer",
        "null"
      ]
    },
    "reason": {
      "description": "why b is null; null when it is not",
      "type": [
        "string",
        "null"
      ]
    }
  },
  "required": [
    "absent",
    "n",
    "b",
    "b_low",
    "b_high",
    "m",
    "mpdus_per_burst",
    "reason"
  ],
  "type": "object"
}
```
