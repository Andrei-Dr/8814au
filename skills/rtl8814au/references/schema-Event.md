<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# Event

The `Event` schema of the catalog.

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "properties": {
    "absent": {
      "description": "The sorted names of the data fields of this kind the kernel did not send, and, as old.<field>, of the old fields the watch did not know; a flag is never absent (absent reads false).",
      "items": {
        "type": "string"
      },
      "type": "array"
    },
    "cmd": {
      "description": "The uAPI command of the message (NL80211_CMD_CONNECT, ...; RTM_NEWLINK for link; NL80211_CMD_GET_INTERFACE for channel, the dump the poll read).",
      "type": "string"
    },
    "data": {
      "$ref": "#/components/schemas/EventData"
    },
    "emitted_by": {
      "description": "driver when the loaded module calls a cfg80211 sender of this kind (api/nl80211.json), kernel when it calls none (the interface, link and regulatory kinds have no such sender), sdk_poll for channel: no message was sent, the SDK observed the change by polling",
      "enum": [
        "driver",
        "kernel",
        "sdk_poll"
      ]
    },
    "ifindex": {
      "description": "The interface index the message carried, null when it carried none.",
      "type": [
        "integer",
        "null"
      ]
    },
    "ifname": {
      "description": "The name of that interface in the adapter's interface set (read when the watch opened, and kept by the interface events since), null when the ifindex was not in it.",
      "type": [
        "string",
        "null"
      ]
    },
    "kind": {
      "$ref": "#/components/schemas/EventKind"
    },
    "old": {
      "anyOf": [
        {
          "$ref": "#/components/schemas/EventOld"
        },
        {
          "type": "null"
        }
      ],
      "description": "What the event changed, as it was before: the channel (ch_switch, ch_switch_started), the interface type (iface_type), the link state (link), the alpha2 (reg_change), the BSS the station was linked to (roam), the channel the poll had seen last (channel); null for every other kind."
    },
    "t_ms": {
      "description": "Milliseconds from the opening of the subscription to reading this message (for channel: to the poll that observed it).",
      "minimum": 0,
      "type": "integer"
    },
    "wiphy": {
      "description": "The wiphy the message carried, null when it carried none (the station, channel-switch and link messages send only an ifindex; a regulatory change of the kernel's own domain names no wiphy).",
      "type": [
        "integer",
        "null"
      ]
    }
  },
  "required": [
    "kind",
    "t_ms",
    "wiphy",
    "ifindex",
    "ifname",
    "cmd",
    "emitted_by",
    "data",
    "old",
    "absent"
  ],
  "type": "object"
}
```
