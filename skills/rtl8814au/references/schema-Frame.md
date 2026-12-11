<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# Frame

One received frame. len = bytes on the interface (radiotap + 802.11, FCS included when rtap.fcs_included); cap_len = bytes stored (cap_len < len: cut on purpose, e.g. payload=false keeps the radiotap header only). rtap is null when the header does not parse, and rtap_error says why; such a frame is still returned. rtap_raw, dot11 (hex) and fcs_len only with payload=true.

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "description": "One received frame. len = bytes on the interface (radiotap + 802.11, FCS included when rtap.fcs_included); cap_len = bytes stored (cap_len < len: cut on purpose, e.g. payload=false keeps the radiotap header only). rtap is null when the header does not parse, and rtap_error says why; such a frame is still returned. rtap_raw, dot11 (hex) and fcs_len only with payload=true.",
  "properties": {
    "cap_len": {
      "minimum": 0,
      "type": "integer"
    },
    "dot11": {
      "type": "string"
    },
    "fcs_len": {
      "enum": [
        0,
        4
      ]
    },
    "len": {
      "minimum": 0,
      "type": "integer"
    },
    "rtap": {
      "anyOf": [
        {
          "$ref": "#/components/schemas/Rtap"
        },
        {
          "type": "null"
        }
      ]
    },
    "rtap_error": {
      "type": "string"
    },
    "rtap_raw": {
      "type": "string"
    },
    "ts_ns": {
      "type": "integer"
    },
    "ts_source": {
      "const": "kernel-rx"
    }
  },
  "required": [
    "ts_ns",
    "ts_source",
    "len",
    "cap_len",
    "rtap"
  ],
  "type": "object"
}
```
