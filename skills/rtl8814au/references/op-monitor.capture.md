<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# monitor.capture

Capture frames from a monitor interface into a new pcap or pcapng file until a bound is reached (a duration, a frame count or a file size; at least one is required), and return what was written with the capture report. The frames go from the kernel's ring to the file unparsed; a pcapng file names the module that captured it (rtw_api, srcversion, capture profile) in its interface block.

Parent skill: rtl8814au

| | |
|:---|:---|
| Safety | read |
| Privilege | CAP_NET_RAW |
| Idempotent | no |
| Since | 1.0 |
| Conformance case | `monitor_capture` |
| Python, Tool | none yet: the op is pending in this build (api/pending.json) |
| Transport | packet `{"socket": "AF_PACKET SOCK_RAW ETH_P_ALL"}` |
| Transport | rtnetlink |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_IFINDEX"], "cmd": "NL80211_CMD_GET_INTERFACE"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_SPLIT_WIPHY_DUMP"], "cmd": "NL80211_CMD_GET_WIPHY"}` |
| Transport | sysfs `{"paths": ["/sys/class/ieee80211/*/device/driver/module"]}` |
| Requires | `{"iftype": "monitor"}` |
| Precondition | `{"fixed_by": "iface.set_type", "iface_type": "monitor"}` |
| Precondition | `{"fixed_by": "link.set_state", "link": "up"}` |
| Effects | `file` |
| Errors | `not_found`, `not_our_driver`, `permission`, `unsupported`, `invalid_argument`, `no_device`, `timeout`, `kernel`, `wrong_state`, `unavailable` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `ifname` | yes | [Ifname](schema-Ifname.md) | - |
| `path` | yes | `{"pattern": "^/", "type": "string"}` | - |
| `format` | no | `{"default": "pcapng", "enum": ["pcapng", "pcap"], "x-policy": "the file formats the engine writes"}` | set by the SDK (the file formats the engine writes): one of "pcapng", "pcap" |
| `snaplen` | no | `{"minimum": 1, "type": "integer", "x-policy": "a byte count of at least one"}` | set by the SDK (a byte count of at least one): >= 1 |
| `duration_ms` | no | `{"maximum": 3600000, "minimum": 1, "type": "integer", "x-policy": "an SDK bound on one capture's length"}` | set by the SDK (an SDK bound on one capture's length): 1..3600000 |
| `max_frames` | no | `{"minimum": 1, "type": "integer", "x-policy": "an SDK bound on one call's work"}` | set by the SDK (an SDK bound on one call's work): >= 1 |
| `max_bytes` | no | `{"minimum": 4096, "type": "integer", "x-policy": "a file must hold its headers"}` | set by the SDK (a file must hold its headers): >= 4096 |

Give at least one of `duration_ms`, `max_frames`, `max_bytes`.

Result `file`: [CaptureFile](schema-CaptureFile.md)

Example: on a station interface: refused, nothing sent

Written by hand while monitor.capture is pending (api/pending.json): it states no adapter value; generated once the op lands.

Op `monitor.capture`, args `{"duration_ms": 10000, "ifname": "wlan1", "path": "/var/tmp/wlan1.pcapng"}`.

CLI: `python -m rtl8814au monitor.capture --args '{"duration_ms": 10000, "ifname": "wlan1", "path": "/var/tmp/wlan1.pcapng"}'`

Refused, nothing sent; the error envelope (abridged):

```json
{
  "error": {
    "code": "wrong_state",
    "hint": "make it a monitor interface first with iface.set_type {\"ifname\": \"wlan1\", \"iftype\": \"monitor\"}, which is disruptive: allow it (CLI --allow disruptive, Python allow=['disruptive'], MCP \"allow\": [\"disruptive\"])"
  },
  "ok": false,
  "op": "monitor.capture"
}
```

Example: a monitor interface whose link is down: refused, nothing sent

Written by hand while monitor.capture is pending (api/pending.json): it states no adapter value; generated once the op lands.

Op `monitor.capture`, args `{"duration_ms": 10000, "ifname": "wlan1", "path": "/var/tmp/wlan1.pcapng"}`.

CLI: `python -m rtl8814au monitor.capture --args '{"duration_ms": 10000, "ifname": "wlan1", "path": "/var/tmp/wlan1.pcapng"}'`

Refused, nothing sent; the error envelope (abridged):

```json
{
  "error": {
    "code": "wrong_state",
    "hint": "bring it up first with link.set_state {\"ifname\": \"wlan1\", \"up\": true}, which is disruptive: allow it (CLI --allow disruptive, Python allow=['disruptive'], MCP \"allow\": [\"disruptive\"])"
  },
  "ok": false,
  "op": "monitor.capture"
}
```
