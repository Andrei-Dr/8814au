<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# RegAdapter

The `RegAdapter` schema of the catalog.

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "properties": {
    "channels": {
      "items": {
        "$ref": "#/components/schemas/RegChannel"
      },
      "type": "array"
    },
    "phy": {
      "type": [
        "string",
        "null"
      ]
    },
    "plan": {
      "anyOf": [
        {
          "$ref": "#/components/schemas/RegPlan"
        },
        {
          "type": "null"
        }
      ],
      "description": "the driver's channel plan in force, from its ethtool -S rows reg_chplan and reg_country (the names x-regplan gives); null, with a warning that says why, when this SDK's manifest lacks those facts, no interface of the adapter answers ethtool -S, or the module has no such rows (it keeps the plan of its load-time parameters)"
    },
    "regdomain": {
      "anyOf": [
        {
          "$ref": "#/components/schemas/RegDomain"
        },
        {
          "type": "null"
        }
      ],
      "description": "the domain the wiphy holds of its own (the kernel keeps the custom domain a driver registers), null when it has none"
    },
    "self_managed": {
      "type": "boolean"
    },
    "wiphy": {
      "type": "integer"
    }
  },
  "required": [
    "wiphy",
    "phy",
    "regdomain",
    "self_managed",
    "channels",
    "plan"
  ],
  "type": "object"
}
```
