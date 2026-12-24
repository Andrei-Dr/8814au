<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# BitrateBand

The `BitrateBand` schema of the catalog.

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "properties": {
    "gi": {
      "description": "the guard interval: default (rate adaptation picks), lgi (long only, for every peer of the band, also one the rates leave its own), sgi (short forced; this driver refuses it)",
      "enum": [
        "default",
        "lgi",
        "sgi"
      ]
    },
    "ht_mcs": {
      "description": "HT MCS indexes; [] leaves none",
      "items": {
        "maximum": 76,
        "minimum": 0,
        "type": "integer",
        "x-policy": "the 77 MCS bits of the HT mask nl80211 carries; the band's own MCS are checked at call time"
      },
      "type": "array"
    },
    "legacy": {
      "description": "legacy rates, Mbps (1, 2, 5.5, 11, 6 ... 54 as the band lists them); [] leaves none",
      "items": {
        "maximum": 63.5,
        "minimum": 0.5,
        "type": "number",
        "x-policy": "what a legacy rate byte carries (7 bits of 500 kbps); the band's own rates are checked at call time"
      },
      "type": "array"
    },
    "vht_mcs": {
      "description": "VHT MCS per stream: item n lists the MCS of n+1 streams (at most 8 streams); a stream not listed gets none",
      "items": {
        "items": {
          "maximum": 9,
          "minimum": 0,
          "type": "integer",
          "x-policy": "the 10 MCS bits per stream of struct nl80211_txrate_vht; the band's own map is checked at call time"
        },
        "type": "array"
      },
      "type": "array"
    }
  },
  "type": "object"
}
```
