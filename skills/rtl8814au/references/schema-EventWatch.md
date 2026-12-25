<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# EventWatch

The `EventWatch` schema of the catalog.

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "properties": {
    "channel_polls": {
      "description": "How many interface dumps the channel poll read (one each channel_poll_ms and one when the window ends; none when channel was not asked for).",
      "minimum": 0,
      "type": "integer"
    },
    "elapsed_ms": {
      "description": "Milliseconds from the opening of the subscription to the end of the watch.",
      "minimum": 0,
      "type": "integer"
    },
    "ended": {
      "description": "duration: the window passed; max_events: max_events were delivered first",
      "enum": [
        "duration",
        "max_events"
      ]
    },
    "events": {
      "description": "The events of this adapter the watch read, in the order they arrived.",
      "items": {
        "$ref": "#/components/schemas/Event"
      },
      "type": "array"
    },
    "groups": {
      "description": "The nl80211 multicast groups the watch joined, sorted: those the asked kinds need (mlme, config, regulatory), plus, when its kinds include one whose messages send only an ifindex, the config group too, whether or not an interface kind was asked for (the interface set is what those messages are recognized by); a watch of channel joins the config group too",
      "items": {
        "type": "string"
      },
      "type": "array"
    },
    "lost": {
      "description": "a socket buffer of the watch overran at least once: events were lost and this list is incomplete",
      "type": "boolean"
    },
    "overruns": {
      "description": "How many times a socket buffer of the watch overran, the nl80211 socket's and the rtnetlink socket's counted together (each loses an unknown number of events).",
      "minimum": 0,
      "type": "integer"
    },
    "rtnetlink": {
      "description": "The rtnetlink multicast groups the watch joined, on a socket of its own: RTMGRP_LINK when link was asked for, else none",
      "items": {
        "type": "string"
      },
      "type": "array"
    },
    "wiphy": {
      "description": "The watched adapter.",
      "type": "integer"
    }
  },
  "required": [
    "wiphy",
    "events",
    "ended",
    "elapsed_ms",
    "lost",
    "overruns",
    "groups",
    "rtnetlink",
    "channel_polls"
  ],
  "type": "object"
}
```
