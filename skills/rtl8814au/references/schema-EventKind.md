<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# EventKind

The events of one adapter that events.watch reads from nl80211's mlme multicast group (Event.cmd names the nl80211 command behind the kind)

Parent skill: rtl8814au

```json
{
  "description": "The events of one adapter that events.watch reads from nl80211's mlme multicast group (Event.cmd names the nl80211 command behind the kind)",
  "enum": [
    "connect",
    "roam",
    "disconnect",
    "station_new",
    "station_del",
    "ch_switch",
    "ch_switch_started",
    "mic_failure"
  ],
  "x-policy": "the SDK's names for the events nl80211 reports in its mlme multicast group (Event.cmd names the command behind each)"
}
```
