<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# EventOld

The old value of what an event changed, per kind, from the snapshot the watch read after it joined its groups and each event since: a field the watch did not know is null and named in the event's absent as old.<field>, and a field of another kind is not present at all.

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "description": "The old value of what an event changed, per kind, from the snapshot the watch read after it joined its groups and each event since: a field the watch did not know is null and named in the event's absent as old.<field>, and a field of another kind is not present at all.",
  "properties": {
    "alpha2": {
      "description": "the alpha2 before the change: the adapter's own domain's when the event names this wiphy, else the kernel's; null after a change that carried none (reg_change)",
      "type": [
        "string",
        "null"
      ]
    },
    "bssid": {
      "description": "the BSS the station was linked to before the roam: the one it was linked to when the watch opened, or the one a successful connect or the roam before named since; null when it was linked to none (a disconnect or a failed connect since) (roam)",
      "type": [
        "string",
        "null"
      ]
    },
    "center_freq1": {
      "description": "MHz, the first center frequency before the switch (ch_switch, ch_switch_started, channel)",
      "type": [
        "integer",
        "null"
      ]
    },
    "center_freq2": {
      "description": "MHz, the second center frequency before the switch (ch_switch, ch_switch_started, channel)",
      "type": [
        "integer",
        "null"
      ]
    },
    "freq": {
      "description": "MHz of the channel before the switch (ch_switch, ch_switch_started, channel)",
      "type": [
        "integer",
        "null"
      ]
    },
    "iftype": {
      "anyOf": [
        {
          "$ref": "#/components/schemas/IftypeResult"
        },
        {
          "type": "null"
        }
      ],
      "description": "the interface's type before the change (iface_type)"
    },
    "up": {
      "description": "whether the link was up before; null for the first link message of an interface added while the watch ran (link)",
      "type": [
        "boolean",
        "null"
      ]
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
      ],
      "description": "the channel width before the switch, as iface.info writes a width (ch_switch, ch_switch_started, channel)"
    }
  },
  "type": "object"
}
```
