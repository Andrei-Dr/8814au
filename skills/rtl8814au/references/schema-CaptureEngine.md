<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# CaptureEngine

Which capture code is installed and which ran: c_extension present, absent, or present-but-disabled (RTL8814AU_FORCE_PY=1); parser, harvest and writer say c or python. The pure-Python path gives the same results; only the cost differs.

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "description": "Which capture code is installed and which ran: c_extension present, absent, or present-but-disabled (RTL8814AU_FORCE_PY=1); parser, harvest and writer say c or python. The pure-Python path gives the same results; only the cost differs.",
  "properties": {
    "c_extension": {
      "enum": [
        "present",
        "absent",
        "present-but-disabled"
      ]
    },
    "c_extension_version": {
      "type": [
        "string",
        "null"
      ]
    },
    "harvest": {
      "enum": [
        "c",
        "python"
      ]
    },
    "parser": {
      "enum": [
        "c",
        "python"
      ]
    },
    "writer": {
      "enum": [
        "c",
        "python"
      ]
    }
  },
  "required": [
    "c_extension",
    "c_extension_version",
    "parser",
    "harvest",
    "writer"
  ],
  "type": "object"
}
```
