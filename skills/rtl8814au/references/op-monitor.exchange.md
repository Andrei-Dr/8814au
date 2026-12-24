<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# monitor.exchange

Send frames out of a monitor interface and collect what answers them: the capture of the same interface is open before the send, and every frame the match rule takes within the window after the last send comes back with its kernel receive time and its delta from the send, with whether the radio heard its own frames come back.

Parent skill: rtl8814au

| | |
|:---|:---|
| Safety | transmit |
| Privilege | CAP_NET_RAW |
| Idempotent | no |
| Since | 1.0 |
| Conformance case | `monitor_exchange` |
| Python | `Monitor(ifname).exchange(*, frames=None, pcap=None, count=1, interval_ms=0, tx=None, window_ms=200, match=None, max_answers=64, dry_run=False, allow=(), timeout_ms=None)` |
| Python, client | `client().monitor.exchange(ifname, *, frames=None, pcap=None, count=1, interval_ms=0, tx=None, window_ms=200, match=None, max_answers=64, dry_run=False, allow=(), timeout_ms=None)` |
| Tool | `rtl8814au_monitor_exchange`; options: dry_run, allow, timeout_ms |
| Transport | packet `{"socket": "AF_PACKET SOCK_RAW ETH_P_ALL"}` |
| Transport | packet `{"socket": "AF_PACKET SOCK_RAW ETH_P_ALL send"}` |
| Transport | rtnetlink |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_IFINDEX"], "cmd": "NL80211_CMD_GET_INTERFACE"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_SPLIT_WIPHY_DUMP"], "cmd": "NL80211_CMD_GET_WIPHY"}` |
| Transport | sysfs `{"paths": ["/sys/class/ieee80211/*/device/driver/module"]}` |
| Requires | `{"iftype": "monitor"}` |
| Precondition | `{"fixed_by": "iface.set_type", "iface_type": "monitor"}` |
| Precondition | `{"fixed_by": "link.set_state", "link": "up"}` |
| Errors | `not_found`, `not_our_driver`, `permission`, `unsupported`, `invalid_argument`, `no_device`, `timeout`, `drift`, `kernel`, `wrong_state`, `unavailable` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `ifname` | yes | [Ifname](schema-Ifname.md) | - |
| `frames` | no | `{"items": {"pattern": "^[0-9a-fA-F]+$", "type": "string"}, "minItems": 1, "type": "array", "x-policy": "an SDK bound on one call's work"}` | - |
| `pcap` | no | `{"pattern": "^/", "type": "string"}` | - |
| `count` | no | `{"default": 1, "maximum": 1000000, "minimum": 1, "type": "integer", "x-policy": "an SDK bound on one call's work"}` | set by the SDK (an SDK bound on one call's work): 1..1000000 |
| `interval_ms` | no | `{"default": 0, "maximum": 60000, "minimum": 0, "type": "integer", "x-policy": "an SDK bound on one call's work"}` | set by the SDK (an SDK bound on one call's work): 0..60000 |
| `tx` | no | `{"description": "The transmit vector the driver reads out of the frame's radiotap header (monitor.profile's radiotap_tx). One rate kind: rate_kbps (one of the 12 legacy rates), mcs {index 0..31, bw 20\|40, sgi, ldpc, stbc 0..3, sideband 'lower'\|'upper' (a 20 MHz frame in that half of a 40 MHz tuning)} or vht {mcs 0..9, nss 1..4, bw 20\|40\|80, sgi, ldpc, stbc, sideband (a part of the tuned channel: bw 20 on 40 MHz 'lower'\|'upper', bw 40 on 80 MHz 'lower'\|'upper', bw 20 on 80 MHz 'll'\|'lu'\|'ul'\|'uu'), group_id 0..255, partial_aid 0..65535}; no_ack sends once and waits for no ACK, retries (0..63) counts attempts up to one, and the two exclude each other; protect 'rts' (RTS/CTS) or 'cts' (CTS-to-self) ahead of the frame; timestamp (monitor.inject only, monitor.exchange refuses it) asks the kernel for each frame's software transmit stamp, answered as tx_times_ns. A rate wider than the tuned channel, CCK on 5 GHz, a VHT part the tuning does not have and the combinations IEEE leaves undefined are refused naming the value. What the driver takes and passes over (an RTS ahead of a frame to a group address or one sent with no_ack, an HT half off a 40 MHz tuning, a group id or partial AID past api/radiotap.json tx.limits) is sent without it, counted in tx_inject_req_ignored and named in a warning (tx.ignored).", "properties": {"mcs": {"type": "object"}, "no_ack": {"type": "boolean"}, "protect": {"type": "string"}, "rate_kbps": {"type": "integer"}, "retries": {"type": "integer"}, "timestamp": {"type": "boolean"}, "vht": {"type": "object"}}, "type": "object"}` | - |
| `window_ms` | no | `{"default": 200, "maximum": 60000, "minimum": 1, "type": "integer", "x-policy": "an SDK bound on one call's listening"}` | set by the SDK (an SDK bound on one call's listening): 1..60000 |
| `match` | no | `{"properties": {"addr1": {"type": "string"}, "addr2": {"type": "string"}, "addr3": {"type": "string"}, "dialog_token": {"type": "integer"}, "seq": {"type": "integer"}, "subtype": {"type": "integer"}, "type": {"type": "integer"}}, "type": "object", "x-policy": "the rule keys the description names"}` | set by the SDK (the rule keys the description names): any |
| `max_answers` | no | `{"default": 64, "maximum": 1024, "minimum": 1, "type": "integer", "x-policy": "an SDK bound on one call's work"}` | set by the SDK (an SDK bound on one call's work): 1..1024 |

Result `exchange`: [Exchange](schema-Exchange.md)

What it replaced (`previous`): `{"description": "an exchange replaces no state: the interface keeps its channel, width and flags, so previous is null", "type": "null"}`

Example: on a station interface

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, get_interface_channel (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `monitor.exchange`, args `{"frames": ["40003c00ffffffffffff02000000000102000000000100000000"], "ifname": "wlan0"}`, allow `transmit`.

CLI: `python -m rtl8814au monitor.exchange --allow transmit --args '{"frames": ["40003c00ffffffffffff02000000000102000000000100000000"], "ifname": "wlan0"}'`

Refused, nothing sent; the error envelope (abridged):

```json
{
  "error": {
    "code": "wrong_state",
    "hint": "make it a monitor interface first with iface.set_type {\"ifname\": \"wlan0\", \"iftype\": \"monitor\"}, which is disruptive: allow it (CLI --allow disruptive, Python allow=['disruptive'], MCP \"allow\": [\"disruptive\"])"
  },
  "ok": false,
  "op": "monitor.exchange"
}
```

Example: a monitor interface whose link is down

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, link_state (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `monitor.exchange`, args `{"frames": ["40003c00ffffffffffff02000000000102000000000100000000"], "ifname": "wlan0"}`, allow `transmit`.

CLI: `python -m rtl8814au monitor.exchange --allow transmit --args '{"frames": ["40003c00ffffffffffff02000000000102000000000100000000"], "ifname": "wlan0"}'`

Refused, nothing sent; the error envelope (abridged):

```json
{
  "error": {
    "code": "wrong_state",
    "hint": "bring it up first with link.set_state {\"ifname\": \"wlan0\", \"up\": true}, which is disruptive: allow it (CLI --allow disruptive, Python allow=['disruptive'], MCP \"allow\": [\"disruptive\"])"
  },
  "ok": false,
  "op": "monitor.exchange"
}
```

Example: a probe request, once, on an adapter that hears nothing

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, link_state, packet_inject, packet_ring (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `monitor.exchange`, args `{"frames": ["40003c00ffffffffffff02000000000102000000000100000000"], "ifname": "wlan0"}`, allow `transmit`.

CLI: `python -m rtl8814au monitor.exchange --allow transmit --args '{"frames": ["40003c00ffffffffffff02000000000102000000000100000000"], "ifname": "wlan0"}'`

Its `result`:

```json
{
  "answers": [],
  "errors": 0,
  "first_errno": null,
  "self_rx": {
    "count": 0,
    "first_ts_ns": null,
    "heard": false
  },
  "sent": 1,
  "stopped_at_deadline": false,
  "window_ms": 200
}
```

Example: a probe request, once, on an adapter that hears its own frames

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, link_state, packet_inject, packet_ring (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `monitor.exchange`, args `{"frames": ["40003c00ffffffffffff02000000000102000000000100000000"], "ifname": "wlan0"}`, allow `transmit`.

CLI: `python -m rtl8814au monitor.exchange --allow transmit --args '{"frames": ["40003c00ffffffffffff02000000000102000000000100000000"], "ifname": "wlan0"}'`

Its `result`:

```json
{
  "answers": [],
  "errors": 0,
  "first_errno": null,
  "self_rx": {
    "count": 1,
    "first_ts_ns": 1765239400000000000,
    "heard": true
  },
  "sent": 1,
  "stopped_at_deadline": false,
  "window_ms": 200
}
```
