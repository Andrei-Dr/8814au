<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# RegRule

The `RegRule` schema of the catalog.

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "properties": {
    "cac_ms": {
      "type": [
        "integer",
        "null"
      ]
    },
    "end_khz": {
      "type": "integer"
    },
    "flags": {
      "description": "the rule's NL80211_RRF_* flags in lowercase without the prefix (no_ir, dfs, auto_bw, ...); a bit the vendored uAPI names do not name is bitN",
      "items": {
        "type": "string"
      },
      "type": "array"
    },
    "max_ant_gain_mbi": {
      "type": "integer"
    },
    "max_bw_khz": {
      "type": "integer"
    },
    "max_eirp_mbm": {
      "type": "integer"
    },
    "max_psd_dbm_mhz": {
      "description": "the rule's power spectral density limit in dBm/MHz (v6.12 sends it for a rule with the psd flag, v6.1 has none); null when the kernel sent none",
      "type": [
        "integer",
        "null"
      ]
    },
    "start_khz": {
      "type": "integer"
    }
  },
  "required": [
    "start_khz",
    "end_khz",
    "max_bw_khz",
    "max_ant_gain_mbi",
    "max_eirp_mbm",
    "max_psd_dbm_mhz",
    "cac_ms",
    "flags"
  ],
  "type": "object"
}
```
