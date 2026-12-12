<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# BssStatusResult

BssStatus as a result reports it: a value the vendored uAPI names do not have reads unknown:<the kernel's number>, with a warning

Parent skill: rtl8814au

```json
{
  "anyOf": [
    {
      "$ref": "#/components/schemas/BssStatus"
    },
    {
      "pattern": "^unknown:[0-9]+$",
      "type": "string"
    }
  ],
  "description": "BssStatus as a result reports it: a value the vendored uAPI names do not have reads unknown:<the kernel's number>, with a warning"
}
```
