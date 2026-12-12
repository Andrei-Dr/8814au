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
      "description": "The nl80211 multicast groups the watch joined (mlme)",
      "items": {
        "type": "string"
      },
      "type": "array"
    },
    "lost": {
      "description": "the kernel's socket buffer overran at least once: events were lost and this list is incomplete",
      "type": "boolean"
    },
    "overruns": {
      "description": "How many times the kernel's socket buffer overran while watching (each loses an unknown number of events).",
      "minimum": 0,
      "type": "integer"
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
    "groups"
  ],
  "type": "object"
}
```
