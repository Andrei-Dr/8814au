<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# IfaceDeleted

The `IfaceDeleted` schema of the catalog.

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "properties": {
    "deleted": {
      "type": "boolean"
    },
    "ifname": {
      "type": "string"
    }
  },
  "required": [
    "ifname",
    "deleted"
  ],
  "type": "object"
}
```
