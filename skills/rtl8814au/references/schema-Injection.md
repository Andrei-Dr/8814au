<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# Injection

What one monitor.inject call put on the air. sent counts the frames the kernel accepted; a frame the driver drops after accepting it (a rate it cannot send on the band, width or chain count in force) shows in the interface's netdev statistics (/sys/class/net/IF/statistics/tx_dropped), not in sent. A frame the kernel itself refused (a transmit pool that stayed full through the transport's own waits, or any other send error) is counted in errors and the loop went on to the next frame. Injection uses the regulatory domain in force. An injected ACK or other control frame goes out behind the same channel access as every other frame, so it is NOT sent at SIFS (fine for a tool that runs its own exchange, useless as an acknowledgment to a live AP).

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "description": "What one monitor.inject call put on the air. sent counts the frames the kernel accepted; a frame the driver drops after accepting it (a rate it cannot send on the band, width or chain count in force) shows in the interface's netdev statistics (/sys/class/net/IF/statistics/tx_dropped), not in sent. A frame the kernel itself refused (a transmit pool that stayed full through the transport's own waits, or any other send error) is counted in errors and the loop went on to the next frame. Injection uses the regulatory domain in force. An injected ACK or other control frame goes out behind the same channel access as every other frame, so it is NOT sent at SIFS (fine for a tool that runs its own exchange, useless as an acknowledgment to a live AP).",
  "properties": {
    "backpressure_waits": {
      "description": "waits of 10 ms the loop spent on a full transmit pool across the whole call",
      "minimum": 0,
      "type": "integer"
    },
    "bytes": {
      "description": "the 802.11 payload of the accepted frames, the radiotap header not counted",
      "minimum": 0,
      "type": "integer"
    },
    "elapsed_ns": {
      "description": "nanoseconds from the first send to the last",
      "minimum": 0,
      "type": "integer"
    },
    "errors": {
      "description": "frames the kernel refused, each of them not sent",
      "minimum": 0,
      "type": "integer"
    },
    "first_errno": {
      "anyOf": [
        {
          "type": "integer"
        },
        {
          "type": "null"
        }
      ],
      "description": "the errno of the first refused frame (105 is ENOBUFS, the driver's transmit pool full), null when errors is 0"
    },
    "pps": {
      "anyOf": [
        {
          "type": "number"
        },
        {
          "type": "null"
        }
      ],
      "description": "frames per second over elapsed_ns"
    },
    "sent": {
      "description": "frames the kernel accepted",
      "minimum": 0,
      "type": "integer"
    },
    "stopped_at_deadline": {
      "description": "the call's timeout_ms stopped the loop; the rest of the plan was not sent",
      "type": "boolean"
    }
  },
  "required": [
    "sent",
    "errors",
    "first_errno",
    "backpressure_waits",
    "bytes",
    "elapsed_ns",
    "stopped_at_deadline",
    "pps"
  ],
  "type": "object"
}
```
