<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# Element

one information element of ies: its id, the length its header declares (null for a stray last byte), the bytes there (len, hex); len < declared_len when the bytes end first

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "description": "one information element of ies: its id, the length its header declares (null for a stray last byte), the bytes there (len, hex); len < declared_len when the bytes end first",
  "properties": {
    "declared_len": {
      "maximum": 255,
      "minimum": 0,
      "type": [
        "integer",
        "null"
      ]
    },
    "hex": {
      "type": "string"
    },
    "id": {
      "maximum": 255,
      "minimum": 0,
      "type": "integer"
    },
    "len": {
      "minimum": 0,
      "type": "integer"
    }
  },
  "required": [
    "id",
    "declared_len",
    "len",
    "hex"
  ],
  "type": "object"
}
```
