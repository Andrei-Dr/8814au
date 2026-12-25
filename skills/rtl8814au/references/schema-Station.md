<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# Station

one peer of the GET_STATION dump; every field but mac is null when the driver did not fill it (its STA_INFO attribute is absent), never 0

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "description": "one peer of the GET_STATION dump; every field but mac is null when the driver did not fill it (its STA_INFO attribute is absent), never 0",
  "properties": {
    "bss_param": {
      "anyOf": [
        {
          "type": "null"
        },
        {
          "additionalProperties": false,
          "description": "the AP's beacon parameters as a station's link uses them (NL80211_STA_INFO_BSS_PARAM): the DTIM period, the beacon interval in TU, and the CTS protection, short preamble and short slot time flags (false when the kernel put no flag); null when the driver left them out (an AP's clients, or a link whose DTIM period is not known yet)",
          "properties": {"beacon_interval_tu": {"type": ["integer", "null"]}, "cts_protection": {"type": "boolean"}, "dtim_period": {"type": ["integer", "null"]}, "short_preamble": {"type": "boolean"}, "short_slot_time": {"type": "boolean"}},
          "required": ["dtim_period", "beacon_interval_tu", "cts_protection", "short_preamble", "short_slot_time"],
          "type": "object"
        }
      ]
    },
    "chain_signal_dbm": {
      "description": "dBm per receive chain, indexed by chain number; null for a chain the driver did not report (outside its chain mask)",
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
    "connected_s": {
      "type": [
        "integer",
        "null"
      ]
    },
    "flags": {
      "additionalProperties": {
        "type": [
          "boolean",
          "null"
        ]
      },
      "description": "each nl80211_sta_flags flag (lowercase, without NL80211_STA_FLAG_) as the driver reports it: true or false when it is in the update's mask, null when the driver did not say",
      "type": [
        "object",
        "null"
      ]
    },
    "inactive_ms": {
      "type": [
        "integer",
        "null"
      ]
    },
    "mac": {
      "type": [
        "string",
        "null"
      ]
    },
    "rx_bitrate": {
      "anyOf": [
        {
          "type": "null"
        },
        {
          "additionalProperties": false,
          "description": "a TX or RX rate as nl80211_rate_info carries it: kbit/s (null when no bitrate came), the HT MCS or the VHT MCS and streams, the width (20 MHz when no width flag came) and the short guard interval (false also where the driver cannot see it: this driver's receive rate never has it, the chip's receive status names none)",
          "properties": {"kbps": {"type": ["integer", "null"]}, "mcs": {"type": ["integer", "null"]}, "short_gi": {"type": "boolean"}, "vht_mcs": {"type": ["integer", "null"]}, "vht_nss": {"type": ["integer", "null"]}, "width_mhz": {"type": "integer"}},
          "required": ["kbps", "mcs", "vht_mcs", "vht_nss", "width_mhz", "short_gi"],
          "type": "object"
        }
      ],
      "description": "the rate of the peer's last unicast data frame as received, not as accepted: taken from the frame's receive status before the driver checks the frame"
    },
    "rx_bytes": {
      "description": "bytes of the peer's data frames as received, not as accepted: counted as they arrived, 802.11 header included and before reordering, so a duplicate the reorder window drops counts twice",
      "type": [
        "integer",
        "null"
      ]
    },
    "rx_packets": {
      "type": [
        "integer",
        "null"
      ]
    },
    "signal_avg_dbm": {
      "type": [
        "integer",
        "null"
      ]
    },
    "signal_dbm": {
      "description": "dBm, as the driver measured the peer's frames; null where it reported none, as for an AP's client none of whose frames it measured yet (never a stand-in number)",
      "type": [
        "integer",
        "null"
      ]
    },
    "tx_bitrate": {
      "anyOf": [
        {
          "type": "null"
        },
        {
          "additionalProperties": false,
          "description": "a TX or RX rate as nl80211_rate_info carries it: kbit/s (null when no bitrate came), the HT MCS or the VHT MCS and streams, the width (20 MHz when no width flag came) and the short guard interval (false also where the driver cannot see it: this driver's receive rate never has it, the chip's receive status names none)",
          "properties": {"kbps": {"type": ["integer", "null"]}, "mcs": {"type": ["integer", "null"]}, "short_gi": {"type": "boolean"}, "vht_mcs": {"type": ["integer", "null"]}, "vht_nss": {"type": ["integer", "null"]}, "width_mhz": {"type": "integer"}},
          "required": ["kbps", "mcs", "vht_mcs", "vht_nss", "width_mhz", "short_gi"],
          "type": "object"
        }
      ]
    },
    "tx_bytes": {
      "type": [
        "integer",
        "null"
      ]
    },
    "tx_failed": {
      "type": [
        "integer",
        "null"
      ]
    },
    "tx_packets": {
      "type": [
        "integer",
        "null"
      ]
    },
    "tx_retries": {
      "type": [
        "integer",
        "null"
      ]
    }
  },
  "required": [
    "mac",
    "signal_dbm",
    "signal_avg_dbm",
    "chain_signal_dbm",
    "inactive_ms",
    "connected_s",
    "rx_bytes",
    "tx_bytes",
    "rx_packets",
    "tx_packets",
    "tx_retries",
    "tx_failed",
    "tx_bitrate",
    "rx_bitrate",
    "bss_param",
    "flags"
  ],
  "type": "object"
}
```
