<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# ParamSet

The `ParamSet` schema of the catalog.

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "properties": {
    "name": {
      "type": "string"
    },
    "requested": {
      "description": "the text written (or, with nothing to write, the value asked for)",
      "type": "string"
    },
    "value": {
      "description": "the value read back from the module after the write, as params.read shows it; null when the read-back failed (a warning says why)",
      "type": [
        "string",
        "null"
      ]
    }
  },
  "required": [
    "name",
    "value",
    "requested"
  ],
  "type": "object"
}
```
