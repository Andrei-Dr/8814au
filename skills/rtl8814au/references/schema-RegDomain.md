<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# RegDomain

The `RegDomain` schema of the catalog.

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "properties": {
    "alpha2": {
      "description": "the country, 00 for the world domain, 99 for a domain a driver built, 98 for an intersection",
      "type": "string"
    },
    "dfs_region": {
      "$ref": "#/components/schemas/DfsRegionResult"
    },
    "rules": {
      "items": {
        "$ref": "#/components/schemas/RegRule"
      },
      "type": "array"
    }
  },
  "required": [
    "alpha2",
    "dfs_region",
    "rules"
  ],
  "type": "object"
}
```
