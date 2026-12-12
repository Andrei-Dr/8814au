<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# Bss

one entry of the GET_SCAN dump; every field but probe_response_seen is null when the kernel did not put it, never 0. ies are the elements of the last beacon or probe response, beacon_ies those of the last beacon; hex strings

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "description": "one entry of the GET_SCAN dump; every field but probe_response_seen is null when the kernel did not put it, never 0. ies are the elements of the last beacon or probe response, beacon_ies those of the last beacon; hex strings",
  "properties": {
    "beacon_ies": {
      "type": [
        "string",
        "null"
      ]
    },
    "beacon_interval_tu": {
      "type": [
        "integer",
        "null"
      ]
    },
    "beacon_tsf": {
      "type": [
        "integer",
        "null"
      ]
    },
    "bssid": {
      "type": [
        "string",
        "null"
      ]
    },
    "capability": {
      "type": [
        "integer",
        "null"
      ]
    },
    "chain_signal_dbm": {
      "description": "dBm per receive chain, indexed by chain number; null for a chain not reported",
      "items": {
        "type": [
          "integer",
          "null"
        ]
      },
      "type": [
        "array",
        "null"
      ]
    },
    "elements": {
      "items": {
        "$ref": "#/components/schemas/Element"
      },
      "type": [
        "array",
        "null"
      ]
    },
    "freq_mhz": {
      "type": [
        "integer",
        "null"
      ]
    },
    "fresh": {
      "description": "scan.results: seen_ms_ago is at most max_age_ms; scan.run: seen_ms_ago is at most elapsed_ms, the milliseconds from the moment the trigger was sent to the scan's end event, so fresh means this scan heard the entry; null when the kernel gave no seen_ms_ago",
      "type": [
        "boolean",
        "null"
      ]
    },
    "ies": {
      "type": [
        "string",
        "null"
      ]
    },
    "last_seen_boottime_ns": {
      "type": [
        "integer",
        "null"
      ]
    },
    "probe_response_seen": {
      "type": "boolean"
    },
    "seen_ms_ago": {
      "type": [
        "integer",
        "null"
      ]
    },
    "signal_mbm": {
      "type": [
        "integer",
        "null"
      ]
    },
    "ssid": {
      "description": "the SSID element as UTF-8 text, empty for a hidden SSID; null without one or when it is not UTF-8 (its element keeps the bytes)",
      "type": [
        "string",
        "null"
      ]
    },
    "status": {
      "anyOf": [
        {
          "$ref": "#/components/schemas/BssStatusResult"
        },
        {
          "type": "null"
        }
      ]
    },
    "tsf": {
      "type": [
        "integer",
        "null"
      ]
    }
  },
  "required": [
    "bssid",
    "freq_mhz",
    "signal_mbm",
    "chain_signal_dbm",
    "seen_ms_ago",
    "last_seen_boottime_ns",
    "fresh",
    "tsf",
    "beacon_tsf",
    "beacon_interval_tu",
    "capability",
    "status",
    "ssid",
    "probe_response_seen",
    "ies",
    "beacon_ies",
    "elements"
  ],
  "type": "object"
}
```
