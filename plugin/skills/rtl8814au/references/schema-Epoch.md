<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# Epoch

what the counters count from: a changed epoch means they restarted

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "description": "what the counters count from: a changed epoch means they restarted",
  "properties": {
    "boot_id": {
      "type": [
        "string",
        "null"
      ]
    },
    "ifindex": {
      "type": "integer"
    },
    "rtw_api": {
      "type": [
        "string",
        "null"
      ]
    },
    "srcversion": {
      "type": [
        "string",
        "null"
      ]
    },
    "usb_devnum": {
      "type": [
        "integer",
        "null"
      ]
    }
  },
  "required": [
    "boot_id",
    "ifindex",
    "srcversion",
    "rtw_api",
    "usb_devnum"
  ],
  "type": "object"
}
```
