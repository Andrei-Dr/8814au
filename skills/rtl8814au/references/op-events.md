<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# events ops

The ops of the `events` namespace: `events.watch`.

Parent skill: rtl8814au

## events.watch

Watch one adapter for a bounded time and deliver its events: from nl80211's mlme multicast group a connect result (its status code, or the timeout and its reason), a roam, a disconnect (its reason when the kernel sent one, and who ended it), a station joining or leaving, a channel switch (started and done) and a MIC failure; from its config group an interface added, removed or changed in type; from its regulatory group a regulatory change; from rtnetlink's link group a link going up or down; and, by polling the interfaces' channels, a channel change no message reports; each event says whether this driver or only the kernel can have sent it, or the SDK's poll observed it.

The watch joins the multicast groups its kinds need - nl80211's mlme, config and regulatory groups on one socket, rtnetlink's link group (RTMGRP_LINK) on a socket of its own; the result's groups and rtnetlink name every group the watch joined - and reads them for duration_ms, delivering only this adapter's messages: one whose wiphy attribute is the adapter's wiphy, or one that carries no wiphy and an ifindex of an interface of the adapter (the channel-switch, station and link messages send only an ifindex, and a watch of any of them joins the config group too, whether or not an interface kind was asked for, because the interface set is what recognizes those messages and it must stay current); every other message is dropped without a trace. The adapter's interfaces are those it had when the watch opened, plus each one an interface-added message of this wiphy names since, minus each one removed after its own event: the watch reads those naming messages whenever its kinds can be attributed by ifindex, whether or not iface_new was asked for, and a watch of other kinds keeps the set it read when it opened. A regulatory change that names another wiphy is dropped; one that names no wiphy is the kernel's own domain changing, which changes this adapter's rules too, and is delivered with wiphy null. What is visible this way: the connect result (its status code; a failed connect arrives as status code 1 with timed_out true and the timeout_reason), a roam, a disconnect (reason_code when the kernel sent one - this driver's private reasons reach the wire as none; by_ap says who ended the session), a station joining or leaving the adapter in AP mode, a channel switch (ch_switch_started when it is announced, ch_switch when it is done) and a MIC failure; an interface added to or removed from the adapter, and one changing its type (iface_type: the kernel sends it only for a type change); a link of an interface of the adapter going up or down (link: a link message whose up state differs from the one the watch knows; one that leaves it as it was is no event); and a regulatory change with its initiator, the type of the domain it set and, for a country domain only, its alpha2 (reg_change). What is not: authentication and association frames (they reach the socket registered for management frames unicast, never in the multicast groups), SAE commit and confirm, and the 4-way handshake (EAPOL travels as data). A channel or width change comes as a kernel event only through the channel-switch notifiers; setting a channel on a monitor interface (iface.set_channel), or a move by the driver, sends none, so a watch whose kinds name channel (the default watch does not poll) polls the adapter's interfaces' channels (one GET_INTERFACE dump each channel_poll_ms, at least 100 ms, from the opening, and one more when the window ends; channel_polls counts them) and delivers each change it observed as a channel event with the new channel in data and the one before in old, emitted_by sdk_poll, cmd NL80211_CMD_GET_INTERFACE and t_ms the time of the poll: a change and its undoing between two polls is not seen, and a channel that appears or goes (an interface without a channel) is a change too. An interface the poll finds first joins the set with no event. A channel-switch message moves the channel the poll compares with, so a switch read as a message is not reported again by the next poll; a switch a poll saw before its message was read is still one event: a watch that delivers ch_switch drops the poll's channel event and gives the ch_switch event the channel before the switch in old, a watch that does not keeps the channel event. Old values: after joining its groups the watch reads a snapshot, only as far as the asked kinds need - each interface's type and channel, for link whether it is up, for reg_change the alpha2 of the kernel's domain and of the adapter's own, for roam the BSS each station interface is linked to (the BSS cfg80211 holds as its link, read as station.link reads it, one dump per station interface) - and an event that changes one of them carries the value before it in old: the channel for ch_switch and ch_switch_started, the type for iface_type, the link state for link, the alpha2 for reg_change (the adapter's own when the event names this wiphy, else the kernel's), the BSS the station was linked to for roam (a watch of roam also reads connect and disconnect to keep it: a successful connect links the station to its BSS, a failed or timed-out connect and a disconnect leave it linked to none); every other kind has old null. Each such event moves the snapshot, also one whose kind was not asked for when its group is joined, so the next event's old is this one's new; an announced switch (ch_switch_started) does not move it, the completed one does. The groups are joined before the snapshot is read, so no change between the two is lost: a message that arrived meanwhile is applied after the snapshot, and its old can then already equal its new. An old field the watch did not know is null and named in absent as old.<field>. Every field the kernel did not send is null with its name in the event's absent; a flag attribute reads false when absent and is never absent; req_ie, resp_ie and key_seq are hex text. emitted_by is driver when the loaded module calls a cfg80211 sender of that kind (api/nl80211.json says which it calls) and kernel when it calls none. overruns counts the times a socket buffer of the watch overran while watching, both sockets together - each loses an unknown number of events - and the watch then says lost with a warning that the list is incomplete. t_ms and elapsed_ms are counted from the opening of the first subscription; the watch ends early at max_events, and duration_ms is cut to the time the call has left with a warning (a watch of channel keeps back 500 ms of it, the time its last poll needs, so the window's end still answers before the call's timeout_ms).

| | |
|:---|:---|
| Safety | read |
| Privilege | none |
| Idempotent | yes |
| Since | 1.0 |
| Conformance case | `events_watch` |
| Python | `Adapter(adapter).events.watch(duration_ms, *, max_events=256, kinds=None, channel_poll_ms=1000, timeout_ms=None)` |
| Python, client | `client().events.watch(adapter, duration_ms, *, max_events=256, kinds=None, channel_poll_ms=1000, timeout_ms=None)` |
| Tool | `rtl8814au_events_watch`; options: timeout_ms |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_SPLIT_WIPHY_DUMP"], "cmd": "NL80211_CMD_GET_WIPHY"}` |
| Transport | nl80211 `{"attrs": [], "cmd": "NL80211_CMD_GET_INTERFACE"}` |
| Transport | sysfs `{"paths": ["/sys/class/ieee80211/*/device/driver/module"]}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_WIPHY", "NL80211_ATTR_IFINDEX", "NL80211_ATTR_MAC", "NL80211_ATTR_STATUS_CODE", "NL80211_ATTR_TIMED_OUT", "NL80211_ATTR_TIMEOUT_REASON", "NL80211_ATTR_REQ_IE", "NL80211_ATTR_RESP_IE"], "cmd": "NL80211_CMD_CONNECT", "requests": ["nl80211's mlme multicast group, joined when the watch opens: the connect result, its status code or its timeout"]}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_WIPHY", "NL80211_ATTR_IFINDEX", "NL80211_ATTR_MAC", "NL80211_ATTR_REQ_IE", "NL80211_ATTR_RESP_IE"], "cmd": "NL80211_CMD_ROAM", "requests": ["nl80211's mlme multicast group: the roam"]}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_WIPHY", "NL80211_ATTR_IFINDEX", "NL80211_ATTR_REASON_CODE", "NL80211_ATTR_DISCONNECTED_BY_AP"], "cmd": "NL80211_CMD_DISCONNECT", "requests": ["nl80211's mlme multicast group: the disconnect, its reason and who ended it"]}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_WIPHY", "NL80211_ATTR_IFINDEX", "NL80211_ATTR_MAC"], "cmd": "NL80211_CMD_NEW_STATION", "requests": ["nl80211's mlme multicast group: a station joined"]}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_WIPHY", "NL80211_ATTR_IFINDEX", "NL80211_ATTR_MAC"], "cmd": "NL80211_CMD_DEL_STATION", "requests": ["nl80211's mlme multicast group: a station left"]}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_WIPHY", "NL80211_ATTR_IFINDEX", "NL80211_ATTR_WIPHY_FREQ", "NL80211_ATTR_CHANNEL_WIDTH", "NL80211_ATTR_CENTER_FREQ1", "NL80211_ATTR_CENTER_FREQ2"], "cmd": "NL80211_CMD_CH_SWITCH_NOTIFY", "requests": ["nl80211's mlme multicast group: the channel switch completed"]}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_WIPHY", "NL80211_ATTR_IFINDEX", "NL80211_ATTR_WIPHY_FREQ", "NL80211_ATTR_CHANNEL_WIDTH", "NL80211_ATTR_CENTER_FREQ1", "NL80211_ATTR_CENTER_FREQ2", "NL80211_ATTR_CH_SWITCH_COUNT", "NL80211_ATTR_CH_SWITCH_BLOCK_TX"], "cmd": "NL80211_CMD_CH_SWITCH_STARTED_NOTIFY", "requests": ["nl80211's mlme multicast group: the channel switch was announced"]}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_WIPHY", "NL80211_ATTR_IFINDEX", "NL80211_ATTR_MAC", "NL80211_ATTR_KEY_TYPE", "NL80211_ATTR_KEY_IDX", "NL80211_ATTR_KEY_SEQ"], "cmd": "NL80211_CMD_MICHAEL_MIC_FAILURE", "requests": ["nl80211's mlme multicast group: a MIC failure"]}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_WIPHY", "NL80211_ATTR_IFINDEX", "NL80211_ATTR_IFNAME", "NL80211_ATTR_IFTYPE"], "cmd": "NL80211_CMD_NEW_INTERFACE", "requests": ["nl80211's config multicast group, joined when the watch opens: an interface was added"]}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_WIPHY", "NL80211_ATTR_IFINDEX", "NL80211_ATTR_IFNAME"], "cmd": "NL80211_CMD_DEL_INTERFACE", "requests": ["nl80211's config multicast group: an interface was removed"]}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_WIPHY", "NL80211_ATTR_IFINDEX", "NL80211_ATTR_IFTYPE"], "cmd": "NL80211_CMD_SET_INTERFACE", "requests": ["nl80211's config multicast group: an interface changed its type"]}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_WIPHY", "NL80211_ATTR_REG_INITIATOR", "NL80211_ATTR_REG_TYPE", "NL80211_ATTR_REG_ALPHA2", "NL80211_ATTR_WIPHY_SELF_MANAGED_REG"], "cmd": "NL80211_CMD_REG_CHANGE", "requests": ["nl80211's regulatory multicast group, joined when the watch opens: the kernel's regulatory domain changed"]}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_WIPHY", "NL80211_ATTR_REG_INITIATOR", "NL80211_ATTR_REG_TYPE", "NL80211_ATTR_REG_ALPHA2", "NL80211_ATTR_WIPHY_SELF_MANAGED_REG"], "cmd": "NL80211_CMD_WIPHY_REG_CHANGE", "requests": ["nl80211's regulatory multicast group: a wiphy's own regulatory domain changed"]}` |
| Transport | rtnetlink `{"attrs": ["IFF_UP"], "msg": "RTM_NEWLINK"}` |
| Transport | nl80211 `{"attrs": [], "cmd": "NL80211_CMD_GET_REG"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_IFINDEX"], "cmd": "NL80211_CMD_GET_SCAN"}` |
| Errors | `not_found`, `not_our_driver`, `unsupported`, `invalid_argument`, `no_device`, `timeout`, `kernel`, `unavailable` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `adapter` | yes | [AdapterRef](schema-AdapterRef.md) | - |
| `duration_ms` | yes | `{"minimum": 1, "type": "integer", "x-policy": "an SDK bound on one watch"}` | set by the SDK (an SDK bound on one watch): >= 1 |
| `max_events` | no | `{"default": 256, "maximum": 4096, "minimum": 1, "type": "integer", "x-policy": "an SDK bound on one watch"}` | set by the SDK (an SDK bound on one watch): 1..4096 |
| `kinds` | no | `{"anyOf": [{"items": {"$ref": "#/components/schemas/EventKind"}, "minItems": 1, "type": "array"}, {"type": "null"}], "default": null}` | - |
| `channel_poll_ms` | no | `{"default": 1000, "minimum": 100, "type": "integer", "x-policy": "an SDK bound on one watch"}` | set by the SDK (an SDK bound on one watch): >= 100 |

Result `events`: [EventWatch](schema-EventWatch.md)

Example: a disconnect of the station, as the kernel reported it

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: events_watch, files, get_reg, link_state (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `events.watch`, args `{"adapter": "wlan0", "duration_ms": 5000, "max_events": 1}`.

CLI: `python -m rtl8814au events.watch --args '{"adapter": "wlan0", "duration_ms": 5000, "max_events": 1}'`

Its `result`:

```json
{
  "channel_polls": 0,
  "elapsed_ms": 0,
  "ended": "max_events",
  "events": [
    {
      "absent": [
        "reason_code"
      ],
      "cmd": "NL80211_CMD_DISCONNECT",
      "data": {
        "by_ap": true,
        "reason_code": null
      },
      "emitted_by": "driver",
      "ifindex": 319,
      "ifname": "wlan0",
      "kind": "disconnect",
      "old": null,
      "t_ms": 0,
      "wiphy": 207
    }
  ],
  "groups": [
    "config",
    "mlme",
    "regulatory"
  ],
  "lost": false,
  "overruns": 0,
  "rtnetlink": [
    "RTMGRP_LINK"
  ],
  "wiphy": 207
}
```

Example: the same kind named twice

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `events.watch`, args `{"adapter": "wlan0", "duration_ms": 5000, "kinds": ["roam", "roam"]}`.

CLI: `python -m rtl8814au events.watch --args '{"adapter": "wlan0", "duration_ms": 5000, "kinds": ["roam", "roam"]}'`

Refused, nothing sent; the error envelope (abridged):

```json
{
  "error": {
    "code": "invalid_argument",
    "hint": "events.watch takes a set of kind names"
  },
  "ok": false,
  "op": "events.watch"
}
```
