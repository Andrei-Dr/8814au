<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# StationLink

The `StationLink` schema of the catalog.

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "properties": {
    "beacon_interval_tu": {
      "description": "the linked BSS's beacon interval in TU; null when not connected or not reported",
      "type": [
        "integer",
        "null"
      ]
    },
    "bssid": {
      "anyOf": [
        {
          "$ref": "#/components/schemas/Bssid"
        },
        {
          "type": "null"
        }
      ],
      "description": "the linked BSS; null when not connected"
    },
    "connected": {
      "description": "a GET_SCAN entry of this interface carries a status: the interface is authenticated with, associated with or joined to that BSS",
      "type": "boolean"
    },
    "freq_mhz": {
      "description": "the linked BSS's frequency; null when not connected",
      "type": [
        "integer",
        "null"
      ]
    },
    "ifname": {
      "type": "string"
    },
    "ssid": {
      "description": "the linked entry's SSID element as UTF-8 text, empty for a hidden SSID; null when not connected, when the entry has no SSID element or when it is not UTF-8",
      "type": [
        "string",
        "null"
      ]
    },
    "station": {
      "anyOf": [
        {
          "$ref": "#/components/schemas/Station"
        },
        {
          "type": "null"
        }
      ],
      "description": "the AP's station entry (GET_STATION of the BSSID); null when not connected or when the entry is gone by the second read"
    },
    "status": {
      "anyOf": [
        {
          "$ref": "#/components/schemas/BssStatusResult"
        },
        {
          "type": "null"
        }
      ],
      "description": "the linked entry's status; null when not connected"
    }
  },
  "required": [
    "ifname",
    "connected",
    "status",
    "bssid",
    "ssid",
    "freq_mhz",
    "beacon_interval_tu",
    "station"
  ],
  "type": "object"
}
```
