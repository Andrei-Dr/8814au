<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# Iftype

nl80211's interface types; which ones an adapter takes is its own to say (adapter.capabilities iftypes, checked at call time)

Parent skill: rtl8814au

```json
{
  "description": "nl80211's interface types; which ones an adapter takes is its own to say (adapter.capabilities iftypes, checked at call time)",
  "enum": [
    "unspecified",
    "adhoc",
    "station",
    "ap",
    "ap_vlan",
    "wds",
    "monitor",
    "mesh_point",
    "p2p_client",
    "p2p_go",
    "p2p_device",
    "ocb",
    "nan"
  ],
  "x-uapi-enum": "nl80211_iftype"
}
```
