<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# MonitorProfile

The `MonitorProfile` schema of the catalog.

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "properties": {
    "active": {
      "$ref": "#/components/schemas/FcsfailActive"
    },
    "capture_engine": {
      "$ref": "#/components/schemas/CaptureEngine"
    },
    "flags": {
      "additionalProperties": {
        "$ref": "#/components/schemas/FlagVerdict"
      },
      "description": "per monitor flag cfg80211 accepts: honored (the driver reads it), accepted_ignored (cfg80211 takes it, this driver does not read it), refused (cfg80211 refuses it on this wiphy), unknown (the module names no manifest) One key per nl80211 monitor flag (MonitorFlag).",
      "type": "object"
    },
    "radiotap_rx": {
      "additionalProperties": false,
      "description": "Rtap keys this build fills on every frame, on some (with the condition from api/radiotap.json), or never; null when the module names no manifest of this SDK's MAJOR (no rtw_api, or another MAJOR), with a warning",
      "properties": {
        "always": {
          "items": {
            "type": "string"
          },
          "type": "array"
        },
        "conditional": {
          "items": {
            "additionalProperties": false,
            "properties": {
              "condition": {
                "type": "string"
              },
              "field": {
                "type": "string"
              }
            },
            "required": [
              "field",
              "condition"
            ],
            "type": "object"
          },
          "type": "array"
        },
        "never": {
          "items": {
            "type": "string"
          },
          "type": "array"
        }
      },
      "required": [
        "always",
        "conditional",
        "never"
      ],
      "type": [
        "object",
        "null"
      ]
    },
    "radiotap_tx": {
      "additionalProperties": false,
      "description": "the radiotap fields this build reads on injection; null as radiotap_rx",
      "properties": {
        "fields": {
          "items": {
            "type": "string"
          },
          "type": "array"
        }
      },
      "required": [
        "fields"
      ],
      "type": [
        "object",
        "null"
      ]
    },
    "tsft": {
      "description": "present when the driver's radiotap builder writes TSFT (api/radiotap.json); unknown when radiotap_rx is null",
      "enum": [
        "absent",
        "present",
        "unknown"
      ],
      "x-policy": "a verdict"
    },
    "tx_status": {
      "description": "present when the driver reports an injected frame's TX status (api/radiotap.json tx.status_reports); unknown when radiotap_rx is null",
      "enum": [
        "absent",
        "present",
        "unknown"
      ],
      "x-policy": "a verdict"
    }
  },
  "required": [
    "flags",
    "active",
    "radiotap_rx",
    "radiotap_tx",
    "tx_status",
    "tsft",
    "capture_engine"
  ],
  "type": "object"
}
```
