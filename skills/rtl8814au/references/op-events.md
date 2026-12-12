<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# events ops

The ops of the `events` namespace: `events.watch`.

Parent skill: rtl8814au

## events.watch

Watch one adapter for a bounded time and deliver its events from nl80211's mlme multicast group: a connect result (its status code, or the timeout and its reason), a roam, a disconnect (its reason when the kernel sent one, and who ended it), a station joining or leaving, a channel switch (started and done) and a MIC failure; each event says whether this driver or only the kernel can have sent it.

The watch joins nl80211's mlme multicast group and reads it for duration_ms, delivering only this adapter's messages: one whose wiphy attribute is the adapter's wiphy, or one that carries no wiphy and an ifindex of an interface the adapter had when the watch opened (the channel-switch and station messages send only an ifindex); every other message is dropped without a trace. What is visible this way: the connect result (its status code; a failed connect arrives as status code 1 with timed_out true and the timeout_reason), a roam, a disconnect (reason_code when the kernel sent one - this driver's private reasons reach the wire as none; by_ap says who ended the session), a station joining or leaving the adapter in AP mode, a channel switch (ch_switch_started when it is announced, ch_switch when it is done) and a MIC failure. What is not: authentication and association frames (they reach the socket registered for management frames unicast, never in the multicast groups), SAE commit and confirm, and the 4-way handshake (EAPOL travels as data); interface and regulatory change events are not read here. Every field the kernel did not send is null with its name in the event's absent; a flag attribute reads false when absent and is never absent; req_ie, resp_ie and key_seq are hex text. emitted_by is driver when the loaded module calls a cfg80211 sender of that kind (api/nl80211.json says which it calls) and kernel when it calls none. overruns counts the times the kernel's socket buffer overran while watching - each loses an unknown number of events - and the watch then says lost with a warning that the list is incomplete. t_ms and elapsed_ms are counted from the opening of the subscription; the watch ends early at max_events, and duration_ms is cut to the time the call has left with a warning.

| | |
|:---|:---|
| Safety | read |
| Privilege | none |
| Idempotent | yes |
| Since | 1.0 |
| Conformance case | `events_watch` |
| Python | `Adapter(adapter).events.watch(duration_ms, *, max_events=256, kinds=None, timeout_ms=None)` |
| Python, client | `client().events.watch(adapter, duration_ms, *, max_events=256, kinds=None, timeout_ms=None)` |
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
| Errors | `not_found`, `not_our_driver`, `unsupported`, `invalid_argument`, `no_device`, `timeout`, `kernel`, `unavailable` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `adapter` | yes | [AdapterRef](schema-AdapterRef.md) | - |
| `duration_ms` | yes | `{"minimum": 1, "type": "integer", "x-policy": "an SDK bound on one watch"}` | set by the SDK (an SDK bound on one watch): >= 1 |
| `max_events` | no | `{"default": 256, "maximum": 4096, "minimum": 1, "type": "integer", "x-policy": "an SDK bound on one watch"}` | set by the SDK (an SDK bound on one watch): 1..4096 |
| `kinds` | no | `{"anyOf": [{"items": {"$ref": "#/components/schemas/EventKind"}, "minItems": 1, "type": "array"}, {"type": "null"}], "default": null}` | - |

Result `events`: [EventWatch](schema-EventWatch.md)

Example: a disconnect of the station, as the kernel reported it

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: events_watch, files (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `events.watch`, args `{"adapter": "wlan0", "duration_ms": 5000, "max_events": 1}`.

CLI: `python -m rtl8814au events.watch --args '{"adapter": "wlan0", "duration_ms": 5000, "max_events": 1}'`

Its `result`:

```json
{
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
      "t_ms": 0,
      "wiphy": 207
    }
  ],
  "groups": [
    "mlme"
  ],
  "lost": false,
  "overruns": 0,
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
