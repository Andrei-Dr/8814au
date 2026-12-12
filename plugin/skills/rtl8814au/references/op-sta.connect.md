<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# sta.connect

Join a network through the wpa_supplicant running on an interface of this driver: add the network (ssid, the key management of its security, the passphrase, management frame protection, optionally a BSSID and a frequency), select it, and wait for wpa_supplicant to report the outcome. The result is the station state after it (as sta.status shows it).

Parent skill: rtl8814au

The keys and the handshakes stay in wpa_supplicant: the SDK sends control commands (ADD_NETWORK, SET_NETWORK, SELECT_NETWORK) and reads the daemon's events, and never starts, configures or saves the daemon (no SAVE_CONFIG: nothing reaches its configuration file). security: open (key_mgmt NONE), wpa2-psk (WPA-PSK, PMF optional), sae (SAE, PMF required), wpa2-psk+sae (both, PMF optional). The passphrase is a secret (x-secret): no answer, error, dry run, CLI output or tool call shows it ("<redacted>" stands for it), and the CLI reads it only from an environment variable. The network the op adds carries id_str rtl8814au, so sta.disconnect and a later sta.connect (in any process) remove only the networks the SDK added. SELECT_NETWORK disables the daemon's other networks in its memory (not in its file): they stay disabled until ENABLE_NETWORK or a daemon restart, and previous.enabled_networks names those that were enabled before (sta.disconnect does not enable them again: some may have been disabled on purpose). The outcome, the first of: connected; the passphrase refused (CTRL-EVENT-SSID-TEMP-DISABLED reason WRONG_KEY: invalid_argument); no such network in range (CTRL-EVENT-NETWORK-NOT-FOUND: not_found); the AP rejected the association or the authentication, or the daemon gave up for another reason (kernel); nothing before the op's timeout (timeout). Every failure removes the network the op added, even past the timeout, and the error's transport says which: reason (wrong_key, network_not_found, assoc_rejected, auth_rejected, auth_failed, no_outcome), the event, status_code where the AP gave one, removed. A failure after SELECT_NETWORK also leaves the daemon's networks enabled as it found them: after REMOVE_NETWORK it sends ENABLE_NETWORK for each id previous.enabled_networks would name (best effort, even past the timeout), and the transport lists them in restored, and in restore_failed those the daemon answered FAIL or did not answer (the error's code stays the attempt's). Already connected to the same SSID with the same key management (and BSSID and frequency when given): changed false and nothing sent, with a warning (the daemon never shows a passphrase, so it is not compared).

| | |
|:---|:---|
| Safety | disruptive |
| Privilege | CAP_NET_ADMIN |
| Idempotent | yes |
| Since | 1.0 |
| Conformance case | `sta_connect` |
| Python | `Interface(ifname).sta.connect(ssid, security, *, passphrase=None, bssid=None, freq=None, ctrl_dir='/run/wpa_supplicant', dry_run=False, allow=(), timeout_ms=None)` |
| Python, client | `client().sta.connect(ifname, ssid, security, *, passphrase=None, bssid=None, freq=None, ctrl_dir='/run/wpa_supplicant', dry_run=False, allow=(), timeout_ms=None)` |
| Tool | `rtl8814au_sta_connect`; options: dry_run, allow, timeout_ms |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_IFINDEX"], "cmd": "NL80211_CMD_GET_INTERFACE"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_SPLIT_WIPHY_DUMP"], "cmd": "NL80211_CMD_GET_WIPHY"}` |
| Transport | sysfs `{"paths": ["/sys/class/ieee80211/*/device/driver/module"]}` |
| Transport | wpa_ctrl `{"paths": ["CTRL_DIR/IFNAME"], "requests": ["STATUS", "LIST_NETWORKS", "GET_NETWORK", "ATTACH", "ADD_NETWORK", "SET_NETWORK", "SELECT_NETWORK", "ENABLE_NETWORK", "REMOVE_NETWORK", "DETACH"]}` |
| Errors | `not_found`, `not_our_driver`, `permission`, `invalid_argument`, `no_device`, `timeout`, `drift`, `kernel`, `unavailable` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `ifname` | yes | [Ifname](schema-Ifname.md) | - |
| `ssid` | yes | `{"type": "string"}` | - |
| `security` | yes | [StaSecurity](schema-StaSecurity.md) | set by the SDK (the security setups sta.connect builds a wpa_supplicant network for): one of "open", "wpa2-psk", "sae", "wpa2-psk+sae" |
| `passphrase` | no | [Passphrase](schema-Passphrase.md) | - |
| `bssid` | no | [Bssid](schema-Bssid.md) | - |
| `freq` | no | `{"description": "MHz", "type": "integer"}` | - |
| `ctrl_dir` | no | `{"$ref": "#/components/schemas/CtrlDir", "default": "/run/wpa_supplicant"}` | - |

Result `station`: [StaStatus](schema-StaStatus.md)

What it replaced (`previous`): `{"additionalProperties": false, "properties": {"bssid": {"type": ["string", "null"]}, "enabled_networks": {"description": "the ids of the daemon's own networks (not the SDK's) that were enabled before the op: SELECT_NETWORK leaves them disabled", "items": {"minimum": 0, "type": "integer"}, "type": "array"}, "network_id": {"type": ["integer", "null"]}, "ours": {"type": "boolean"}, "ssid": {"type": ["string", "null"]}, "wpa_state": {"type": "string"}}, "required": ["wpa_state", "ssid", "bssid", "network_id", "ours", "enabled_networks"], "type": "object"}`

Example: join a WPA2 network

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, wpa_ctrl (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `sta.connect`, args `{"ifname": "wlan0", "passphrase": "example passphrase", "security": "wpa2-psk", "ssid": "example-net"}`, allow `disruptive`.

CLI: `python -m rtl8814au sta.connect --allow disruptive --args '{"ifname": "wlan0", "passphrase": "example passphrase", "security": "wpa2-psk", "ssid": "example-net"}'`

Its `result`:

```json
{
  "bssid": "02:00:00:00:00:a1",
  "freq": 2437,
  "group_cipher": "CCMP",
  "ifname": "wlan0",
  "ip_address": "192.0.2.10",
  "key_mgmt": "WPA2-PSK",
  "network_id": 0,
  "ours": true,
  "pairwise_cipher": "CCMP",
  "ssid": "example-net",
  "wpa_state": "COMPLETED"
}
```

Example: the network refuses the passphrase

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, wpa_ctrl (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `sta.connect`, args `{"ifname": "wlan0", "passphrase": "not the passphrase", "security": "wpa2-psk", "ssid": "example-net"}`, allow `disruptive`.

CLI: `python -m rtl8814au sta.connect --allow disruptive --args '{"ifname": "wlan0", "passphrase": "not the passphrase", "security": "wpa2-psk", "ssid": "example-net"}'`

Refused, nothing sent; the error envelope (abridged):

```json
{
  "error": {
    "code": "invalid_argument",
    "hint": "give the network's passphrase"
  },
  "ok": false,
  "op": "sta.connect"
}
```
