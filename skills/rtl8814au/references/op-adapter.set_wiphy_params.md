<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# adapter.set_wiphy_params

Set the wiphy parameters, as iw phy PHY set retry short N long N \| rts N\|off \| frag N\|off \| coverage N: one NL80211_CMD_SET_WIPHY with what is given, taken whole or refused whole, then the values in force read back (adapter.wiphy_params).

Parent skill: rtl8814au

Ranges are the driver's, never bounded here beyond the uAPI: it takes a retry limit of 1 to 63 transmissions and an RTS threshold up to 65535 bytes or off (EINVAL past them: invalid_argument), and fragments only at its maximum, 2346 bytes, or not at all: a smaller fragmentation threshold is EOPNOTSUPP (unsupported, naming frag_threshold), a larger one EINVAL; cfg80211 itself refuses a fragmentation threshold under 256 and rounds one down to even. It sets no coverage class (distance): EOPNOTSUPP, unsupported, naming coverage_class. A refusal changes nothing (nl80211 puts the old values back). A retry limit the driver's command thread cannot take (not running, or the device going away) is busy (EBUSY). previous is what was in force before, and changed says whether the values read back moved. Stated limits of this driver: the retry limits are the adapter's, one pair for every interface of it, and a limit set stays in force until the module reloads (no request brings back the driver's own default); with no limit set, an ad-hoc (IBSS) join programs the chip's retry limit 7 while the wiphy still reports 48; the limits and the RTS threshold reach the frames the driver sends for its interfaces, not injected frames, which carry their own (radiotap or per-frame); on a build with one wiphy for every interface (RTW_P2P_GROUP_INTERFACE=1) an interface added after an RTS threshold was set starts at the module's rtw_rts_thresh while the wiphy reports the value set. The RTS threshold adds RTS/CTS to a frame (MPDU) longer than it; ERP or HT protection and A-MPDU aggregation send RTS/CTS (or CTS-to-self) whatever the threshold is, off included.

| | |
|:---|:---|
| Safety | reversible |
| Privilege | CAP_NET_ADMIN |
| Idempotent | yes |
| Since | 1.5 |
| Conformance case | `adapter_set_wiphy_params` |
| Python | `Adapter(adapter).set_wiphy_params(*, retry_short=None, retry_long=None, rts_threshold=None, frag_threshold=None, coverage_class=None, dry_run=False, timeout_ms=None)` |
| Python, client | `client().adapter.set_wiphy_params(adapter, *, retry_short=None, retry_long=None, rts_threshold=None, frag_threshold=None, coverage_class=None, dry_run=False, timeout_ms=None)` |
| Tool | `rtl8814au_adapter_set_wiphy_params`; options: dry_run, timeout_ms |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_WIPHY", "NL80211_ATTR_WIPHY_RETRY_SHORT", "NL80211_ATTR_WIPHY_RETRY_LONG", "NL80211_ATTR_WIPHY_RTS_THRESHOLD", "NL80211_ATTR_WIPHY_FRAG_THRESHOLD", "NL80211_ATTR_WIPHY_COVERAGE_CLASS"], "cmd": "NL80211_CMD_SET_WIPHY"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_SPLIT_WIPHY_DUMP"], "cmd": "NL80211_CMD_GET_WIPHY"}` |
| Transport | sysfs `{"paths": ["/sys/class/ieee80211/*/device/driver/module"]}` |
| Requires | `{"api": ">=1.5"}` |
| Errors | `not_found`, `not_our_driver`, `permission`, `unsupported`, `invalid_argument`, `no_device`, `busy`, `timeout`, `drift`, `kernel`, `unavailable` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `adapter` | yes | [AdapterRef](schema-AdapterRef.md) | - |
| `retry_short` | no | `{"maximum": 255, "minimum": 1, "type": "integer", "x-policy": "what the nl80211 u8 carries and nl80211 takes (0 is EINVAL); the driver's own range is its answer"}` | set by the SDK (what the nl80211 u8 carries and nl80211 takes (0 is EINVAL); the driver's own range is its answer): 1..255 |
| `retry_long` | no | `{"maximum": 255, "minimum": 1, "type": "integer", "x-policy": "what the nl80211 u8 carries and nl80211 takes (0 is EINVAL); the driver's own range is its answer"}` | set by the SDK (what the nl80211 u8 carries and nl80211 takes (0 is EINVAL); the driver's own range is its answer): 1..255 |
| `rts_threshold` | no | [WiphyThreshold](schema-WiphyThreshold.md) | - |
| `frag_threshold` | no | [WiphyThreshold](schema-WiphyThreshold.md) | - |
| `coverage_class` | no | `{"maximum": 255, "minimum": 0, "type": "integer", "x-policy": "what the nl80211 u8 carries; the driver's answer is its own"}` | set by the SDK (what the nl80211 u8 carries; the driver's answer is its own): 0..255 |

Give at least one of `retry_short`, `retry_long`, `rts_threshold`, `frag_threshold`, `coverage_class`.

Result `wiphy_params`: [WiphyParams](schema-WiphyParams.md)

What it replaced (`previous`): `{"additionalProperties": false, "properties": {"coverage_class": {"type": ["integer", "null"]}, "frag_threshold": {"type": ["integer", "null"]}, "retry_long": {"type": ["integer", "null"]}, "retry_short": {"type": ["integer", "null"]}, "rts_threshold": {"type": ["integer", "null"]}}, "required": ["retry_short", "retry_long", "rts_threshold", "frag_threshold", "coverage_class"], "type": "object"}`

Example: a station's retry limits and RTS off

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, wiphy_params (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `adapter.set_wiphy_params`, args `{"adapter": "wlan0", "retry_long": 48, "retry_short": 48, "rts_threshold": "off"}`.

CLI: `python -m rtl8814au adapter.set_wiphy_params --args '{"adapter": "wlan0", "retry_long": 48, "retry_short": 48, "rts_threshold": "off"}'`

Its `result`:

```json
{
  "coverage_class": null,
  "frag_threshold": null,
  "phy": "phy0",
  "raw": {
    "coverage_class": null,
    "frag_threshold": 4294967295,
    "retry_long": 48,
    "retry_short": 48,
    "rts_threshold": 4294967295
  },
  "retry_long": 48,
  "retry_short": 48,
  "rts_threshold": null,
  "standing": "reported",
  "wiphy": 207
}
```
