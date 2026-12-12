<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# TxPower

The `TxPower` schema of the catalog.

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "properties": {
    "channel_max_mbm": {
      "description": "the maximum TX power the kernel's regulatory rules allow on the channel the interface is on, mBm (reg.get shows every channel's max_tx_power_mbm); always present, null when the interface is on no channel or the kernel reports no maximum for it. It is read before the request is sent; a request above it is sent with a warning.",
      "type": [
        "integer",
        "null"
      ]
    },
    "ifname": {
      "type": "string"
    },
    "interfaces": {
      "description": "the interfaces the request applies to",
      "items": {
        "type": "string"
      },
      "type": "array"
    },
    "mbm": {
      "description": "the power asked for (null for automatic)",
      "type": [
        "integer",
        "null"
      ]
    },
    "mode": {
      "$ref": "#/components/schemas/TxPowerModeResult"
    },
    "scope": {
      "description": "adapter: the wiphy has no per-interface TX power (no NL80211_FEATURE_VIF_TXPOWER), so the request applies to every interface of the adapter",
      "enum": [
        "adapter",
        "interface"
      ]
    },
    "tx_power_mbm": {
      "description": "the power in force read back after the request (GET_INTERFACE); null when the driver reports none (the chip is not up, or no base power is known)",
      "type": [
        "integer",
        "null"
      ]
    }
  },
  "required": [
    "ifname",
    "mode",
    "mbm",
    "scope",
    "interfaces",
    "tx_power_mbm",
    "channel_max_mbm"
  ],
  "type": "object"
}
```
