<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# ApStatus

An access point as hostapd reports it (STATUS, its first BSS) with its associated clients; null where the daemon reports nothing

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "description": "An access point as hostapd reports it (STATUS, its first BSS) with its associated clients; null where the daemon reports nothing",
  "properties": {
    "bssid": {
      "type": [
        "string",
        "null"
      ]
    },
    "channel": {
      "type": [
        "integer",
        "null"
      ]
    },
    "clients": {
      "items": {
        "$ref": "#/components/schemas/ApClient"
      },
      "type": "array"
    },
    "freq": {
      "description": "MHz",
      "type": [
        "integer",
        "null"
      ]
    },
    "ifname": {
      "$ref": "#/components/schemas/Ifname"
    },
    "ssid": {
      "description": "the SSID's bytes as UTF-8 text",
      "type": [
        "string",
        "null"
      ]
    },
    "state": {
      "description": "hostapd's interface state: ENABLED (running), DISABLED, COUNTRY_UPDATE, ACS, HT_SCAN, DFS, UNINITIALIZED, ...",
      "pattern": "^[A-Z0-9_]+$",
      "type": "string"
    }
  },
  "required": [
    "ifname",
    "state",
    "ssid",
    "bssid",
    "freq",
    "channel",
    "clients"
  ],
  "type": "object"
}
```
