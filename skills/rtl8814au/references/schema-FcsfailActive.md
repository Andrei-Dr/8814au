<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# FcsfailActive

whether the adapter's interface and its monitor vif ask for FCS-error frames now, from the module's gauges mon_fcsfail_if and mon_fcsfail_vif (nl80211 never reports monitor flags back); unknown when the module has no such gauges. The gauges report the ask, not the delivery: beside a station a monitor vif's flag delivers nothing, FCS-error frames reach a monitor interface only while it is in monitor mode

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "description": "whether the adapter's interface and its monitor vif ask for FCS-error frames now, from the module's gauges mon_fcsfail_if and mon_fcsfail_vif (nl80211 never reports monitor flags back); unknown when the module has no such gauges. The gauges report the ask, not the delivery: beside a station a monitor vif's flag delivers nothing, FCS-error frames reach a monitor interface only while it is in monitor mode",
  "properties": {
    "fcsfail_if": {
      "enum": [
        true,
        false,
        "unknown"
      ]
    },
    "fcsfail_vif": {
      "enum": [
        true,
        false,
        "unknown"
      ]
    }
  },
  "required": [
    "fcsfail_if",
    "fcsfail_vif"
  ],
  "type": "object"
}
```
