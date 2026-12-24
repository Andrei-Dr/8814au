<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# Injection

What one monitor.inject call put on the air. sent counts the frames the kernel accepted, and a frame the driver drops after accepting it (a rate it cannot send on the band, width or chain count in force, a channel-plan or stopped-interface drop) is in sent too: acceptance is all the kernel answers about a frame, and what the driver did with an accepted frame afterwards shows only in the interface's netdev statistics (/sys/class/net/IF/statistics/tx_dropped). A frame the kernel itself refused (a transmit pool that stayed full through the transport's own waits, or any other send error) is counted in errors and the loop went on to the next frame. Injection uses the regulatory domain in force. An injected ACK or other control frame goes out behind the same channel access as every other frame, so it is NOT sent at SIFS (fine for a tool that runs its own exchange, useless as an acknowledgment to a live AP). path names which transmit path the call used and qdisc_bypass whether the sending socket bypassed the qdisc.

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "description": "What one monitor.inject call put on the air. sent counts the frames the kernel accepted, and a frame the driver drops after accepting it (a rate it cannot send on the band, width or chain count in force, a channel-plan or stopped-interface drop) is in sent too: acceptance is all the kernel answers about a frame, and what the driver did with an accepted frame afterwards shows only in the interface's netdev statistics (/sys/class/net/IF/statistics/tx_dropped). A frame the kernel itself refused (a transmit pool that stayed full through the transport's own waits, or any other send error) is counted in errors and the loop went on to the next frame. Injection uses the regulatory domain in force. An injected ACK or other control frame goes out behind the same channel access as every other frame, so it is NOT sent at SIFS (fine for a tool that runs its own exchange, useless as an acknowledgment to a live AP). path names which transmit path the call used and qdisc_bypass whether the sending socket bypassed the qdisc.",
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
    "path": {
      "description": "how the frames went out: 'ring' is the kernel's mapped TPACKET_V2 transmit ring (PACKET_TX_RING), which the SDK uses for an unpaced plan of 64 or more frames (count times the frames of the plan): one send() hands over a whole filled batch instead of one per frame; 'send' is the per-frame path, used for smaller plans, whenever interval_ms is not 0, and where the kernel has no transmit ring",
      "enum": [
        "ring",
        "send"
      ]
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
    "qdisc_bypass": {
      "description": "whether the sending socket got the kernel's PACKET_QDISC_BYPASS: true means the frames were handed to the driver without the qdisc queueing them (and are not seen by other packet sockets), false means they passed the qdisc as any other socket's do",
      "type": "boolean"
    },
    "sent": {
      "description": "frames the kernel accepted",
      "minimum": 0,
      "type": "integer"
    },
    "stopped_at_deadline": {
      "description": "the call's timeout_ms stopped the loop; the rest of the plan was not sent",
      "type": "boolean"
    },
    "tx_times_ns": {
      "description": "only with tx.timestamp: the software transmit stamp of each accepted frame that got one, in send order, CLOCK_REALTIME nanoseconds (SO_TIMESTAMPING, SCM_TSTAMP_SND). It is the moment the driver submitted the USB transfer that carries the frame (frames that share a transfer share it), not the time it went on the air: no retry count and no completion status come with it, and a frame the driver dropped before the submit has none (fewer stamps than sent, and a warning says how many)",
      "items": {
        "minimum": 0,
        "type": "integer"
      },
      "type": "array"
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
    "pps",
    "path",
    "qdisc_bypass"
  ],
  "type": "object"
}
```
