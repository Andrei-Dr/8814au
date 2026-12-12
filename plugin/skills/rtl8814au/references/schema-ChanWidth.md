<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# ChanWidth

nl80211's channel widths as iface.info writes a word (MHz where the name is a number); which ones an adapter offers is its own to say (adapter.capabilities bands.<band>.widths)

Parent skill: rtl8814au

```json
{
  "description": "nl80211's channel widths as iface.info writes a word (MHz where the name is a number); which ones an adapter offers is its own to say (adapter.capabilities bands.<band>.widths)",
  "enum": [
    "20_noht",
    "20",
    "40",
    "80",
    "80p80",
    "160",
    "5",
    "10",
    "1",
    "2",
    "4",
    "8",
    "16",
    "320"
  ],
  "x-uapi-enum": "nl80211_chan_width"
}
```
