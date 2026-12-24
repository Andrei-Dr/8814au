<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# ApClient

One associated client as hostapd lists it (STA-FIRST, STA-NEXT); null where the daemon reports nothing

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "description": "One associated client as hostapd lists it (STA-FIRST, STA-NEXT); null where the daemon reports nothing",
  "properties": {
    "aid": {
      "type": [
        "integer",
        "null"
      ]
    },
    "connected_s": {
      "type": [
        "integer",
        "null"
      ]
    },
    "flags": {
      "description": "hostapd's station flags, as it names them: AUTH, ASSOC, AUTHORIZED, WMM, HT, VHT, MFP, ...",
      "items": {
        "type": "string"
      },
      "type": "array"
    },
    "inactive_ms": {
      "type": [
        "integer",
        "null"
      ]
    },
    "mac": {
      "type": "string"
    },
    "signal_dbm": {
      "description": "dBm, from the driver's station dump; null where hostapd reports none, as for a client none of whose frames the driver measured yet",
      "type": [
        "integer",
        "null"
      ]
    }
  },
  "required": [
    "mac",
    "flags",
    "aid",
    "signal_dbm",
    "inactive_ms",
    "connected_s"
  ],
  "type": "object"
}
```
