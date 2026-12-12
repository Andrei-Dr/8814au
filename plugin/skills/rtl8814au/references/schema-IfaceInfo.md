<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# IfaceInfo

The `IfaceInfo` schema of the catalog.

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "properties": {
    "center_freq1": {
      "type": [
        "integer",
        "null"
      ]
    },
    "channel_max_mbm": {
      "description": "the maximum TX power the kernel's regulatory rules allow on the channel the interface is on, mBm (reg.get shows every channel's max_tx_power_mbm); always present, null when the interface is on no channel or the kernel reports no maximum for it. A request above it is sent and bounded by the driver (iface.set_txpower warns).",
      "type": [
        "integer",
        "null"
      ]
    },
    "freq": {
      "type": [
        "integer",
        "null"
      ]
    },
    "ifindex": {
      "type": "integer"
    },
    "ifname": {
      "type": "string"
    },
    "iftype": {
      "$ref": "#/components/schemas/IftypeResult"
    },
    "mac": {
      "type": [
        "string",
        "null"
      ]
    },
    "power_save": {
      "description": "the power save state cfg80211 keeps for the interface (GET_POWER_SAVE), which this driver applies while it is a station linked to an AP; null for the monitor vif, which has none, and when the kernel reports none",
      "type": [
        "boolean",
        "null"
      ]
    },
    "tx_power_mbm": {
      "description": "the TX power in force, mBm per transmit path: as the driver reports it now (GET_INTERFACE); null when it reports none (the chip is not up, or no base power is known). iface.set_txpower sets it.",
      "type": [
        "integer",
        "null"
      ]
    },
    "up": {
      "type": "boolean"
    },
    "width": {
      "anyOf": [
        {
          "type": "integer"
        },
        {
          "$ref": "#/components/schemas/ChanWidthResult"
        },
        {
          "type": "null"
        }
      ]
    },
    "wiphy": {
      "type": "integer"
    }
  },
  "required": [
    "ifname",
    "ifindex",
    "wiphy",
    "iftype",
    "channel_max_mbm",
    "up"
  ],
  "type": "object"
}
```
