<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# RegPlan

The `RegPlan` schema of the catalog.

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "properties": {
    "chplan": {
      "description": "the driver's channel plan id in force",
      "type": "integer"
    },
    "country": {
      "description": "the country the plan was chosen by (a user's hint or the load-time country), null when it was chosen by plan id; unknown:<N> (N the raw row value) when the row spells no two-letter code",
      "type": [
        "string",
        "null"
      ]
    }
  },
  "required": [
    "chplan",
    "country"
  ],
  "type": "object"
}
```
