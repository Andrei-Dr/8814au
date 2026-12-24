<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# WiphyThreshold

bytes, or off (sent as (u32)-1)

Parent skill: rtl8814au

```json
{
  "anyOf": [
    {
      "maximum": 4294967294,
      "minimum": 0,
      "type": "integer",
      "x-policy": "what the nl80211 u32 carries, (u32)-1 being off; the driver's own range is its answer"
    },
    {
      "const": "off"
    }
  ],
  "description": "bytes, or off (sent as (u32)-1)"
}
```
