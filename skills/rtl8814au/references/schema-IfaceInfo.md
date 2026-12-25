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
      "description": "whether power save can run on the interface, from the driver (its ethtool -S row power_save): true when the build has power save (LPS), the module was loaded with it (rtw_power_mgnt other than 0), it is asked for and the interface is a station; the radio then sleeps while it is linked to an AP and idle. false otherwise, and always in the default build, which cannot sleep. null for the monitor vif, which has none, and from a module without the row (built before it): the state is then unknown, and power_save_requested is not it",
      "type": [
        "boolean",
        "null"
      ]
    },
    "power_save_requested": {
      "description": "the power save state cfg80211 keeps for the interface (GET_POWER_SAVE, what iw get power_save shows): the last request it accepted, which iface.set_power_save sets, not what the radio does (power_save says that); null for the monitor vif, which has none, and when the kernel reports none",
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
