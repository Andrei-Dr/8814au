<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# EventData

What the event's message carried, per kind: a field the kernel did not send is null and its name is in the event's absent, and a field of another kind is not present at all.

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "description": "What the event's message carried, per kind: a field the kernel did not send is null and its name is in the event's absent, and a field of another kind is not present at all.",
  "properties": {
    "block_tx": {
      "description": "the announced switch blocks TX meanwhile; the kernel's flag, false when absent (ch_switch_started)",
      "type": "boolean"
    },
    "bssid": {
      "description": "the BSS the connect or roam named (connect, roam)",
      "type": [
        "string",
        "null"
      ]
    },
    "by_ap": {
      "description": "the AP ended the session rather than this station; the kernel's flag, false when absent (disconnect)",
      "type": "boolean"
    },
    "center_freq1": {
      "description": "MHz, the first center frequency of the new channel (ch_switch, ch_switch_started)",
      "type": [
        "integer",
        "null"
      ]
    },
    "center_freq2": {
      "description": "MHz, the second center frequency (160 MHz and 80+80) (ch_switch, ch_switch_started)",
      "type": [
        "integer",
        "null"
      ]
    },
    "count": {
      "description": "the announced switch's count (ch_switch_started)",
      "type": [
        "integer",
        "null"
      ]
    },
    "freq": {
      "description": "MHz of the channel switched to (ch_switch, ch_switch_started)",
      "type": [
        "integer",
        "null"
      ]
    },
    "key_idx": {
      "description": "the index of the key that failed (mic_failure)",
      "type": [
        "integer",
        "null"
      ]
    },
    "key_seq": {
      "description": "the key sequence of the frame whose MIC failed, hex text (mic_failure)",
      "type": [
        "string",
        "null"
      ]
    },
    "key_type": {
      "anyOf": [
        {
          "$ref": "#/components/schemas/KeyTypeResult"
        },
        {
          "type": "null"
        }
      ],
      "description": "the type of the key that failed (mic_failure)"
    },
    "mac": {
      "description": "the station that joined or left (station_new, station_del)",
      "type": [
        "string",
        "null"
      ]
    },
    "reason_code": {
      "description": "the disconnect's reason code, null when the kernel sent none (disconnect)",
      "type": [
        "integer",
        "null"
      ]
    },
    "req_ie": {
      "description": "the request information elements the kernel sent, hex text (connect, roam)",
      "type": [
        "string",
        "null"
      ]
    },
    "resp_ie": {
      "description": "the response information elements the kernel sent, hex text (connect, roam)",
      "type": [
        "string",
        "null"
      ]
    },
    "status_code": {
      "description": "the status code of the connect result; 1 with timed_out is a connect that timed out (connect)",
      "type": [
        "integer",
        "null"
      ]
    },
    "ta": {
      "description": "the transmitter address of the frame whose MIC failed (mic_failure)",
      "type": [
        "string",
        "null"
      ]
    },
    "timed_out": {
      "description": "the connect timed out; the kernel's flag, false when absent (connect)",
      "type": "boolean"
    },
    "timeout_reason": {
      "description": "nl80211's reason for the timed-out connect (connect)",
      "type": [
        "integer",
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
      "description": "the new channel width, as iface.info writes a width (ch_switch, ch_switch_started)"
    }
  },
  "type": "object"
}
```
