<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# FrameSent

One frame iface.send_frame handed to cfg80211, and what the kernel answered about it: the cookie and the TX status event of that cookie.

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "description": "One frame iface.send_frame handed to cfg80211, and what the kernel answered about it: the cookie and the TX status event of that cookie.",
  "properties": {
    "acked": {
      "description": "the ACK flag of the TX status event of this cookie (docs/limitations.md says what it means on this driver), null when no status was requested",
      "type": [
        "boolean",
        "null"
      ]
    },
    "cookie": {
      "description": "the cookie the kernel's reply names for the frame (drawn by cfg80211, or by the driver on older kernels), null when no status was requested",
      "minimum": 0,
      "type": [
        "integer",
        "null"
      ]
    },
    "freq_mhz": {
      "description": "the frequency the frame was sent on, null when none was asked for (the driver's current channel)",
      "type": [
        "integer",
        "null"
      ]
    },
    "ifname": {
      "type": "string"
    },
    "len": {
      "description": "the frame's length in octets, as sent",
      "minimum": 0,
      "type": "integer"
    },
    "off_channel": {
      "description": "the op asked cfg80211 for off-channel transmit (OFFCHANNEL_TX_OK)",
      "type": "boolean"
    },
    "status_requested": {
      "description": "false with dont_wait_for_ack: no cookie and no status were asked for",
      "type": "boolean"
    },
    "wait_ms": {
      "description": "the wait on the channel asked for (DURATION), null when none was",
      "type": [
        "integer",
        "null"
      ]
    }
  },
  "required": [
    "ifname",
    "len",
    "freq_mhz",
    "off_channel",
    "wait_ms",
    "status_requested",
    "cookie",
    "acked"
  ],
  "type": "object"
}
```
