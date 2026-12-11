<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# ScanRun

The `ScanRun` schema of the catalog.

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "properties": {
    "bsses": {
      "items": {
        "$ref": "#/components/schemas/Bss"
      },
      "type": "array"
    },
    "elapsed_ms": {
      "description": "Milliseconds from the trigger to the end of the dump; an entry seen within it (one kernel tick of slack) is fresh.",
      "minimum": 0,
      "type": "integer"
    },
    "ifname": {
      "type": "string"
    },
    "passive": {
      "description": "true when no SSID was probed for (a passive scan)",
      "type": "boolean"
    }
  },
  "required": [
    "ifname",
    "passive",
    "elapsed_ms",
    "bsses"
  ],
  "type": "object"
}
```
