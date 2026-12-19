<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# CrcShare

a PHY type's CRC32 verdicts of the last tick period; null when its rows are missing

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "description": "a PHY type's CRC32 verdicts of the last tick period; null when its rows are missing",
  "properties": {
    "err_pct": {
      "description": "the failing share of the verdicts, null when there were none",
      "type": [
        "number",
        "null"
      ]
    },
    "total_ppdus": {
      "minimum": 0,
      "type": [
        "integer",
        "null"
      ]
    }
  },
  "required": [
    "total_ppdus",
    "err_pct"
  ],
  "type": [
    "object",
    "null"
  ]
}
```
