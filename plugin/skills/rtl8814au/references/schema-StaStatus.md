<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# StaStatus

A station as wpa_supplicant reports it (STATUS); null where the daemon reports nothing

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "description": "A station as wpa_supplicant reports it (STATUS); null where the daemon reports nothing",
  "properties": {
    "bssid": {
      "type": [
        "string",
        "null"
      ]
    },
    "freq": {
      "description": "MHz",
      "type": [
        "integer",
        "null"
      ]
    },
    "group_cipher": {
      "type": [
        "string",
        "null"
      ]
    },
    "ifname": {
      "$ref": "#/components/schemas/Ifname"
    },
    "ip_address": {
      "type": [
        "string",
        "null"
      ]
    },
    "key_mgmt": {
      "description": "as the daemon names it: NONE, WPA2-PSK, SAE, ...",
      "type": [
        "string",
        "null"
      ]
    },
    "network_id": {
      "description": "the daemon's id of the network in use",
      "type": [
        "integer",
        "null"
      ]
    },
    "ours": {
      "description": "the network in use is one sta.connect added (its id_str is rtl8814au)",
      "type": "boolean"
    },
    "pairwise_cipher": {
      "type": [
        "string",
        "null"
      ]
    },
    "ssid": {
      "description": "the SSID's bytes as UTF-8 text",
      "type": [
        "string",
        "null"
      ]
    },
    "wpa_state": {
      "description": "wpa_supplicant's state word: DISCONNECTED, INTERFACE_DISABLED, INACTIVE, SCANNING, AUTHENTICATING, ASSOCIATING, ASSOCIATED, 4WAY_HANDSHAKE, GROUP_HANDSHAKE, COMPLETED (connected)",
      "pattern": "^[A-Z0-9_]+$",
      "type": "string"
    }
  },
  "required": [
    "ifname",
    "wpa_state",
    "bssid",
    "ssid",
    "freq",
    "network_id",
    "ours",
    "key_mgmt",
    "pairwise_cipher",
    "group_cipher",
    "ip_address"
  ],
  "type": "object"
}
```
