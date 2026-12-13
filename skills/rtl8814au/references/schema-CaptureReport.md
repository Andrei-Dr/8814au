<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# CaptureReport

What the capture did (declared == delivered). kernel_stored = frames that passed the kernel filter and got a place in the ring, kernel_dropped = those that found it full (PACKET_STATISTICS, summed); accounting is exact when kernel_stored == frames_returned + frames_unread held at close, else inexact with the numbers as measured. ended: timeout ends a monitor.sample, duration and max_bytes end a monitor.capture, the rest either. snaplen: radiotap (cut behind the radiotap header), full, or the bytes stored per frame. netdev_rx_dropped_delta = frames the interface itself dropped while the capture ran (its backlog was full), which no capture socket sees: its rx_dropped counter at the end minus at the start, not a count since boot; null when the counter could not be read or went back.

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "description": "What the capture did (declared == delivered). kernel_stored = frames that passed the kernel filter and got a place in the ring, kernel_dropped = those that found it full (PACKET_STATISTICS, summed); accounting is exact when kernel_stored == frames_returned + frames_unread held at close, else inexact with the numbers as measured. ended: timeout ends a monitor.sample, duration and max_bytes end a monitor.capture, the rest either. snaplen: radiotap (cut behind the radiotap header), full, or the bytes stored per frame. netdev_rx_dropped_delta = frames the interface itself dropped while the capture ran (its backlog was full), which no capture socket sees: its rx_dropped counter at the end minus at the start, not a count since boot; null when the counter could not be read or went back.",
  "properties": {
    "accounting": {
      "enum": [
        "exact",
        "inexact"
      ]
    },
    "cut": {
      "minimum": 0,
      "type": "integer"
    },
    "duration_ms": {
      "minimum": 0,
      "type": "integer"
    },
    "ended": {
      "enum": [
        "max_frames",
        "timeout",
        "duration",
        "max_bytes",
        "iface_down",
        "interrupted"
      ]
    },
    "engine": {
      "$ref": "#/components/schemas/CaptureEngine"
    },
    "filter": {
      "type": [
        "string",
        "null"
      ]
    },
    "frames_returned": {
      "minimum": 0,
      "type": "integer"
    },
    "frames_unread": {
      "minimum": 0,
      "type": "integer"
    },
    "kernel_dropped": {
      "minimum": 0,
      "type": "integer"
    },
    "kernel_stored": {
      "minimum": 0,
      "type": "integer"
    },
    "malformed": {
      "minimum": 0,
      "type": "integer"
    },
    "netdev_rx_dropped_delta": {
      "minimum": 0,
      "type": [
        "integer",
        "null"
      ]
    },
    "ring": {
      "additionalProperties": false,
      "properties": {
        "block_bytes": {
          "type": "integer"
        },
        "blocks": {
          "type": "integer"
        },
        "retire_ms": {
          "type": "integer"
        }
      },
      "required": [
        "block_bytes",
        "blocks",
        "retire_ms"
      ],
      "type": "object"
    },
    "ring_freezes": {
      "minimum": 0,
      "type": "integer"
    },
    "snaplen": {
      "anyOf": [
        {
          "enum": [
            "radiotap",
            "full"
          ]
        },
        {
          "minimum": 1,
          "type": "integer"
        }
      ]
    }
  },
  "required": [
    "ended",
    "duration_ms",
    "frames_returned",
    "frames_unread",
    "kernel_stored",
    "kernel_dropped",
    "ring_freezes",
    "cut",
    "malformed",
    "accounting",
    "filter",
    "snaplen",
    "ring",
    "engine",
    "netdev_rx_dropped_delta"
  ],
  "type": "object"
}
```
