<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# iface.send_frame

Send one management frame through cfg80211's own transmit path (NL80211_CMD_FRAME, the command wpa_supplicant and hostapd use for theirs): the caller's bytes go to the kernel as they are, on the interface's channel or on the frequency given, and the op answers the cookie the kernel's reply names for the frame and its TX status (acked or not) as the driver reported it, within the call's timeout.

Parent skill: rtl8814au

The op opens a netlink socket of its own and joins nl80211's mlme multicast group on it before it sends NL80211_CMD_FRAME, because cfg80211 multicasts the TX status event there and the driver can report it before the reply naming the cookie arrives; the wait ends at the FRAME_TX_STATUS event carrying the frame's cookie and the interface's index, and the events of other frames are ignored. The socket is closed on every path. The op registers for no received frame (cfg80211 asks no registration of a sender), so it works beside wpa_supplicant or hostapd and does not change which received frames the driver reports. Before anything is sent the op checks the request against the live wiphy and interface, and nothing else: the wiphy must list TX frame types (NL80211_ATTR_TX_FRAME_TYPES; unsupported otherwise), and some for the interface's type (wrong_state otherwise: a monitor interface sends none, its frames go by injection); the frame must be as long as cfg80211 takes one, a management frame, of a type and subtype the wiphy lists for the interface's type (invalid_argument, the hint lists them); the rest of its bytes are neither read nor changed. freq must be a channel of the adapter not disabled now (invalid_argument). wait_ms asks for a wait on the channel (DURATION), only on a wiphy that advertises NL80211_ATTR_OFFCHANNEL_TX_OK (unsupported otherwise; this driver does not), and at most the wiphy's MAX_REMAIN_ON_CHANNEL_DURATION (invalid_argument). A frequency other than the one the interface operates on goes with OFFCHANNEL_TX_OK (off-channel transmit) where the wiphy advertises it, and alone where it does not, as nl80211 passes it to the driver: the op refuses no such frequency, and the kernel's or the driver's answer comes back as the error or the status. The interface must be up (wrong_state). After the send, the kernel's refusal keeps its errno: EBUSY is busy, EINVAL invalid_argument, any other (ENOTCONN: a frame cfg80211 sends only on an interface with the link it needs) kernel. No TX status within the call's timeout is timeout, not retryable, naming the cookie: the frame was handed to the driver and may still go out, and a retry sends another one. With dont_wait_for_ack the kernel gives no cookie and the op waits for no status. The op adds no restriction of its own beyond these answers of the kernel and the wiphy. Monitor injection (monitor.inject) is another path and is untouched by this op; what the TX status means on this driver is in docs/limitations.md.

| | |
|:---|:---|
| Safety | transmit |
| Privilege | CAP_NET_ADMIN |
| Idempotent | no |
| Since | 1.6 |
| Conformance case | `iface_send_frame` |
| Python | `Interface(ifname).send_frame(frame, *, freq=None, wait_ms=None, dont_wait_for_ack=False, dry_run=False, allow=(), timeout_ms=None)` |
| Python, client | `client().iface.send_frame(ifname, frame, *, freq=None, wait_ms=None, dont_wait_for_ack=False, dry_run=False, allow=(), timeout_ms=None)` |
| Tool | `rtl8814au_iface_send_frame`; options: dry_run, allow, timeout_ms |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_IFINDEX", "NL80211_ATTR_FRAME", "NL80211_ATTR_WIPHY_FREQ", "NL80211_ATTR_OFFCHANNEL_TX_OK", "NL80211_ATTR_DURATION", "NL80211_ATTR_DONT_WAIT_FOR_ACK"], "cmd": "NL80211_CMD_FRAME"}` |
| Transport | nl80211 `{"cmd": "NL80211_CMD_FRAME_TX_STATUS", "requests": ["the mlme multicast group, joined on the op's own socket before the frame is sent: its NL80211_CMD_FRAME_TX_STATUS event with the frame's cookie and the interface's index ends the wait"]}` |
| Transport | rtnetlink |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_IFINDEX"], "cmd": "NL80211_CMD_GET_INTERFACE"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_SPLIT_WIPHY_DUMP"], "cmd": "NL80211_CMD_GET_WIPHY"}` |
| Transport | sysfs `{"paths": ["/sys/class/ieee80211/*/device/driver/module"]}` |
| Requires | `{"cmd": "NL80211_CMD_FRAME"}` |
| Precondition | `{"fixed_by": "link.set_state", "link": "up"}` |
| Errors | `not_found`, `not_our_driver`, `permission`, `unsupported`, `invalid_argument`, `busy`, `no_device`, `timeout`, `drift`, `kernel`, `wrong_state`, `unavailable` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `ifname` | yes | [Ifname](schema-Ifname.md) | - |
| `frame` | yes | `{"pattern": "^([0-9a-fA-F]{2})+$", "type": "string"}` | - |
| `freq` | no | [Freq](schema-Freq.md) | valid values: the frequencies this adapter lists now: adapter.capabilities bands.<band>.freqs (an op refuses any other before sending) |
| `wait_ms` | no | `{"maximum": 4294967295, "minimum": 10, "type": "integer", "x-policy": "NL80211_MIN_REMAIN_ON_CHANNEL_TIME is the kernel's floor; the ceiling is the wiphy's MAX_REMAIN_ON_CHANNEL_DURATION, checked live"}` | set by the SDK (NL80211_MIN_REMAIN_ON_CHANNEL_TIME is the kernel's floor; the ceiling is the wiphy's MAX_REMAIN_ON_CHANNEL_DURATION, checked live): 10..4294967295 |
| `dont_wait_for_ack` | no | `{"default": false, "type": "boolean"}` | - |

Result `frame`: [FrameSent](schema-FrameSent.md)

What it replaced (`previous`): `{"description": "a frame replaces no state: previous is null", "type": "null"}`

Example: a monitor interface

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, link_state, mgmt_frame_types (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `iface.send_frame`, args `{"frame": "d000eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee", "ifname": "wlan0"}`, allow `transmit`.

CLI: `python -m rtl8814au iface.send_frame --allow transmit --args '{"frame": "d000eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee", "ifname": "wlan0"}'`

Refused, nothing sent; the error envelope (abridged):

```json
{
  "error": {
    "code": "wrong_state",
    "hint": "a monitor interface sends frames by injection, another path: monitor.inject; or make the interface a station first with iface.set_type"
  },
  "ok": false,
  "op": "iface.send_frame"
}
```

Example: a station interface whose link is down

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, get_interface_channel, link_state, mgmt_frame_types (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `iface.send_frame`, args `{"frame": "d000eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee", "ifname": "wlan0"}`, allow `transmit`.

CLI: `python -m rtl8814au iface.send_frame --allow transmit --args '{"frame": "d000eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee", "ifname": "wlan0"}'`

Refused, nothing sent; the error envelope (abridged):

```json
{
  "error": {
    "code": "wrong_state",
    "hint": "bring it up first with link.set_state {\"ifname\": \"wlan0\", \"up\": true}, which is disruptive: allow it (CLI --allow disruptive, Python allow=['disruptive'], MCP \"allow\": [\"disruptive\"])"
  },
  "ok": false,
  "op": "iface.send_frame"
}
```

Example: a wait on a wiphy without off-channel transmit

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, get_interface_channel, link_state, mgmt_frame_types (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `iface.send_frame`, args `{"frame": "d000eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee", "ifname": "wlan0", "wait_ms": 20}`, allow `transmit`.

CLI: `python -m rtl8814au iface.send_frame --allow transmit --args '{"frame": "d000eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee", "ifname": "wlan0", "wait_ms": 20}'`

Refused, nothing sent; the error envelope (abridged):

```json
{
  "error": {
    "code": "unsupported",
    "hint": "omit wait_ms"
  },
  "ok": false,
  "op": "iface.send_frame"
}
```
