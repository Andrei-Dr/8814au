<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# Rtap

The radiotap fields of api/radiotap.json, parsed. A field the header did not carry is null, never 0. band and modulation come from the CHANNEL flags; rate_kbps only for CCK and OFDM rates; mcs and vht with bw (MHz) and sgi null when the header does not say.

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "description": "The radiotap fields of api/radiotap.json, parsed. A field the header did not carry is null, never 0. band and modulation come from the CHANNEL flags; rate_kbps only for CCK and OFDM rates; mcs and vht with bw (MHz) and sgi null when the header does not say.",
  "properties": {
    "ampdu_ref": {
      "type": [
        "integer",
        "null"
      ]
    },
    "antenna": {
      "type": [
        "integer",
        "null"
      ]
    },
    "band": {
      "enum": [
        "2ghz",
        "5ghz",
        "6ghz",
        null
      ]
    },
    "chains": {
      "anyOf": [
        {
          "type": "null"
        },
        {
          "items": {
            "additionalProperties": false,
            "properties": {"antenna": {"type": "integer"}, "signal_dbm": {"type": "integer"}},
            "required": ["antenna", "signal_dbm"],
            "type": "object"
          },
          "type": "array"
        }
      ]
    },
    "fcs_included": {
      "type": [
        "boolean",
        "null"
      ]
    },
    "fcs_ok": {
      "type": [
        "boolean",
        "null"
      ]
    },
    "flags": {
      "type": [
        "integer",
        "null"
      ]
    },
    "frag": {
      "type": [
        "boolean",
        "null"
      ]
    },
    "freq": {
      "type": [
        "integer",
        "null"
      ]
    },
    "it_len": {
      "minimum": 8,
      "type": "integer"
    },
    "mcs": {
      "anyOf": [
        {
          "type": "null"
        },
        {
          "additionalProperties": false,
          "properties": {
            "bw": {"enum": [20, 40, null]},
            "index": {"type": "integer"},
            "sgi": {"type": ["boolean", "null"]}
          },
          "required": [
            "index",
            "bw",
            "sgi"
          ],
          "type": "object"
        }
      ]
    },
    "modulation": {
      "enum": [
        "cck",
        "ofdm",
        "dyn",
        null
      ]
    },
    "rate_kbps": {
      "type": [
        "integer",
        "null"
      ]
    },
    "rx_flags": {
      "type": [
        "integer",
        "null"
      ]
    },
    "signal_dbm": {
      "type": [
        "integer",
        "null"
      ]
    },
    "vht": {
      "anyOf": [
        {
          "type": "null"
        },
        {
          "additionalProperties": false,
          "properties": {
            "bw": {"enum": [20, 40, 80, 160, null]},
            "mcs": {"type": "integer"},
            "nss": {"type": "integer"},
            "sgi": {"type": ["boolean", "null"]}
          },
          "required": [
            "mcs",
            "nss",
            "bw",
            "sgi"
          ],
          "type": "object"
        }
      ]
    },
    "wep": {
      "type": [
        "boolean",
        "null"
      ]
    }
  },
  "required": [
    "it_len",
    "flags",
    "fcs_included",
    "fcs_ok",
    "wep",
    "frag",
    "freq",
    "band",
    "modulation",
    "rate_kbps",
    "mcs",
    "vht",
    "signal_dbm",
    "antenna",
    "chains",
    "ampdu_ref",
    "rx_flags"
  ],
  "type": "object"
}
```
