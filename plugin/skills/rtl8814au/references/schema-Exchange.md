<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# Exchange

What one monitor.exchange call sent and heard. The frames heard are stamped by the kernel's clock for the instant it took them; the sends are stamped by the transport for the instant the kernel took each frame's bytes, waits included. These are two clocks, not corrected for drift between them: delta_ns is the honest as-measured difference from the send the pacing plan places the frame at (send k begins interval_ms*k after the first, the loop's own rule), sound for a self-echo or an exchange of tens of milliseconds, not a sub-microsecond claim about the air. The window opens at the first send and closes window_ms after the last one, on the real send stamps; stopped_at_deadline says the call's timeout_ms closed it first. A frame received inside the window whose bytes are one of the frames that was sent (the FCS the hardware appends not counted) is the interface hearing itself: counted in self_rx, never an answer. Whether a radio hears its own transmission at all is a property of the radio; it is reported, never assumed. An injected frame goes out behind the same channel access as every other frame, so nothing here is timed at SIFS.

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "description": "What one monitor.exchange call sent and heard. The frames heard are stamped by the kernel's clock for the instant it took them; the sends are stamped by the transport for the instant the kernel took each frame's bytes, waits included. These are two clocks, not corrected for drift between them: delta_ns is the honest as-measured difference from the send the pacing plan places the frame at (send k begins interval_ms*k after the first, the loop's own rule), sound for a self-echo or an exchange of tens of milliseconds, not a sub-microsecond claim about the air. The window opens at the first send and closes window_ms after the last one, on the real send stamps; stopped_at_deadline says the call's timeout_ms closed it first. A frame received inside the window whose bytes are one of the frames that was sent (the FCS the hardware appends not counted) is the interface hearing itself: counted in self_rx, never an answer. Whether a radio hears its own transmission at all is a property of the radio; it is reported, never assumed. An injected frame goes out behind the same channel access as every other frame, so nothing here is timed at SIFS.",
  "properties": {
    "answers": {
      "description": "the frames received inside the window that the match rule took, in receive order, at most max_answers of them",
      "items": {
        "$ref": "#/components/schemas/Answer"
      },
      "type": "array"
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
    "self_rx": {
      "$ref": "#/components/schemas/SelfRx"
    },
    "sent": {
      "description": "frames the kernel accepted",
      "minimum": 0,
      "type": "integer"
    },
    "stopped_at_deadline": {
      "description": "the call's timeout_ms closed the window before window_ms after the last send had come",
      "type": "boolean"
    },
    "window_ms": {
      "description": "the window the call was asked to listen",
      "minimum": 1,
      "type": "integer"
    }
  },
  "required": [
    "sent",
    "errors",
    "first_errno",
    "answers",
    "self_rx",
    "window_ms",
    "stopped_at_deadline"
  ],
  "type": "object"
}
```
