<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# Capabilities

The `Capabilities` schema of the catalog.

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "properties": {
    "bands": {
      "additionalProperties": {
        "additionalProperties": false,
        "properties": {
          "disabled": {
            "items": {
              "type": "integer"
            },
            "type": "array"
          },
          "flags": {
            "additionalProperties": {
              "items": {
                "type": "string"
              },
              "type": "array"
            },
            "type": "object"
          },
          "freqs": {
            "items": {
              "type": "integer"
            },
            "type": "array"
          },
          "widths": {
            "items": {
              "type": "integer"
            },
            "type": "array"
          }
        },
        "required": [
          "freqs",
          "disabled",
          "widths",
          "flags"
        ],
        "type": "object"
      },
      "description": "per band (2ghz, 5ghz, ...), as this adapter reports it now: the frequencies (MHz) it lists, those it lists as disabled (under the regulatory domain in force), the channel widths (MHz) its HT and VHT capabilities offer, and each frequency's flags (no_ir, radar, no_ht40_minus, ...) where it has any. These, not the catalog, say which channels iface.set_channel takes.",
      "type": "object"
    },
    "ciphers": {
      "items": {
        "type": "string"
      },
      "type": "array"
    },
    "commands": {
      "items": {
        "type": "string"
      },
      "type": "array"
    },
    "ext_features": {
      "description": "the extended features the wiphy advertises (NL80211_ATTR_EXT_FEATURES), as nl80211_ext_feature_index names them without NL80211_EXT_FEATURE_, in index order; a bit the SDK's vendored names lack reads unknown:<N>",
      "items": {
        "type": "string"
      },
      "type": "array"
    },
    "features": {
      "items": {
        "type": "string"
      },
      "type": "array"
    },
    "iftypes": {
      "items": {
        "$ref": "#/components/schemas/IftypeResult"
      },
      "type": "array"
    },
    "phy": {
      "type": "string"
    },
    "software_iftypes": {
      "items": {
        "$ref": "#/components/schemas/IftypeResult"
      },
      "type": "array"
    },
    "wiphy": {
      "type": "integer"
    }
  },
  "required": [
    "wiphy",
    "phy",
    "iftypes",
    "software_iftypes",
    "commands",
    "ciphers",
    "features",
    "ext_features",
    "bands"
  ],
  "type": "object"
}
```
