<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# CaptureFile

The file monitor.capture wrote. frames_written == capture.frames_returned; bytes_written is the file size, headers included.

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "description": "The file monitor.capture wrote. frames_written == capture.frames_returned; bytes_written is the file size, headers included.",
  "properties": {
    "bytes_written": {
      "minimum": 0,
      "type": "integer"
    },
    "capture": {
      "$ref": "#/components/schemas/CaptureReport"
    },
    "format": {
      "enum": [
        "pcapng",
        "pcap"
      ]
    },
    "frames_written": {
      "minimum": 0,
      "type": "integer"
    },
    "path": {
      "type": "string"
    }
  },
  "required": [
    "path",
    "format",
    "frames_written",
    "bytes_written",
    "capture"
  ],
  "type": "object"
}
```
