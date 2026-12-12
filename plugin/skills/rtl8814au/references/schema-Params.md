<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# Params

The `Params` schema of the catalog.

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "properties": {
    "labeled": {
      "type": "boolean"
    },
    "params": {
      "items": {
        "additionalProperties": false,
        "description": "name and value as the module shows them; when labeled, the manifest's type, perm, live, read_after_load, default and text (absent for a parameter the manifest does not know, with a warning)",
        "properties": {
          "default": {
            "type": [
              "string",
              "null"
            ]
          },
          "live": {
            "type": "boolean"
          },
          "name": {
            "type": "string"
          },
          "perm": {
            "type": "string"
          },
          "read_after_load": {
            "type": "boolean"
          },
          "text": {
            "type": "string"
          },
          "type": {
            "type": "string"
          },
          "value": {
            "type": "string"
          }
        },
        "required": [
          "name",
          "value"
        ],
        "type": "object"
      },
      "type": "array"
    }
  },
  "required": [
    "labeled",
    "params"
  ],
  "type": "object"
}
```
