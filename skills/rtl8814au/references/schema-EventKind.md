<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# EventKind

The events of one adapter that events.watch reads: from nl80211's mlme multicast group (connect to mic_failure), its config group (iface_new, iface_del, iface_type), its regulatory group (reg_change) and rtnetlink's link group (link), and the channel changes the SDK observed by polling the interfaces' channels (channel). Event.cmd names the command behind the kind

Parent skill: rtl8814au

```json
{
  "description": "The events of one adapter that events.watch reads: from nl80211's mlme multicast group (connect to mic_failure), its config group (iface_new, iface_del, iface_type), its regulatory group (reg_change) and rtnetlink's link group (link), and the channel changes the SDK observed by polling the interfaces' channels (channel). Event.cmd names the command behind the kind",
  "enum": [
    "connect",
    "roam",
    "disconnect",
    "station_new",
    "station_del",
    "ch_switch",
    "ch_switch_started",
    "mic_failure",
    "iface_new",
    "iface_del",
    "iface_type",
    "link",
    "reg_change",
    "channel"
  ],
  "x-policy": "the SDK's names for the events nl80211 reports in its mlme, config and regulatory multicast groups and rtnetlink in its link group, and for the channel changes the SDK's own poll observes (Event.cmd names the command behind each)"
}
```
