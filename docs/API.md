<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->

# rtl8814au control API 1.0

The low-level operations of the rtl8814au driver (this repository) as one catalog: generic nl80211, rtnetlink, ethtool, sysfs and AF_PACKET calls, each with what it needs from the loaded module (x-requires), its privilege, its safety class and its conformance case. The Python package rtl8814au implements exactly these methods (rule C4); every call returns the envelope of x-envelope. Hand-written; rule C3 keeps it closed over the generated facts of api/.

Every op is reached the same way: `rtl8814au.call(op, args)` in Python, `python -m rtl8814au <op>` on the command line,
or a tool exported for an LLM harness. AGENTS.md says how to use them; this file is the reference.

## Envelope

- ok: `{ok: true, op, api: {sdk, driver}, result, changed (set ops), previous (set ops), warnings: []}`
- error: `{ok: false, op, api, error: {code, errno, errno_name, extack, message, hint, retryable, transport}}`

## Error codes

| Code | Meaning | What to do | Usually retryable |
|:---|:---|:---|:---|
| `not_found` | the interface, adapter or name does not exist | Run iface.list or adapter.list and use a name they return; names change when an adapter is replugged. | no |
| `not_our_driver` | the interface or wiphy is not bound to this driver (the module api/params.json names) | Use an interface of this driver (iface.list lists only those); the SDK does not manage other drivers' adapters. | no |
| `permission` | the process lacks the capability the error names | Run with the capability the error names (the op's x-privilege; driver.doctor shows what this process has). | no |
| `unsupported` | the op cannot run here: a requirement (x-requires) does not hold for the loaded module, the host is not Linux, or this SDK build lacks the op (nothing was sent); or the kernel answered EOPNOTSUPP (errno set: the request was sent and refused) | Do not retry unchanged. The message names what is missing; ops.list and monitor.profile show what the loaded module and this build offer. Off Linux, run on the adapter's Linux host. | no |
| `invalid_argument` | an argument fails its schema or the op's rules (also a command-line usage error), or the kernel answered EINVAL (extack attached) | Fix the argument the message or extack names (the op's parameter schemas are in docs/API.md). Do not retry unchanged. | no |
| `busy` | the kernel answered EBUSY, or the SDK saw beforehand that it would (one monitor vif more than the build takes per adapter: api/nl80211.json monitor_vif) | The adapter is in a state that refuses this (it has every monitor vif the build takes, or another program holds it); change that state (iface.del for a vif), then call again. | no |
| `no_device` | the device went away (ENODEV) | The adapter or interface went away (unplugged, module reloaded). Run adapter.list again before any other call. | no |
| `timeout` | the op did not finish within its timeout | Read the state back before retrying; writes are idempotent, so repeating the call is safe. | yes |
| `drift` | strict mode: the module's API MAJOR differs from the SDK's, writes refused | The module was built from another API major than this SDK. Use the SDK from the module's source tree; reads still work. | no |
| `kernel` | any other errno, including EPERM after the privilege check passed (the driver refused); errno and errno_name say which | An errno the SDK does not classify; errno, errno_name and extack say which. Report it with the output of driver.identity. | no |
| `wrong_state` | the interface's live state does not meet the op's x-preconditions; nothing was sent; the hint names the op that fixes it | Nothing was sent. Run the op this error's own hint names (the fixed_by of the op's x-preconditions, such as iface.set_type), then repeat the call. | no |

## Operations

| Op | Python | Safety | Privilege | Idempotent | Since | Summary |
|:---|:---|:---|:---|:---|:---|:---|
| `driver.identity` | `client().driver.identity` | read | none | yes | 1.0 | Which module is loaded and which manifest it was built from: version, srcversion, rtw_api, kernel release, and per adapter its USB identity. |
| `driver.doctor` | `client().driver.doctor` | read | none | yes | 1.0 | What this process can do here: its capabilities, the module, the pyroute2 in use, and for each op whether it may run or why not. |
| `ops.list` | `client().ops.list` | read | none | yes | 1.0 | Every op of this catalog with its safety class, privilege and, against the loaded module and this process, available true or the reason it is not. |
| `manifest.get` | `client().manifest.get` | read | none | yes | 1.0 | The manifest the SDK carries: its API id and versions, or one of its files (params, counters, nl80211, radiotap, catalog). |
| `adapter.list` | `client().adapter.list` | read | none | yes | 1.0 | The wiphys bound to this driver, each with its interfaces; wiphys of other drivers are counted, not described. |
| `adapter.capabilities` | `Adapter.capabilities` | read | none | yes | 1.0 | What the loaded module tells cfg80211 about one adapter (split wiphy dump): interface types, commands, ciphers, feature flags, bands and channels, combinations, limits. |
| `iface.list` | `Adapter.iface.list` | read | none | yes | 1.0 | The network interfaces of this driver's adapters: name, index, wiphy, type, MAC. |
| `iface.info` | `Interface.info` | read | none | yes | 1.0 | One interface: type, MAC, operating frequency and width, TX power level, link state. |
| `counters.read` | `Interface.counters.read` | read | none | yes | 1.0 | The driver's ethtool -S counters of an interface, each with kind, scope, unit and domain from the manifest, and the epoch they count in. |
| `params.read` | `client().params.read` | read | none | yes | 1.0 | The module parameters of the loaded module as /sys/module/MODULE/parameters shows them, with type, perm, live, read_after_load, default and text from the manifest. |
| `monitor.profile` | `Monitor.profile` | read | none | yes | 1.0 | The capture profile of an interface: which monitor flags the driver honors, which are active, and which radiotap fields this build always, sometimes and never delivers on receive, and honors on injection. |
| `monitor.sample` | `Monitor.sample` | read | CAP_NET_RAW | yes | 1.0 | Read a bounded number of frames from a monitor interface and return each one's radiotap fields as parsed against the manifest, with the kernel's receive timestamp; the raw header and 802.11 bytes on request; a capture report says how the capture ended, what the kernel stored and dropped, and which engine ran. |
| `monitor.capture` | pending | read | CAP_NET_RAW | no | 1.0 | Capture frames from a monitor interface into a new pcap or pcapng file until a bound is reached (a duration, a frame count or a file size; at least one is required), and return what was written with the capture report. The frames go from the kernel's ring to the file unparsed; a pcapng file names the module that captured it (rtw_api, srcversion, capture profile) in its interface block. |
| `link.set_state` | `Interface.link.set_state` | disruptive | CAP_NET_ADMIN | yes | 1.0 | Bring an interface up or down (rtnetlink, as ip link set up/down). |
| `iface.set_type` | `Interface.set_type` | disruptive | CAP_NET_ADMIN | yes | 1.0 | Change an interface's type (station, monitor, ap, adhoc), as iw dev IF set type. A type change to monitor starts with no monitor flags. |
| `iface.set_monitor_flags` | `Interface.set_monitor_flags` | reversible | CAP_NET_ADMIN | yes | 1.0 | Set the monitor flags of a monitor interface, as iw dev IF set monitor FLAGS: the flags given replace the old ones ([] clears them). v1 offers fcsfail only, the one flag this driver reads; it is refused (nothing sent) on a module that does not read it, and so is any request on the monitor vif of such a module (its driver would apply it to the adapter's interface). |
| `iface.set_channel` | `Interface.set_channel` | reversible | CAP_NET_ADMIN | yes | 1.0 | Tune a monitor interface: frequency in MHz, width in MHz and, where the frequency alone does not say it, the center frequency; the frequencies and widths this adapter offers now are in adapter.capabilities, and any other is refused before sending (a disabled channel with wrong_state). The result is the channel read back from the driver. |
| `iface.add_monitor` | `Adapter.iface.add_monitor` | reversible | CAP_NET_ADMIN | yes | 1.0 | Add a monitor vif on an adapter, as iw dev IF interface add NAME type monitor [flags]. One more vif than the driver takes per adapter (api/nl80211.json monitor_vif) is busy: refused before sending on a module this manifest describes, by the kernel on any other. |
| `iface.del` | `Interface.del_` | disruptive | CAP_NET_ADMIN | yes | 1.0 | Delete a virtual interface (a monitor vif), as iw dev IF del. Deleting one that is not there reports changed false. |

### driver.identity

Which module is loaded and which manifest it was built from: version, srcversion, rtw_api, kernel release, and per adapter its USB identity.

| | |
|:---|:---|
| Safety | read |
| Privilege | none |
| Idempotent | yes |
| Since | 1.0 |
| Conformance case | `driver_identity` |
| Python | `client().driver.identity(*, timeout_ms=None)` |
| Tool | `rtl8814au_driver_identity`; options: timeout_ms |
| Transport | sysfs `{"paths": ["/sys/module/MODULE/{version,srcversion,parameters/rtw_api}", "/sys/class/ieee80211/*/device", "/sys/class/ieee80211/*/device/driver/module", "/sys/class/ieee80211/*/device/../idVendor", "/sys/class/ieee80211/*/device/../idProduct", "/sys/class/ieee80211/*/device/../bcdDevice", "/sys/class/ieee80211/*/device/../speed", "/sys/class/ieee80211/*/device/../busnum", "/sys/class/ieee80211/*/device/../devnum"]}` |
| Transport | procfs `{"paths": ["/proc/sys/kernel/osrelease"]}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_SPLIT_WIPHY_DUMP"], "cmd": "NL80211_CMD_GET_WIPHY"}` |
| Errors | `unsupported`, `invalid_argument`, `no_device`, `timeout`, `kernel` |

Parameters: none.

Result `identity`: [Identity](#identity)

Example: the module, loaded

Generated by python/tests/catalog_examples.py from the recordings get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files (python/tests/owed.json). One adapter's answer: yours reports its own.

```sh
python -m rtl8814au driver.identity
```

Its `result`:

```json
{
  "adapters": [
    {
      "chip_cut": null,
      "firmware": null,
      "phy": "phy0",
      "usb": {
        "bcd_device": "0000",
        "busnum": 2,
        "devnum": 3,
        "id_product": "8813",
        "id_vendor": "0bda",
        "speed_mbps": 5000
      },
      "wiphy": 85
    }
  ],
  "capture_engine": {
    "c_extension": "absent",
    "c_extension_version": null,
    "harvest": "python",
    "parser": "python",
    "writer": "python"
  },
  "kernel": "6.1.21+",
  "match": "exact",
  "module": {
    "loaded": true,
    "rtw_api": "1.0+499a6a11d726",
    "srcversion": "0123456789ABCDEF0123456",
    "version": "v5.8.5.1_35583.20191029"
  }
}
```

### driver.doctor

What this process can do here: its capabilities, the module, the pyroute2 in use, and for each op whether it may run or why not.

| | |
|:---|:---|
| Safety | read |
| Privilege | none |
| Idempotent | yes |
| Since | 1.0 |
| Conformance case | `driver_doctor` |
| Python | `client().driver.doctor(*, timeout_ms=None)` |
| Tool | `rtl8814au_driver_doctor`; options: timeout_ms |
| Transport | local |
| Transport | sysfs `{"paths": ["/sys/module/MODULE", "/sys/class/ieee80211/*/device/driver/module"]}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_SPLIT_WIPHY_DUMP"], "cmd": "NL80211_CMD_GET_WIPHY"}` |
| Transport | procfs `{"paths": ["/proc/self/status"]}` |
| Errors | `unsupported`, `invalid_argument`, `no_device`, `timeout`, `kernel` |

Parameters: none.

Result `doctor`: [Doctor](#doctor)

Example: a process without privileges

Generated by python/tests/catalog_examples.py from the recordings get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files (python/tests/owed.json). One adapter's answer: yours reports its own.

```sh
python -m rtl8814au driver.doctor
```

Its `result`:

```json
{
  "capabilities": {
    "CAP_NET_ADMIN": false,
    "CAP_NET_RAW": false
  },
  "module": {
    "loaded": true,
    "match": "exact",
    "rtw_api": "1.0+499a6a11d726"
  },
  "ops": {
    "adapter.capabilities": {
      "may_run": true,
      "reason": null
    },
    "adapter.list": {
      "may_run": true,
      "reason": null
    },
    "counters.read": {
      "may_run": true,
      "reason": null
    },
    "driver.doctor": {
      "may_run": true,
      "reason": null
    },
    "driver.identity": {
      "may_run": true,
      "reason": null
    },
    "iface.add_monitor": {
      "may_run": false,
      "reason": "this process lacks CAP_NET_ADMIN"
    },
    "iface.del": {
      "may_run": false,
      "reason": "this process lacks CAP_NET_ADMIN"
    },
    "iface.info": {
      "may_run": true,
      "reason": null
    },
    "iface.list": {
      "may_run": true,
      "reason": null
    },
    "iface.set_channel": {
      "may_run": false,
      "reason": "this process lacks CAP_NET_ADMIN"
    },
    "iface.set_monitor_flags": {
      "may_run": false,
      "reason": "this process lacks CAP_NET_ADMIN"
    },
    "iface.set_type": {
      "may_run": false,
      "reason": "this process lacks CAP_NET_ADMIN"
    },
    "link.set_state": {
      "may_run": false,
      "reason": "this process lacks CAP_NET_ADMIN"
    },
    "manifest.get": {
      "may_run": true,
      "reason": null
    },
    "monitor.capture": {
      "may_run": false,
      "reason": "not implemented in this SDK build: the catalog lists it ahead of its code (api/pending.json); nothing was sent"
    },
    "monitor.profile": {
      "may_run": true,
      "reason": null
    },
    "monitor.sample": {
      "may_run": false,
      "reason": "this process lacks CAP_NET_RAW"
    },
    "ops.list": {
      "may_run": true,
      "reason": null
    },
    "params.read": {
      "may_run": true,
      "reason": null
    }
  },
  "problems": [
    "this process lacks CAP_NET_ADMIN: the ops that need it are refused (run them with it, or as root)",
    "this process lacks CAP_NET_RAW: the ops that need it are refused (run them with it, or as root)"
  ]
}
```

### ops.list

Every op of this catalog with its safety class, privilege and, against the loaded module and this process, available true or the reason it is not.

| | |
|:---|:---|
| Safety | read |
| Privilege | none |
| Idempotent | yes |
| Since | 1.0 |
| Conformance case | `ops_list` |
| Python | `client().ops.list(*, available_only=False, safety=None, timeout_ms=None)` |
| Tool | `rtl8814au_ops_list`; options: timeout_ms |
| Transport | local |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_SPLIT_WIPHY_DUMP"], "cmd": "NL80211_CMD_GET_WIPHY"}` |
| Transport | sysfs `{"paths": ["/sys/class/ieee80211/*/device/driver/module"]}` |
| Errors | `unsupported`, `invalid_argument`, `no_device`, `timeout`, `kernel` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `available_only` | no | `{"default": false, "type": "boolean"}` | - |
| `safety` | no | [Safety](#safety) | set by the SDK (the SDK's safety classes): one of "read", "reversible", "disruptive", "transmit", "persistent" |

Result `ops`: [OpsList](#opslist)

Example: the read ops, for a process without privileges

Generated by python/tests/catalog_examples.py from the recordings get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files (python/tests/owed.json). One adapter's answer: yours reports its own.

```sh
python -m rtl8814au ops.list --args '{"safety": "read"}'
```

Its `result`:

```json
{
  "ops": [
    {
      "available": true,
      "name": "driver.identity",
      "privilege": "none",
      "reason": null,
      "safety": "read",
      "summary": "Which module is loaded and which manifest it was built from: version, srcversion, rtw_api, kernel release, and per adapter its USB identity."
    },
    {
      "available": true,
      "name": "driver.doctor",
      "privilege": "none",
      "reason": null,
      "safety": "read",
      "summary": "What this process can do here: its capabilities, the module, the pyroute2 in use, and for each op whether it may run or why not."
    },
    {
      "available": true,
      "name": "ops.list",
      "privilege": "none",
      "reason": null,
      "safety": "read",
      "summary": "Every op of this catalog with its safety class, privilege and, against the loaded module and this process, available true or the reason it is not."
    },
    {
      "available": true,
      "name": "manifest.get",
      "privilege": "none",
      "reason": null,
      "safety": "read",
      "summary": "The manifest the SDK carries: its API id and versions, or one of its files (params, counters, nl80211, radiotap, catalog)."
    },
    {
      "available": true,
      "name": "adapter.list",
      "privilege": "none",
      "reason": null,
      "safety": "read",
      "summary": "The wiphys bound to this driver, each with its interfaces; wiphys of other drivers are counted, not described."
    },
    {
      "available": true,
      "name": "adapter.capabilities",
      "privilege": "none",
      "reason": null,
      "safety": "read",
      "summary": "What the loaded module tells cfg80211 about one adapter (split wiphy dump): interface types, commands, ciphers, feature flags, bands and channels, combinations, limits."
    },
    {
      "available": true,
      "name": "iface.list",
      "privilege": "none",
      "reason": null,
      "safety": "read",
      "summary": "The network interfaces of this driver's adapters: name, index, wiphy, type, MAC."
    },
    {
      "available": true,
      "name": "iface.info",
      "privilege": "none",
      "reason": null,
      "safety": "read",
      "summary": "One interface: type, MAC, operating frequency and width, TX power level, link state."
    },
    {
      "available": true,
      "name": "counters.read",
      "privilege": "none",
      "reason": null,
      "safety": "read",
      "summary": "The driver's ethtool -S counters of an interface, each with kind, scope, unit and domain from the manifest, and the epoch they count in."
    },
    {
      "available": true,
      "name": "params.read",
      "privilege": "none",
      "reason": null,
      "safety": "read",
      "summary": "The module parameters of the loaded module as /sys/module/MODULE/parameters shows them, with type, perm, live, read_after_load, default and text from the manifest."
    },
    {
      "available": true,
      "name": "monitor.profile",
      "privilege": "none",
      "reason": null,
      "safety": "read",
      "summary": "The capture profile of an interface: which monitor flags the driver honors, which are active, and which radiotap fields this build always, sometimes and never delivers on receive, and honors on injection."
    },
    {
      "available": false,
      "name": "monitor.sample",
      "privilege": "CAP_NET_RAW",
      "reason": "this process lacks CAP_NET_RAW",
      "safety": "read",
      "summary": "Read a bounded number of frames from a monitor interface and return each one's radiotap fields as parsed against the manifest, with the kernel's receive timestamp; the raw header and 802.11 bytes on request; a capture report says how the capture ended, what the kernel stored and dropped, and which engine ran."
    },
    {
      "available": false,
      "name": "monitor.capture",
      "privilege": "CAP_NET_RAW",
      "reason": "not implemented in this SDK build: the catalog lists it ahead of its code (api/pending.json); nothing was sent",
      "safety": "read",
      "summary": "Capture frames from a monitor interface into a new pcap or pcapng file until a bound is reached (a duration, a frame count or a file size; at least one is required), and return what was written with the capture report. The frames go from the kernel's ring to the file unparsed; a pcapng file names the module that captured it (rtw_api, srcversion, capture profile) in its interface block."
    }
  ]
}
```

### manifest.get

The manifest the SDK carries: its API id and versions, or one of its files (params, counters, nl80211, radiotap, catalog).

| | |
|:---|:---|
| Safety | read |
| Privilege | none |
| Idempotent | yes |
| Since | 1.0 |
| Conformance case | `manifest_get` |
| Python | `client().manifest.get(*, part='versions', timeout_ms=None)` |
| Tool | `rtl8814au_manifest_get`; options: timeout_ms |
| Transport | local |
| Errors | `invalid_argument`, `timeout` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `part` | no | `{"default": "versions", "enum": ["versions", "params", "counters", "nl80211", "radiotap", "catalog"], "x-policy": "the manifest's own parts"}` | set by the SDK (the manifest's own parts): one of "versions", "params", "counters", "nl80211", "radiotap", "catalog" |

Result `manifest`: `{"type": "object"}`

Example: the versions

Generated by python/tests/catalog_examples.py from no kernel answer; modeled, not yet recorded: files (python/tests/owed.json). One adapter's answer: yours reports its own.

```sh
python -m rtl8814au manifest.get
```

Its `result`:

```json
{
  "catalog": "1.0",
  "major": 1,
  "minor": 0,
  "package": "1.0.0.dev0",
  "rtw_api": "1.0+499a6a11d726"
}
```

### adapter.list

The wiphys bound to this driver, each with its interfaces; wiphys of other drivers are counted, not described.

| | |
|:---|:---|
| Safety | read |
| Privilege | none |
| Idempotent | yes |
| Since | 1.0 |
| Conformance case | `adapter_list` |
| Python | `client().adapter.list(*, timeout_ms=None)` |
| Tool | `rtl8814au_adapter_list`; options: timeout_ms |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_SPLIT_WIPHY_DUMP"], "cmd": "NL80211_CMD_GET_WIPHY"}` |
| Transport | nl80211 `{"attrs": [], "cmd": "NL80211_CMD_GET_INTERFACE"}` |
| Transport | sysfs `{"paths": ["/sys/class/ieee80211/*/device/driver", "/sys/class/ieee80211/*/device/driver/module"]}` |
| Errors | `permission`, `unsupported`, `invalid_argument`, `no_device`, `timeout`, `kernel` |

Parameters: none.

Result `adapters`: [AdapterList](#adapterlist)

Example: an adapter of this driver beside one of another

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, foreign_wiphy (python/tests/owed.json). One adapter's answer: yours reports its own.

```sh
python -m rtl8814au adapter.list
```

Its `result`:

```json
{
  "adapters": [
    {
      "interfaces": [
        "wlan0"
      ],
      "phy": "phy0",
      "wiphy": 85
    }
  ],
  "other_drivers": 1
}
```

### adapter.capabilities

What the loaded module tells cfg80211 about one adapter (split wiphy dump): interface types, commands, ciphers, feature flags, bands and channels, combinations, limits.

| | |
|:---|:---|
| Safety | read |
| Privilege | none |
| Idempotent | yes |
| Since | 1.0 |
| Conformance case | `adapter_capabilities` |
| Python | `Adapter(adapter).capabilities(*, timeout_ms=None)` |
| Python, client | `client().adapter.capabilities(adapter, *, timeout_ms=None)` |
| Tool | `rtl8814au_adapter_capabilities`; options: timeout_ms |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_WIPHY", "NL80211_ATTR_SPLIT_WIPHY_DUMP"], "cmd": "NL80211_CMD_GET_WIPHY"}` |
| Transport | nl80211 `{"attrs": [], "cmd": "NL80211_CMD_GET_PROTOCOL_FEATURES"}` |
| Transport | sysfs `{"paths": ["/sys/class/ieee80211/*/device/driver/module"]}` |
| Errors | `not_found`, `not_our_driver`, `unsupported`, `invalid_argument`, `no_device`, `timeout`, `kernel` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `adapter` | yes | [AdapterRef](#adapterref) | - |

Result `capabilities`: [Capabilities](#capabilities)

Example: what the adapter offers now

Generated by python/tests/catalog_examples.py from the recordings get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files (python/tests/owed.json). One adapter's answer: yours reports its own.

```sh
python -m rtl8814au adapter.capabilities --args '{"adapter": "phy0"}'
```

Its `result`:

```json
{
  "bands": {
    "2ghz": {
      "disabled": [],
      "flags": {},
      "freqs": [
        2412,
        2417,
        2422,
        2427,
        2432,
        2437,
        2442,
        2447,
        2452,
        2457,
        2462,
        2467,
        2472,
        2484
      ],
      "widths": [
        20,
        40
      ]
    },
    "5ghz": {
      "disabled": [],
      "flags": {},
      "freqs": [
        5180,
        5200,
        5220,
        5240,
        5260,
        5280,
        5300,
        5320,
        5500,
        5520,
        5540,
        5560,
        5580,
        5600,
        5620,
        5640,
        5660,
        5680,
        5700,
        5720,
        5745,
        5765,
        5785,
        5805,
        5825,
        5845,
        5865,
        5885
      ],
      "widths": [
        20,
        40,
        80
      ]
    }
  },
  "ciphers": [
    "WEP40",
    "WEP104",
    "TKIP",
    "CCMP",
    "AES_CMAC"
  ],
  "commands": [
    "NL80211_CMD_CONNECT",
    "NL80211_CMD_DEL_PMKSA",
    "NL80211_CMD_DISCONNECT",
    "NL80211_CMD_FLUSH_PMKSA",
    "NL80211_CMD_FRAME",
    "NL80211_CMD_JOIN_IBSS",
    "NL80211_CMD_NEW_INTERFACE",
    "NL80211_CMD_NEW_KEY",
    "NL80211_CMD_NEW_STATION",
    "NL80211_CMD_REMAIN_ON_CHANNEL",
    "NL80211_CMD_SET_BSS",
    "NL80211_CMD_SET_CHANNEL",
    "NL80211_CMD_SET_INTERFACE",
    "NL80211_CMD_SET_PMKSA",
    "NL80211_CMD_SET_WIPHY_NETNS",
    "NL80211_CMD_START_AP"
  ],
  "features": [
    "SAE",
    "SCAN_FLUSH",
    "ADVERTISE_CHAN_LIMITS"
  ],
  "iftypes": [
    "adhoc",
    "station",
    "ap",
    "monitor",
    "p2p_client",
    "p2p_go"
  ],
  "phy": "phy0",
  "software_iftypes": [
    "monitor"
  ],
  "wiphy": 85
}
```

### iface.list

The network interfaces of this driver's adapters: name, index, wiphy, type, MAC.

| | |
|:---|:---|
| Safety | read |
| Privilege | none |
| Idempotent | yes |
| Since | 1.0 |
| Conformance case | `iface_list` |
| Python | `Adapter(adapter).iface.list(*, timeout_ms=None)` |
| Python, client | `client().iface.list(*, adapter=None, timeout_ms=None)` |
| Tool | `rtl8814au_iface_list`; options: timeout_ms |
| Transport | nl80211 `{"attrs": [], "cmd": "NL80211_CMD_GET_INTERFACE"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_SPLIT_WIPHY_DUMP"], "cmd": "NL80211_CMD_GET_WIPHY"}` |
| Transport | sysfs `{"paths": ["/sys/class/ieee80211/*/device/driver/module"]}` |
| Errors | `not_found`, `not_our_driver`, `unsupported`, `invalid_argument`, `no_device`, `timeout`, `kernel` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `adapter` | no | [AdapterRef](#adapterref) | - |

Result `interfaces`: [IfaceList](#ifacelist)

Example: the adapter's interface

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files (python/tests/owed.json). One adapter's answer: yours reports its own.

```sh
python -m rtl8814au iface.list
```

Its `result`:

```json
{
  "interfaces": [
    {
      "ifindex": 152,
      "ifname": "wlan0",
      "iftype": "monitor",
      "mac": "02:00:00:00:00:01",
      "wiphy": 85
    }
  ]
}
```

### iface.info

One interface: type, MAC, operating frequency and width, TX power level, link state.

| | |
|:---|:---|
| Safety | read |
| Privilege | none |
| Idempotent | yes |
| Since | 1.0 |
| Conformance case | `iface_info` |
| Python | `Interface(ifname).info(*, timeout_ms=None)` |
| Python, client | `client().iface.info(ifname, *, timeout_ms=None)` |
| Tool | `rtl8814au_iface_info`; options: timeout_ms |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_IFINDEX"], "cmd": "NL80211_CMD_GET_INTERFACE"}` |
| Transport | rtnetlink |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_SPLIT_WIPHY_DUMP"], "cmd": "NL80211_CMD_GET_WIPHY"}` |
| Transport | sysfs `{"paths": ["/sys/class/ieee80211/*/device/driver/module"]}` |
| Errors | `not_found`, `not_our_driver`, `unsupported`, `invalid_argument`, `no_device`, `timeout`, `kernel` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `ifname` | yes | [Ifname](#ifname) | - |

Result `interface`: [IfaceInfo](#ifaceinfo)

Example: a monitor interface

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, get_interface_by_ifindex, link_state (python/tests/owed.json). One adapter's answer: yours reports its own.

```sh
python -m rtl8814au iface.info --args '{"ifname": "wlan0"}'
```

Its `result`:

```json
{
  "center_freq1": 2437,
  "freq": 2437,
  "ifindex": 152,
  "ifname": "wlan0",
  "iftype": "monitor",
  "mac": "02:00:00:00:00:01",
  "tx_power_mbm": 1800,
  "up": true,
  "width": "20_noht",
  "wiphy": 85
}
```

### counters.read

The driver's ethtool -S counters of an interface, each with kind, scope, unit and domain from the manifest, and the epoch they count in.

| | |
|:---|:---|
| Safety | read |
| Privilege | none |
| Idempotent | yes |
| Since | 1.0 |
| Conformance case | `counters_read` |
| Python | `Interface(ifname).counters.read(*, names=None, domain=None, timeout_ms=None)` |
| Python, client | `client().counters.read(ifname, *, names=None, domain=None, timeout_ms=None)` |
| Tool | `rtl8814au_counters_read`; options: timeout_ms |
| Transport | ethtool `{"requests": ["ETHTOOL_GDRVINFO", "ETHTOOL_GSSET_INFO", "ETHTOOL_GSTRINGS", "ETHTOOL_GSTATS"]}` |
| Transport | sysfs `{"paths": ["/sys/module/MODULE/srcversion", "/sys/class/ieee80211/*/device/driver/module", "/sys/class/ieee80211/*/device/../devnum"]}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_IFINDEX"], "cmd": "NL80211_CMD_GET_INTERFACE"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_SPLIT_WIPHY_DUMP"], "cmd": "NL80211_CMD_GET_WIPHY"}` |
| Transport | procfs `{"paths": ["/proc/sys/kernel/random/boot_id"]}` |
| Errors | `not_found`, `not_our_driver`, `unsupported`, `invalid_argument`, `no_device`, `timeout`, `kernel` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `ifname` | yes | [Ifname](#ifname) | - |
| `names` | no | `{"items": {"type": "string"}, "type": "array"}` | - |
| `domain` | no | `{"type": "string", "x-live": "a domain api/counters.json labels a counter with (the driver's stat table); counters.read refuses any other"}` | valid values: a domain api/counters.json labels a counter with (the driver's stat table); counters.read refuses any other |

Result `counters`: [Counters](#counters)

Example: the counters of an interface

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: ethtool_values, files (python/tests/owed.json). One adapter's answer: yours reports its own.

```sh
python -m rtl8814au counters.read --args '{"ifname": "wlan0"}'
```

Its `result`:

```json
{
  "counters": [
    {
      "domain": null,
      "kind": null,
      "name": "rx_drop_agg_chain",
      "scope": null,
      "unit": null,
      "value": 1
    },
    {
      "domain": null,
      "kind": null,
      "name": "rx_skip_crc_err",
      "scope": null,
      "unit": null,
      "value": 2
    },
    {
      "domain": null,
      "kind": null,
      "name": "tx_acked",
      "scope": null,
      "unit": null,
      "value": 3
    }
  ],
  "epoch": {
    "boot_id": "00000000-0000-4000-8000-000000000000",
    "ifindex": 152,
    "rtw_api": "1.0+499a6a11d726",
    "srcversion": "0123456789ABCDEF0123456",
    "usb_devnum": 3
  },
  "labeled": true,
  "read_from": "wlan0"
}
```

### params.read

The module parameters of the loaded module as /sys/module/MODULE/parameters shows them, with type, perm, live, read_after_load, default and text from the manifest.

| | |
|:---|:---|
| Safety | read |
| Privilege | none |
| Idempotent | yes |
| Since | 1.0 |
| Conformance case | `params_read` |
| Python | `client().params.read(*, names=None, timeout_ms=None)` |
| Tool | `rtl8814au_params_read`; options: timeout_ms |
| Transport | sysfs `{"paths": ["/sys/module/MODULE/parameters/*", "/sys/module/MODULE/parameters"]}` |
| Errors | `not_found`, `invalid_argument`, `timeout`, `kernel` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `names` | no | `{"items": {"type": "string"}, "type": "array"}` | - |

Result `params`: [Params](#params)

Example: one parameter

Generated by python/tests/catalog_examples.py from no kernel answer; modeled, not yet recorded: files (python/tests/owed.json). One adapter's answer: yours reports its own.

```sh
python -m rtl8814au params.read --args '{"names": ["rtw_inject_hold_us"]}'
```

Its `result`:

```json
{
  "labeled": true,
  "params": [
    {
      "default": "0",
      "live": true,
      "name": "rtw_inject_hold_us",
      "perm": "0644",
      "read_after_load": true,
      "text": "Monitor injection: hold a frame up to this many us so that the next ones share its USB transfer (see above)",
      "type": "uint",
      "value": "0"
    }
  ]
}
```

### monitor.profile

The capture profile of an interface: which monitor flags the driver honors, which are active, and which radiotap fields this build always, sometimes and never delivers on receive, and honors on injection.

| | |
|:---|:---|
| Safety | read |
| Privilege | none |
| Idempotent | yes |
| Since | 1.0 |
| Conformance case | `monitor_profile` |
| Python | `Monitor(ifname).profile(*, timeout_ms=None)` |
| Python, client | `client().monitor.profile(ifname, *, timeout_ms=None)` |
| Tool | `rtl8814au_monitor_profile`; options: timeout_ms |
| Transport | local |
| Transport | ethtool `{"requests": ["ETHTOOL_GSTRINGS", "ETHTOOL_GSTATS"]}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_IFINDEX"], "cmd": "NL80211_CMD_GET_INTERFACE"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_SPLIT_WIPHY_DUMP"], "cmd": "NL80211_CMD_GET_WIPHY"}` |
| Transport | sysfs `{"paths": ["/sys/class/ieee80211/*/device/driver/module"]}` |
| Errors | `not_found`, `not_our_driver`, `unsupported`, `invalid_argument`, `no_device`, `timeout`, `kernel` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `ifname` | yes | [Ifname](#ifname) | - |

Result `profile`: [MonitorProfile](#monitorprofile)

Example: the module of this tree

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: ethtool_values, files (python/tests/owed.json). One adapter's answer: yours reports its own.

```sh
python -m rtl8814au monitor.profile --args '{"ifname": "wlan0"}'
```

Its `result`:

```json
{
  "active": {
    "fcsfail_if": "unknown",
    "fcsfail_vif": "unknown"
  },
  "capture_engine": {
    "c_extension": "absent",
    "c_extension_version": null,
    "harvest": "python",
    "parser": "python",
    "writer": "python"
  },
  "flags": {
    "active": "refused",
    "control": "accepted_ignored",
    "cook_frames": "accepted_ignored",
    "fcsfail": "accepted_ignored",
    "other_bss": "accepted_ignored",
    "plcpfail": "accepted_ignored"
  },
  "radiotap_rx": {
    "always": [
      "it_len",
      "flags",
      "fcs_included",
      "fcs_ok",
      "wep",
      "frag",
      "freq",
      "band",
      "modulation",
      "rx_flags"
    ],
    "conditional": [
      {
        "condition": "in->rate <= RTW_RTAP_RATE_OFDM_LAST",
        "field": "rate_kbps"
      },
      {
        "condition": "in->rate >= RTW_RTAP_RATE_HT_FIRST && in->rate <= RTW_RTAP_RATE_HT_LAST",
        "field": "mcs"
      },
      {
        "condition": "in->rate >= RTW_RTAP_RATE_VHT_FIRST && in->rate <= RTW_RTAP_RATE_VHT_LAST",
        "field": "vht"
      },
      {
        "condition": "in->have_signal",
        "field": "signal_dbm"
      },
      {
        "condition": "!chains",
        "field": "antenna"
      },
      {
        "condition": "per-chain words present",
        "field": "chains"
      },
      {
        "condition": "in->in_ampdu",
        "field": "ampdu_ref"
      }
    ],
    "never": []
  },
  "radiotap_tx": {
    "fields": [
      "flags",
      "tx_flags",
      "data_retries",
      "rate",
      "mcs",
      "vht"
    ]
  },
  "tsft": "absent",
  "tx_status": "absent"
}
```

Example: a module that reports no rtw_api

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: ethtool_values, files (python/tests/owed.json). One adapter's answer: yours reports its own.

```sh
python -m rtl8814au monitor.profile --args '{"ifname": "wlan0"}'
```

Its `result`:

```json
{
  "active": {
    "fcsfail_if": "unknown",
    "fcsfail_vif": "unknown"
  },
  "capture_engine": {
    "c_extension": "absent",
    "c_extension_version": null,
    "harvest": "python",
    "parser": "python",
    "writer": "python"
  },
  "flags": {
    "active": "refused",
    "control": "unknown",
    "cook_frames": "unknown",
    "fcsfail": "unknown",
    "other_bss": "unknown",
    "plcpfail": "unknown"
  },
  "radiotap_rx": {
    "always": [
      "it_len",
      "flags",
      "fcs_included",
      "fcs_ok",
      "wep",
      "frag",
      "freq",
      "band",
      "modulation",
      "rx_flags"
    ],
    "conditional": [
      {
        "condition": "in->rate <= RTW_RTAP_RATE_OFDM_LAST",
        "field": "rate_kbps"
      },
      {
        "condition": "in->rate >= RTW_RTAP_RATE_HT_FIRST && in->rate <= RTW_RTAP_RATE_HT_LAST",
        "field": "mcs"
      },
      {
        "condition": "in->rate >= RTW_RTAP_RATE_VHT_FIRST && in->rate <= RTW_RTAP_RATE_VHT_LAST",
        "field": "vht"
      },
      {
        "condition": "in->have_signal",
        "field": "signal_dbm"
      },
      {
        "condition": "!chains",
        "field": "antenna"
      },
      {
        "condition": "per-chain words present",
        "field": "chains"
      },
      {
        "condition": "in->in_ampdu",
        "field": "ampdu_ref"
      }
    ],
    "never": []
  },
  "radiotap_tx": {
    "fields": [
      "flags",
      "tx_flags",
      "data_retries",
      "rate",
      "mcs",
      "vht"
    ]
  },
  "tsft": "absent",
  "tx_status": "absent"
}
```

### monitor.sample

Read a bounded number of frames from a monitor interface and return each one's radiotap fields as parsed against the manifest, with the kernel's receive timestamp; the raw header and 802.11 bytes on request; a capture report says how the capture ended, what the kernel stored and dropped, and which engine ran.

| | |
|:---|:---|
| Safety | read |
| Privilege | CAP_NET_RAW |
| Idempotent | yes |
| Since | 1.0 |
| Conformance case | `monitor_sample` |
| Python | `Monitor(ifname).sample(*, max_frames=16, wait_ms=2000, payload=False, timeout_ms=None)` |
| Python, client | `client().monitor.sample(ifname, *, max_frames=16, wait_ms=2000, payload=False, timeout_ms=None)` |
| Tool | `rtl8814au_monitor_sample`; options: timeout_ms |
| Transport | packet `{"socket": "AF_PACKET SOCK_RAW ETH_P_ALL"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_IFINDEX"], "cmd": "NL80211_CMD_GET_INTERFACE"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_SPLIT_WIPHY_DUMP"], "cmd": "NL80211_CMD_GET_WIPHY"}` |
| Transport | sysfs `{"paths": ["/sys/class/ieee80211/*/device/driver/module"]}` |
| Requires | `{"iftype": "monitor"}` |
| Precondition | `{"fixed_by": "iface.set_type", "iface_type": "monitor"}` |
| Errors | `not_found`, `not_our_driver`, `permission`, `unsupported`, `invalid_argument`, `no_device`, `timeout`, `kernel`, `wrong_state` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `ifname` | yes | [Ifname](#ifname) | - |
| `max_frames` | no | `{"default": 16, "maximum": 1000, "minimum": 1, "type": "integer", "x-policy": "an SDK bound on one call's work"}` | set by the SDK (an SDK bound on one call's work): 1..1000 |
| `wait_ms` | no | `{"default": 2000, "maximum": 60000, "minimum": 1, "type": "integer", "x-policy": "an SDK bound on one call's wait"}` | set by the SDK (an SDK bound on one call's wait): 1..60000 |
| `payload` | no | `{"default": false, "type": "boolean"}` | - |

Result `sample`: [Sample](#sample)

Example: on a station interface

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, get_interface_by_ifindex, get_interface_station (python/tests/owed.json). One adapter's answer: yours reports its own.

```sh
python -m rtl8814au monitor.sample --args '{"ifname": "wlan0"}'
```

Refused, nothing sent; the error envelope (abridged):

```json
{
  "error": {
    "code": "wrong_state",
    "hint": "make it a monitor interface first with iface.set_type {\"ifname\": \"wlan0\", \"iftype\": \"monitor\"}, which is disruptive: allow=['disruptive'] (--allow disruptive)"
  },
  "ok": false,
  "op": "monitor.sample"
}
```

### monitor.capture

Capture frames from a monitor interface into a new pcap or pcapng file until a bound is reached (a duration, a frame count or a file size; at least one is required), and return what was written with the capture report. The frames go from the kernel's ring to the file unparsed; a pcapng file names the module that captured it (rtw_api, srcversion, capture profile) in its interface block.

| | |
|:---|:---|
| Safety | read |
| Privilege | CAP_NET_RAW |
| Idempotent | no |
| Since | 1.0 |
| Conformance case | `monitor_capture` |
| Python, Tool | none yet: the op is pending in this build (api/pending.json) |
| Transport | packet `{"socket": "AF_PACKET SOCK_RAW ETH_P_ALL"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_IFINDEX"], "cmd": "NL80211_CMD_GET_INTERFACE"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_SPLIT_WIPHY_DUMP"], "cmd": "NL80211_CMD_GET_WIPHY"}` |
| Transport | sysfs `{"paths": ["/sys/class/ieee80211/*/device/driver/module"]}` |
| Requires | `{"iftype": "monitor"}` |
| Precondition | `{"fixed_by": "iface.set_type", "iface_type": "monitor"}` |
| Effects | `file` |
| Errors | `not_found`, `not_our_driver`, `permission`, `unsupported`, `invalid_argument`, `no_device`, `timeout`, `kernel`, `wrong_state` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `ifname` | yes | [Ifname](#ifname) | - |
| `path` | yes | `{"pattern": "^/", "type": "string"}` | - |
| `format` | no | `{"default": "pcapng", "enum": ["pcapng", "pcap"], "x-policy": "the file formats the engine writes"}` | set by the SDK (the file formats the engine writes): one of "pcapng", "pcap" |
| `snaplen` | no | `{"minimum": 1, "type": "integer", "x-policy": "a byte count of at least one"}` | set by the SDK (a byte count of at least one): >= 1 |
| `duration_ms` | no | `{"maximum": 3600000, "minimum": 1, "type": "integer", "x-policy": "an SDK bound on one capture's length"}` | set by the SDK (an SDK bound on one capture's length): 1..3600000 |
| `max_frames` | no | `{"minimum": 1, "type": "integer", "x-policy": "an SDK bound on one call's work"}` | set by the SDK (an SDK bound on one call's work): >= 1 |
| `max_bytes` | no | `{"minimum": 4096, "type": "integer", "x-policy": "a file must hold its headers"}` | set by the SDK (a file must hold its headers): >= 4096 |

Give at least one of `duration_ms`, `max_frames`, `max_bytes`.

Result `file`: [CaptureFile](#capturefile)

Example: on a station interface: refused, nothing sent

Written by hand while monitor.capture is pending (api/pending.json): it states no adapter value; generated once the op lands.

```sh
python -m rtl8814au monitor.capture --args '{"duration_ms": 10000, "ifname": "wlan1", "path": "/var/tmp/wlan1.pcapng"}'
```

Refused, nothing sent; the error envelope (abridged):

```json
{
  "error": {
    "code": "wrong_state",
    "hint": "make it a monitor interface first with iface.set_type {\"ifname\": \"wlan1\", \"iftype\": \"monitor\"}, which is disruptive: allow=['disruptive'] (--allow disruptive)"
  },
  "ok": false,
  "op": "monitor.capture"
}
```

### link.set_state

Bring an interface up or down (rtnetlink, as ip link set up/down).

| | |
|:---|:---|
| Safety | disruptive |
| Privilege | CAP_NET_ADMIN |
| Idempotent | yes |
| Since | 1.0 |
| Conformance case | `link_set_state` |
| Python | `Interface(ifname).link.set_state(up, *, dry_run=False, allow=(), timeout_ms=None)` |
| Python, client | `client().link.set_state(ifname, up, *, dry_run=False, allow=(), timeout_ms=None)` |
| Tool | `rtl8814au_link_set_state`; options: dry_run, allow, timeout_ms |
| Transport | rtnetlink `{"attrs": ["IFF_UP"], "msg": "RTM_NEWLINK"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_IFINDEX"], "cmd": "NL80211_CMD_GET_INTERFACE"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_SPLIT_WIPHY_DUMP"], "cmd": "NL80211_CMD_GET_WIPHY"}` |
| Transport | sysfs `{"paths": ["/sys/class/ieee80211/*/device/driver/module"]}` |
| Errors | `not_found`, `not_our_driver`, `permission`, `unsupported`, `invalid_argument`, `busy`, `no_device`, `timeout`, `drift`, `kernel` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `ifname` | yes | [Ifname](#ifname) | - |
| `up` | yes | `{"type": "boolean"}` | - |

Result `link`: [LinkState](#linkstate)

What it replaced (`previous`): `{"additionalProperties": false, "properties": {"up": {"type": "boolean"}}, "required": ["up"], "type": "object"}`

Example: take the link down

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, link_state (python/tests/owed.json). One adapter's answer: yours reports its own.

```sh
python -m rtl8814au link.set_state --allow disruptive --args '{"ifname": "wlan0", "up": false}'
```

Its `result`:

```json
{
  "ifname": "wlan0",
  "up": false
}
```

### iface.set_type

Change an interface's type (station, monitor, ap, adhoc), as iw dev IF set type. A type change to monitor starts with no monitor flags.

| | |
|:---|:---|
| Safety | disruptive |
| Privilege | CAP_NET_ADMIN |
| Idempotent | yes |
| Since | 1.0 |
| Conformance case | `iface_set_type` |
| Python | `Interface(ifname).set_type(iftype, *, dry_run=False, allow=(), timeout_ms=None)` |
| Python, client | `client().iface.set_type(ifname, iftype, *, dry_run=False, allow=(), timeout_ms=None)` |
| Tool | `rtl8814au_iface_set_type`; options: dry_run, allow, timeout_ms |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_IFINDEX", "NL80211_ATTR_IFTYPE"], "cmd": "NL80211_CMD_SET_INTERFACE"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_IFINDEX"], "cmd": "NL80211_CMD_GET_INTERFACE"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_SPLIT_WIPHY_DUMP"], "cmd": "NL80211_CMD_GET_WIPHY"}` |
| Transport | sysfs `{"paths": ["/sys/class/ieee80211/*/device/driver/module"]}` |
| Requires | `{"cmd": "NL80211_CMD_SET_INTERFACE"}` |
| Requires | `{"iftype": "$param:iftype"}` |
| Errors | `not_found`, `not_our_driver`, `permission`, `unsupported`, `invalid_argument`, `busy`, `no_device`, `timeout`, `drift`, `kernel` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `ifname` | yes | [Ifname](#ifname) | - |
| `iftype` | yes | [Iftype](#iftype) | one of nl80211_iftype's names: unspecified, adhoc, station, ap, ap_vlan, wds, monitor, mesh_point, p2p_client, p2p_go, p2p_device, ocb, nan |

Result `interface`: [IfaceType](#ifacetype)

What it replaced (`previous`): `{"additionalProperties": false, "properties": {"iftype": {"type": ["string", "null"]}}, "required": ["iftype"], "type": "object"}`

Example: make a station interface a monitor (its link down first)

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, get_interface_by_ifindex, get_interface_station, write_ack_set_interface (python/tests/owed.json). One adapter's answer: yours reports its own.

```sh
python -m rtl8814au iface.set_type --allow disruptive --args '{"ifname": "wlan0", "iftype": "monitor"}'
```

Its `result`:

```json
{
  "ifindex": 152,
  "ifname": "wlan0",
  "iftype": "monitor",
  "mac": "02:00:00:00:00:01",
  "wiphy": 85
}
```

### iface.set_monitor_flags

Set the monitor flags of a monitor interface, as iw dev IF set monitor FLAGS: the flags given replace the old ones ([] clears them). v1 offers fcsfail only, the one flag this driver reads; it is refused (nothing sent) on a module that does not read it, and so is any request on the monitor vif of such a module (its driver would apply it to the adapter's interface).

| | |
|:---|:---|
| Safety | reversible |
| Privilege | CAP_NET_ADMIN |
| Idempotent | yes |
| Since | 1.0 |
| Conformance case | `iface_set_monitor_flags` |
| Python | `Interface(ifname).set_monitor_flags(flags, *, dry_run=False, timeout_ms=None)` |
| Python, client | `client().iface.set_monitor_flags(ifname, flags, *, dry_run=False, timeout_ms=None)` |
| Tool | `rtl8814au_iface_set_monitor_flags`; options: dry_run, timeout_ms |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_IFINDEX", "NL80211_ATTR_MNTR_FLAGS"], "cmd": "NL80211_CMD_SET_INTERFACE"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_IFINDEX"], "cmd": "NL80211_CMD_GET_INTERFACE"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_SPLIT_WIPHY_DUMP"], "cmd": "NL80211_CMD_GET_WIPHY"}` |
| Transport | sysfs `{"paths": ["/sys/class/ieee80211/*/device/driver/module"]}` |
| Transport | ethtool |
| Requires | `{"cmd": "NL80211_CMD_SET_INTERFACE"}` |
| Requires | `{"iftype": "monitor"}` |
| Requires | `{"monitor_flag": "$param:flags"}` |
| Requires | `{"monitor_flag": "FCSFAIL"}` when the target is the monitor vif |
| Precondition | `{"fixed_by": "iface.set_type", "iface_type": "monitor"}` |
| Errors | `not_found`, `not_our_driver`, `permission`, `unsupported`, `invalid_argument`, `no_device`, `timeout`, `drift`, `kernel`, `wrong_state` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `ifname` | yes | [Ifname](#ifname) | - |
| `flags` | yes | `{"items": {"$ref": "#/components/schemas/MonitorFlag"}, "type": "array"}` | each one of nl80211_mntr_flags's names: fcsfail, plcpfail, control, other_bss, cook_frames, active |

Result `monitor`: [MonitorFlagsState](#monitorflagsstate)

What it replaced (`previous`): `{"additionalProperties": false, "properties": {"flags": {"anyOf": [{"items": {"$ref": "#/components/schemas/MonitorFlag"}, "type": "array"}, {"const": "unknown"}]}}, "required": ["flags"], "type": "object"}`

Example: ask for frames with a bad FCS

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files (python/tests/owed.json). One adapter's answer: yours reports its own.

```sh
python -m rtl8814au iface.set_monitor_flags --args '{"flags": ["fcsfail"], "ifname": "wlan0"}'
```

Refused, nothing sent; the error envelope (abridged):

```json
{
  "error": {
    "code": "unsupported",
    "hint": "monitor.profile and ops.list show what holds"
  },
  "ok": false,
  "op": "iface.set_monitor_flags"
}
```

Example: clear the flags of a station interface

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, get_interface_by_ifindex, get_interface_station (python/tests/owed.json). One adapter's answer: yours reports its own.

```sh
python -m rtl8814au iface.set_monitor_flags --args '{"flags": [], "ifname": "wlan0"}'
```

Refused, nothing sent; the error envelope (abridged):

```json
{
  "error": {
    "code": "wrong_state",
    "hint": "make it a monitor interface first with iface.set_type {\"ifname\": \"wlan0\", \"iftype\": \"monitor\"}, which is disruptive: allow=['disruptive'] (--allow disruptive)"
  },
  "ok": false,
  "op": "iface.set_monitor_flags"
}
```

### iface.set_channel

Tune a monitor interface: frequency in MHz, width in MHz and, where the frequency alone does not say it, the center frequency; the frequencies and widths this adapter offers now are in adapter.capabilities, and any other is refused before sending (a disabled channel with wrong_state). The result is the channel read back from the driver.

| | |
|:---|:---|
| Safety | reversible |
| Privilege | CAP_NET_ADMIN |
| Idempotent | yes |
| Since | 1.0 |
| Conformance case | `iface_set_channel` |
| Python | `Interface(ifname).set_channel(freq, *, width=20, center_freq1=None, dry_run=False, timeout_ms=None)` |
| Python, client | `client().iface.set_channel(ifname, freq, *, width=20, center_freq1=None, dry_run=False, timeout_ms=None)` |
| Tool | `rtl8814au_iface_set_channel`; options: dry_run, timeout_ms |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_IFINDEX", "NL80211_ATTR_WIPHY_FREQ", "NL80211_ATTR_CHANNEL_WIDTH", "NL80211_ATTR_CENTER_FREQ1"], "cmd": "NL80211_CMD_SET_CHANNEL"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_IFINDEX"], "cmd": "NL80211_CMD_GET_INTERFACE"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_SPLIT_WIPHY_DUMP"], "cmd": "NL80211_CMD_GET_WIPHY"}` |
| Transport | sysfs `{"paths": ["/sys/class/ieee80211/*/device/driver/module"]}` |
| Transport | rtnetlink |
| Requires | `{"cmd": "NL80211_CMD_SET_CHANNEL"}` |
| Requires | `{"iftype": "monitor"}` |
| Precondition | `{"fixed_by": "iface.set_type", "iface_type": "monitor"}` |
| Precondition | `{"fixed_by": "link.set_state", "up_ifaces": "monitors_only"}` |
| Errors | `not_found`, `not_our_driver`, `permission`, `unsupported`, `invalid_argument`, `busy`, `no_device`, `timeout`, `drift`, `kernel`, `wrong_state` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `ifname` | yes | [Ifname](#ifname) | - |
| `freq` | yes | [Freq](#freq) | valid values: the frequencies this adapter lists now: adapter.capabilities bands.<band>.freqs (an op refuses any other before sending) |
| `width` | no | `{"anyOf": [{"type": "integer"}, {"$ref": "#/components/schemas/ChanWidth"}], "default": 20, "description": "MHz, or a width word iface.info reports (20_noht: 20 MHz without HT), so a read or a previous can be written back", "x-live": "the widths this adapter offers on the band: adapter.capabilities bands.<band>.widths"}` | valid values: the widths this adapter offers on the band: adapter.capabilities bands.<band>.widths |
| `center_freq1` | no | [Freq](#freq) | valid values: the frequencies this adapter lists now: adapter.capabilities bands.<band>.freqs (an op refuses any other before sending) |

Result `channel`: [Channel](#channel)

What it replaced (`previous`): `{"additionalProperties": false, "properties": {"center_freq1": {"type": ["integer", "null"]}, "freq": {"type": ["integer", "null"]}, "width": {"type": ["integer", "string", "null"]}}, "required": ["freq", "width", "center_freq1"], "type": "object"}`

Example: the widest width the adapter offers on a free channel

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, get_interface_by_ifindex, get_interface_channel, link_state, write_ack_set_channel (python/tests/owed.json). One adapter's answer: yours reports its own.

```sh
python -m rtl8814au iface.set_channel --args '{"freq": 5180, "ifname": "wlan0", "width": 80}'
```

Its `result`:

```json
{
  "center_freq1": 5210,
  "freq": 5180,
  "ifname": "wlan0",
  "width": 80
}
```

Example: a frequency the adapter does not list

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, get_interface_by_ifindex, link_state (python/tests/owed.json). One adapter's answer: yours reports its own.

```sh
python -m rtl8814au iface.set_channel --args '{"freq": 5181, "ifname": "wlan0", "width": 80}'
```

Refused, nothing sent; the error envelope (abridged):

```json
{
  "error": {
    "code": "invalid_argument",
    "hint": "its channels now (adapter.capabilities): 2ghz: 2412, 2417, 2422, 2427, 2432, 2437, 2442, 2447, 2452, 2457, 2462, 2467, 2472, 2484; 5ghz: 5180, 5200, 5220, 5240, 5260, 5280, 5300, 5320, 5500, 5520, 5540, 5560, 5580, 5600, 5620, 5640, 5660, 5680, 5700, 5720, 5745, 5765, 5785, 5805, 5825, 5845, 5865, 5885"
  },
  "ok": false,
  "op": "iface.set_channel"
}
```

Example: a width wider than the band offers

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, get_interface_by_ifindex, link_state (python/tests/owed.json). One adapter's answer: yours reports its own.

```sh
python -m rtl8814au iface.set_channel --args '{"freq": 5180, "ifname": "wlan0", "width": 160}'
```

Refused, nothing sent; the error envelope (abridged):

```json
{
  "error": {
    "code": "invalid_argument",
    "hint": "it offers 20, 40, 80 MHz there"
  },
  "ok": false,
  "op": "iface.set_channel"
}
```

Example: on a station interface

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, get_interface_by_ifindex, get_interface_station (python/tests/owed.json). One adapter's answer: yours reports its own.

```sh
python -m rtl8814au iface.set_channel --args '{"freq": 5180, "ifname": "wlan0", "width": 80}'
```

Refused, nothing sent; the error envelope (abridged):

```json
{
  "error": {
    "code": "wrong_state",
    "hint": "make it a monitor interface first with iface.set_type {\"ifname\": \"wlan0\", \"iftype\": \"monitor\"}, which is disruptive: allow=['disruptive'] (--allow disruptive)"
  },
  "ok": false,
  "op": "iface.set_channel"
}
```

Example: a monitor interface whose link is down

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, get_interface_by_ifindex, link_state (python/tests/owed.json). One adapter's answer: yours reports its own.

```sh
python -m rtl8814au iface.set_channel --args '{"freq": 5180, "ifname": "wlan0", "width": 80}'
```

Refused, nothing sent; the error envelope (abridged):

```json
{
  "error": {
    "code": "wrong_state",
    "hint": "bring wlan0 up first with link.set_state {\"ifname\": \"wlan0\", \"up\": true}, which is disruptive: allow=['disruptive'] (--allow disruptive)"
  },
  "ok": false,
  "op": "iface.set_channel"
}
```

### iface.add_monitor

Add a monitor vif on an adapter, as iw dev IF interface add NAME type monitor [flags]. One more vif than the driver takes per adapter (api/nl80211.json monitor_vif) is busy: refused before sending on a module this manifest describes, by the kernel on any other.

| | |
|:---|:---|
| Safety | reversible |
| Privilege | CAP_NET_ADMIN |
| Idempotent | yes |
| Since | 1.0 |
| Conformance case | `iface_add_monitor` |
| Python | `Adapter(adapter).iface.add_monitor(name, *, flags=(), dry_run=False, timeout_ms=None)` |
| Python, client | `client().iface.add_monitor(adapter, name, *, flags=(), dry_run=False, timeout_ms=None)` |
| Tool | `rtl8814au_iface_add_monitor`; options: dry_run, timeout_ms |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_WIPHY", "NL80211_ATTR_IFNAME", "NL80211_ATTR_IFTYPE", "NL80211_ATTR_MNTR_FLAGS"], "cmd": "NL80211_CMD_NEW_INTERFACE"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_SPLIT_WIPHY_DUMP"], "cmd": "NL80211_CMD_GET_WIPHY"}` |
| Transport | sysfs `{"paths": ["/sys/class/ieee80211/*/device/driver/module"]}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_IFINDEX"], "cmd": "NL80211_CMD_GET_INTERFACE"}` |
| Requires | `{"cmd": "NL80211_CMD_NEW_INTERFACE"}` |
| Requires | `{"iftype": "monitor"}` |
| Requires | `{"monitor_flag": "$param:flags"}` |
| Errors | `not_found`, `not_our_driver`, `permission`, `unsupported`, `invalid_argument`, `busy`, `no_device`, `timeout`, `drift`, `kernel` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `adapter` | yes | [AdapterRef](#adapterref) | - |
| `name` | yes | [Ifname](#ifname) | - |
| `flags` | no | `{"default": [], "items": {"$ref": "#/components/schemas/MonitorFlag"}, "type": "array"}` | each one of nl80211_mntr_flags's names: fcsfail, plcpfail, control, other_bss, cook_frames, active |

Result `interface`: [IfaceType](#ifacetype)

What it replaced (`previous`): `{"additionalProperties": false, "properties": {"exists": {"type": "boolean"}}, "required": ["exists"], "type": "object"}`

Example: a monitor vif beside the interface

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, get_interface_no_channel, get_interface_vif, write_ack_new_interface (python/tests/owed.json). One adapter's answer: yours reports its own.

```sh
python -m rtl8814au iface.add_monitor --args '{"adapter": "phy0", "name": "mon0"}'
```

Its `result`:

```json
{
  "ifindex": 153,
  "ifname": "mon0",
  "iftype": "monitor",
  "mac": "02:00:00:00:00:01",
  "wiphy": 85
}
```

Example: a second monitor vif on the same adapter

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, get_interface_no_channel, get_interface_vif (python/tests/owed.json). One adapter's answer: yours reports its own.

```sh
python -m rtl8814au iface.add_monitor --args '{"adapter": "phy0", "name": "mon1"}'
```

Refused, nothing sent; the error envelope (abridged):

```json
{
  "error": {
    "code": "busy",
    "hint": "use mon0, or remove it first with iface.del {\"ifname\": \"mon0\"}"
  },
  "ok": false,
  "op": "iface.add_monitor"
}
```

### iface.del

Delete a virtual interface (a monitor vif), as iw dev IF del. Deleting one that is not there reports changed false.

x-requires names NL80211_CMD_NEW_INTERFACE although the op sends DEL_INTERFACE: a wiphy dump advertises NEW_INTERFACE and SET_INTERFACE and never DEL_INTERFACE, so the command that adds the vif is the one the module can prove it has.

| | |
|:---|:---|
| Safety | disruptive |
| Privilege | CAP_NET_ADMIN |
| Idempotent | yes |
| Since | 1.0 |
| Conformance case | `iface_del` |
| Python | `Interface(ifname).del_(*, dry_run=False, allow=(), timeout_ms=None)` |
| Python, client | `client().iface.del_(ifname, *, dry_run=False, allow=(), timeout_ms=None)` |
| Tool | `rtl8814au_iface_del`; options: dry_run, allow, timeout_ms |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_IFINDEX"], "cmd": "NL80211_CMD_DEL_INTERFACE"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_IFINDEX"], "cmd": "NL80211_CMD_GET_INTERFACE"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_SPLIT_WIPHY_DUMP"], "cmd": "NL80211_CMD_GET_WIPHY"}` |
| Transport | sysfs `{"paths": ["/sys/class/ieee80211/*/device/driver/module"]}` |
| Requires | `{"cmd": "NL80211_CMD_NEW_INTERFACE"}` |
| Errors | `not_found`, `not_our_driver`, `permission`, `unsupported`, `invalid_argument`, `no_device`, `timeout`, `drift`, `kernel` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `ifname` | yes | [Ifname](#ifname) | - |

Result `interface`: [IfaceDeleted](#ifacedeleted)

What it replaced (`previous`): `{"additionalProperties": false, "properties": {"exists": {"type": "boolean"}}, "required": ["exists"], "type": "object"}`

Example: delete the monitor vif

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, get_interface_no_channel, get_interface_vif, write_ack_del_interface (python/tests/owed.json). One adapter's answer: yours reports its own.

```sh
python -m rtl8814au iface.del --allow disruptive --args '{"ifname": "mon0"}'
```

Its `result`:

```json
{
  "deleted": true,
  "ifname": "mon0"
}
```

Example: it is already gone

Generated by python/tests/catalog_examples.py from the recordings get_interface.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files (python/tests/owed.json). One adapter's answer: yours reports its own.

```sh
python -m rtl8814au iface.del --allow disruptive --args '{"ifname": "mon0"}'
```

Its `result`:

```json
{
  "deleted": false,
  "ifname": "mon0"
}
```

## Schemas

### AdapterIdentity

```json
{
  "additionalProperties": false,
  "description": "An adapter of this driver: its wiphy, its USB device (null when sysfs does not show it), and firmware and chip_cut, null in this version: the driver reports neither through drvinfo or the wiphy",
  "properties": {
    "chip_cut": {
      "type": "null"
    },
    "firmware": {
      "type": "null"
    },
    "phy": {
      "type": "string"
    },
    "usb": {
      "anyOf": [
        {
          "type": "null"
        },
        {
          "additionalProperties": false,
          "properties": {
            "bcd_device": {
              "type": "string"
            },
            "busnum": {
              "type": "integer"
            },
            "devnum": {
              "type": "integer"
            },
            "id_product": {
              "type": "string"
            },
            "id_vendor": {
              "type": "string"
            },
            "speed_mbps": {
              "type": "integer"
            }
          },
          "required": [
            "id_vendor",
            "id_product",
            "bcd_device",
            "speed_mbps",
            "busnum",
            "devnum"
          ],
          "type": "object"
        }
      ]
    },
    "wiphy": {
      "type": "integer"
    }
  },
  "required": [
    "phy",
    "wiphy",
    "usb",
    "firmware",
    "chip_cut"
  ],
  "type": "object"
}
```

### AdapterList

```json
{
  "additionalProperties": false,
  "properties": {
    "adapters": {
      "items": {
        "additionalProperties": false,
        "properties": {
          "interfaces": {
            "items": {
              "type": "string"
            },
            "type": "array"
          },
          "phy": {
            "type": "string"
          },
          "wiphy": {
            "type": "integer"
          }
        },
        "required": [
          "wiphy",
          "phy",
          "interfaces"
        ],
        "type": "object"
      },
      "type": "array"
    },
    "other_drivers": {
      "minimum": 0,
      "type": "integer"
    }
  },
  "required": [
    "adapters",
    "other_drivers"
  ],
  "type": "object"
}
```

### AdapterRef

```json
{
  "description": "A wiphy name (phy0) or the name of any interface on the adapter.",
  "pattern": "^[A-Za-z0-9_.:-]{1,15}$",
  "type": "string"
}
```

### ApiVersions

```json
{
  "additionalProperties": false,
  "properties": {
    "driver": {
      "type": [
        "string",
        "null"
      ]
    },
    "match": {
      "anyOf": [
        {
          "$ref": "#/components/schemas/Match"
        },
        {
          "type": "null"
        }
      ]
    },
    "sdk": {
      "type": "string"
    }
  },
  "required": [
    "sdk",
    "driver",
    "match"
  ],
  "type": "object"
}
```

### Capabilities

```json
{
  "additionalProperties": false,
  "properties": {
    "bands": {
      "additionalProperties": {
        "additionalProperties": false,
        "properties": {
          "disabled": {
            "items": {
              "type": "integer"
            },
            "type": "array"
          },
          "flags": {
            "additionalProperties": {
              "items": {
                "type": "string"
              },
              "type": "array"
            },
            "type": "object"
          },
          "freqs": {
            "items": {
              "type": "integer"
            },
            "type": "array"
          },
          "widths": {
            "items": {
              "type": "integer"
            },
            "type": "array"
          }
        },
        "required": [
          "freqs",
          "disabled",
          "widths",
          "flags"
        ],
        "type": "object"
      },
      "description": "per band (2ghz, 5ghz, ...), as this adapter reports it now: the frequencies (MHz) it lists, those it lists as disabled (under the regulatory domain in force), the channel widths (MHz) its HT and VHT capabilities offer, and each frequency's flags (no_ir, radar, no_ht40_minus, ...) where it has any. These, not the catalog, say which channels iface.set_channel takes.",
      "type": "object"
    },
    "ciphers": {
      "items": {
        "type": "string"
      },
      "type": "array"
    },
    "commands": {
      "items": {
        "type": "string"
      },
      "type": "array"
    },
    "features": {
      "items": {
        "type": "string"
      },
      "type": "array"
    },
    "iftypes": {
      "items": {
        "$ref": "#/components/schemas/Iftype"
      },
      "type": "array"
    },
    "phy": {
      "type": "string"
    },
    "software_iftypes": {
      "items": {
        "$ref": "#/components/schemas/Iftype"
      },
      "type": "array"
    },
    "wiphy": {
      "type": "integer"
    }
  },
  "required": [
    "wiphy",
    "phy",
    "iftypes",
    "software_iftypes",
    "commands",
    "ciphers",
    "features",
    "bands"
  ],
  "type": "object"
}
```

### CaptureEngine

```json
{
  "additionalProperties": false,
  "description": "Which capture code is installed and which ran: c_extension present, absent, or present-but-disabled (RTL8814AU_FORCE_PY=1); parser, harvest and writer say c or python. The pure-Python path gives the same results; only the cost differs.",
  "properties": {
    "c_extension": {
      "enum": [
        "present",
        "absent",
        "present-but-disabled"
      ]
    },
    "c_extension_version": {
      "type": [
        "string",
        "null"
      ]
    },
    "harvest": {
      "enum": [
        "c",
        "python"
      ]
    },
    "parser": {
      "enum": [
        "c",
        "python"
      ]
    },
    "writer": {
      "enum": [
        "c",
        "python"
      ]
    }
  },
  "required": [
    "c_extension",
    "c_extension_version",
    "parser",
    "harvest",
    "writer"
  ],
  "type": "object"
}
```

### CaptureFile

```json
{
  "additionalProperties": false,
  "description": "The file monitor.capture wrote. frames_written == capture.frames_returned; bytes_written is the file size, headers included.",
  "properties": {
    "bytes_written": {
      "minimum": 0,
      "type": "integer"
    },
    "capture": {
      "$ref": "#/components/schemas/CaptureReport"
    },
    "format": {
      "enum": [
        "pcapng",
        "pcap"
      ]
    },
    "frames_written": {
      "minimum": 0,
      "type": "integer"
    },
    "path": {
      "type": "string"
    }
  },
  "required": [
    "path",
    "format",
    "frames_written",
    "bytes_written",
    "capture"
  ],
  "type": "object"
}
```

### CaptureReport

```json
{
  "additionalProperties": false,
  "description": "What the capture did (declared == delivered). kernel_stored = frames that passed the kernel filter and got a place in the ring, kernel_dropped = those that found it full (PACKET_STATISTICS, summed); accounting is exact when kernel_stored == frames_returned + frames_unread held at close, else inexact with the numbers as measured. ended: timeout ends a monitor.sample, duration and max_bytes end a monitor.capture, the rest either. snaplen: radiotap (cut behind the radiotap header), full, or the bytes stored per frame.",
  "properties": {
    "accounting": {
      "enum": [
        "exact",
        "inexact"
      ]
    },
    "cut": {
      "minimum": 0,
      "type": "integer"
    },
    "duration_ms": {
      "minimum": 0,
      "type": "integer"
    },
    "ended": {
      "enum": [
        "max_frames",
        "timeout",
        "duration",
        "max_bytes",
        "iface_down",
        "interrupted"
      ]
    },
    "engine": {
      "$ref": "#/components/schemas/CaptureEngine"
    },
    "filter": {
      "type": [
        "string",
        "null"
      ]
    },
    "frames_returned": {
      "minimum": 0,
      "type": "integer"
    },
    "frames_unread": {
      "minimum": 0,
      "type": "integer"
    },
    "kernel_dropped": {
      "minimum": 0,
      "type": "integer"
    },
    "kernel_stored": {
      "minimum": 0,
      "type": "integer"
    },
    "malformed": {
      "minimum": 0,
      "type": "integer"
    },
    "ring": {
      "additionalProperties": false,
      "properties": {
        "block_bytes": {
          "type": "integer"
        },
        "blocks": {
          "type": "integer"
        },
        "retire_ms": {
          "type": "integer"
        }
      },
      "required": [
        "block_bytes",
        "blocks",
        "retire_ms"
      ],
      "type": "object"
    },
    "ring_freezes": {
      "minimum": 0,
      "type": "integer"
    },
    "snaplen": {
      "anyOf": [
        {
          "enum": [
            "radiotap",
            "full"
          ]
        },
        {
          "minimum": 1,
          "type": "integer"
        }
      ]
    }
  },
  "required": [
    "ended",
    "duration_ms",
    "frames_returned",
    "frames_unread",
    "kernel_stored",
    "kernel_dropped",
    "ring_freezes",
    "cut",
    "malformed",
    "accounting",
    "filter",
    "snaplen",
    "ring",
    "engine"
  ],
  "type": "object"
}
```

### ChanWidth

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

### Channel

```json
{
  "additionalProperties": false,
  "properties": {
    "center_freq1": {
      "type": [
        "integer",
        "null"
      ]
    },
    "freq": {
      "type": "integer"
    },
    "ifname": {
      "type": "string"
    },
    "width": {
      "type": "integer"
    }
  },
  "required": [
    "ifname",
    "freq",
    "width"
  ],
  "type": "object"
}
```

### Counters

```json
{
  "additionalProperties": false,
  "properties": {
    "counters": {
      "items": {
        "additionalProperties": false,
        "properties": {
          "domain": {
            "type": [
              "string",
              "null"
            ]
          },
          "kind": {
            "type": [
              "string",
              "null"
            ]
          },
          "name": {
            "type": "string"
          },
          "scope": {
            "type": [
              "string",
              "null"
            ]
          },
          "unit": {
            "type": [
              "string",
              "null"
            ]
          },
          "value": {
            "minimum": 0,
            "type": "integer"
          }
        },
        "required": [
          "name",
          "value"
        ],
        "type": "object"
      },
      "type": "array"
    },
    "epoch": {
      "additionalProperties": false,
      "description": "what the counters count from: a changed epoch means they restarted",
      "properties": {
        "boot_id": {
          "type": [
            "string",
            "null"
          ]
        },
        "ifindex": {
          "type": "integer"
        },
        "rtw_api": {
          "type": [
            "string",
            "null"
          ]
        },
        "srcversion": {
          "type": [
            "string",
            "null"
          ]
        },
        "usb_devnum": {
          "type": [
            "integer",
            "null"
          ]
        }
      },
      "required": [
        "boot_id",
        "ifindex",
        "srcversion",
        "rtw_api",
        "usb_devnum"
      ],
      "type": "object"
    },
    "labeled": {
      "type": "boolean"
    },
    "read_from": {
      "type": "string"
    }
  },
  "required": [
    "read_from",
    "labeled",
    "counters",
    "epoch"
  ],
  "type": "object"
}
```

### Doctor

```json
{
  "additionalProperties": false,
  "properties": {
    "capabilities": {
      "additionalProperties": false,
      "properties": {
        "CAP_NET_ADMIN": {
          "type": "boolean"
        },
        "CAP_NET_RAW": {
          "type": "boolean"
        }
      },
      "required": [
        "CAP_NET_ADMIN",
        "CAP_NET_RAW"
      ],
      "type": "object"
    },
    "module": {
      "additionalProperties": false,
      "properties": {
        "loaded": {
          "type": "boolean"
        },
        "match": {
          "$ref": "#/components/schemas/Match"
        },
        "rtw_api": {
          "type": [
            "string",
            "null"
          ]
        }
      },
      "required": [
        "loaded",
        "rtw_api",
        "match"
      ],
      "type": "object"
    },
    "ops": {
      "additionalProperties": {
        "additionalProperties": false,
        "properties": {
          "may_run": {
            "type": "boolean"
          },
          "reason": {
            "type": [
              "string",
              "null"
            ]
          }
        },
        "required": [
          "may_run",
          "reason"
        ],
        "type": "object"
      },
      "description": "every catalog op: may this process run it now, else why not",
      "type": "object"
    },
    "problems": {
      "items": {
        "type": "string"
      },
      "type": "array"
    }
  },
  "required": [
    "capabilities",
    "module",
    "ops",
    "problems"
  ],
  "type": "object"
}
```

### Envelope

```json
{
  "anyOf": [
    {
      "$ref": "#/components/schemas/OkEnvelope"
    },
    {
      "$ref": "#/components/schemas/ErrorEnvelope"
    }
  ],
  "description": "what every call returns (call(), the CLI, a tool call): ok with the result, or an error; nothing else"
}
```

### ErrorEnvelope

```json
{
  "additionalProperties": false,
  "properties": {
    "api": {
      "$ref": "#/components/schemas/ApiVersions"
    },
    "error": {
      "additionalProperties": false,
      "properties": {
        "code": {
          "enum": [
            "not_found",
            "not_our_driver",
            "permission",
            "unsupported",
            "invalid_argument",
            "busy",
            "no_device",
            "timeout",
            "drift",
            "kernel",
            "wrong_state"
          ]
        },
        "errno": {
          "type": [
            "integer",
            "null"
          ]
        },
        "errno_name": {
          "type": [
            "string",
            "null"
          ]
        },
        "extack": {
          "type": [
            "string",
            "null"
          ]
        },
        "hint": {
          "type": [
            "string",
            "null"
          ]
        },
        "message": {
          "type": "string"
        },
        "retryable": {
          "type": "boolean"
        },
        "transport": {
          "type": [
            "object",
            "null"
          ]
        }
      },
      "required": [
        "code",
        "errno",
        "errno_name",
        "extack",
        "message",
        "hint",
        "retryable",
        "transport"
      ],
      "type": "object"
    },
    "ok": {
      "const": false
    },
    "op": {
      "type": "string"
    }
  },
  "required": [
    "ok",
    "op",
    "api",
    "error"
  ],
  "type": "object"
}
```

### FcsfailActive

```json
{
  "additionalProperties": false,
  "description": "whether the adapter's interface and its monitor vif receive FCS-error frames now, from the module's gauges mon_fcsfail_if and mon_fcsfail_vif (nl80211 never reports monitor flags back); unknown when the module has no such gauges",
  "properties": {
    "fcsfail_if": {
      "enum": [
        true,
        false,
        "unknown"
      ]
    },
    "fcsfail_vif": {
      "enum": [
        true,
        false,
        "unknown"
      ]
    }
  },
  "required": [
    "fcsfail_if",
    "fcsfail_vif"
  ],
  "type": "object"
}
```

### FlagVerdict

```json
{
  "enum": [
    "honored",
    "accepted_ignored",
    "refused",
    "unknown"
  ]
}
```

### Frame

```json
{
  "additionalProperties": false,
  "description": "One received frame. len = bytes on the interface (radiotap + 802.11, FCS included when rtap.fcs_included); cap_len = bytes stored (cap_len < len: cut on purpose, e.g. payload=false keeps the radiotap header only). rtap is null when the header does not parse, and rtap_error says why; such a frame is still returned. rtap_raw, dot11 (hex) and fcs_len only with payload=true.",
  "properties": {
    "cap_len": {
      "minimum": 0,
      "type": "integer"
    },
    "dot11": {
      "type": "string"
    },
    "fcs_len": {
      "enum": [
        0,
        4
      ]
    },
    "len": {
      "minimum": 0,
      "type": "integer"
    },
    "rtap": {
      "anyOf": [
        {
          "$ref": "#/components/schemas/Rtap"
        },
        {
          "type": "null"
        }
      ]
    },
    "rtap_error": {
      "type": "string"
    },
    "rtap_raw": {
      "type": "string"
    },
    "ts_ns": {
      "type": "integer"
    },
    "ts_source": {
      "const": "kernel-rx"
    }
  },
  "required": [
    "ts_ns",
    "ts_source",
    "len",
    "cap_len",
    "rtap"
  ],
  "type": "object"
}
```

### Freq

```json
{
  "description": "MHz",
  "type": "integer",
  "x-live": "the frequencies this adapter lists now: adapter.capabilities bands.<band>.freqs (an op refuses any other before sending)"
}
```

### Identity

```json
{
  "additionalProperties": false,
  "properties": {
    "adapters": {
      "items": {
        "$ref": "#/components/schemas/AdapterIdentity"
      },
      "type": "array"
    },
    "capture_engine": {
      "$ref": "#/components/schemas/CaptureEngine"
    },
    "kernel": {
      "type": [
        "string",
        "null"
      ]
    },
    "match": {
      "$ref": "#/components/schemas/Match"
    },
    "module": {
      "additionalProperties": false,
      "properties": {
        "loaded": {
          "type": "boolean"
        },
        "rtw_api": {
          "type": [
            "string",
            "null"
          ]
        },
        "srcversion": {
          "type": [
            "string",
            "null"
          ]
        },
        "version": {
          "type": [
            "string",
            "null"
          ]
        }
      },
      "required": [
        "loaded",
        "version",
        "srcversion",
        "rtw_api"
      ],
      "type": "object"
    }
  },
  "required": [
    "module",
    "kernel",
    "match",
    "adapters",
    "capture_engine"
  ],
  "type": "object"
}
```

### IfaceDeleted

```json
{
  "additionalProperties": false,
  "properties": {
    "deleted": {
      "type": "boolean"
    },
    "ifname": {
      "type": "string"
    }
  },
  "required": [
    "ifname",
    "deleted"
  ],
  "type": "object"
}
```

### IfaceInfo

```json
{
  "additionalProperties": false,
  "properties": {
    "center_freq1": {
      "type": [
        "integer",
        "null"
      ]
    },
    "freq": {
      "type": [
        "integer",
        "null"
      ]
    },
    "ifindex": {
      "type": "integer"
    },
    "ifname": {
      "type": "string"
    },
    "iftype": {
      "$ref": "#/components/schemas/Iftype"
    },
    "mac": {
      "type": [
        "string",
        "null"
      ]
    },
    "tx_power_mbm": {
      "type": [
        "integer",
        "null"
      ]
    },
    "up": {
      "type": "boolean"
    },
    "width": {
      "type": [
        "integer",
        "string",
        "null"
      ]
    },
    "wiphy": {
      "type": "integer"
    }
  },
  "required": [
    "ifname",
    "ifindex",
    "wiphy",
    "iftype",
    "up"
  ],
  "type": "object"
}
```

### IfaceList

```json
{
  "additionalProperties": false,
  "properties": {
    "interfaces": {
      "items": {
        "$ref": "#/components/schemas/IfaceType"
      },
      "type": "array"
    }
  },
  "required": [
    "interfaces"
  ],
  "type": "object"
}
```

### IfaceType

```json
{
  "additionalProperties": false,
  "properties": {
    "ifindex": {
      "type": "integer"
    },
    "ifname": {
      "type": "string"
    },
    "iftype": {
      "$ref": "#/components/schemas/Iftype"
    },
    "mac": {
      "type": [
        "string",
        "null"
      ]
    },
    "wiphy": {
      "type": "integer"
    }
  },
  "required": [
    "ifname",
    "ifindex",
    "wiphy",
    "iftype"
  ],
  "type": "object"
}
```

### Ifname

```json
{
  "pattern": "^[A-Za-z0-9_.:-]{1,15}$",
  "type": "string"
}
```

### Iftype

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

### LinkState

```json
{
  "additionalProperties": false,
  "properties": {
    "ifname": {
      "type": "string"
    },
    "up": {
      "type": "boolean"
    }
  },
  "required": [
    "ifname",
    "up"
  ],
  "type": "object"
}
```

### Match

```json
{
  "description": "how the loaded module's rtw_api matches this SDK's manifest",
  "enum": [
    "exact",
    "same_major",
    "other_major",
    "absent",
    "not_loaded"
  ]
}
```

### MonitorFlag

```json
{
  "description": "nl80211's monitor flags; which ones the loaded driver reads is its build's to say (monitor.profile flags, checked at call time)",
  "enum": [
    "fcsfail",
    "plcpfail",
    "control",
    "other_bss",
    "cook_frames",
    "active"
  ],
  "x-uapi-enum": "nl80211_mntr_flags"
}
```

### MonitorFlagsState

```json
{
  "additionalProperties": false,
  "properties": {
    "active": {
      "$ref": "#/components/schemas/FcsfailActive"
    },
    "flags": {
      "items": {
        "$ref": "#/components/schemas/MonitorFlag"
      },
      "type": "array"
    },
    "ifname": {
      "type": "string"
    }
  },
  "required": [
    "ifname",
    "flags",
    "active"
  ],
  "type": "object"
}
```

### MonitorProfile

```json
{
  "additionalProperties": false,
  "properties": {
    "active": {
      "$ref": "#/components/schemas/FcsfailActive"
    },
    "capture_engine": {
      "$ref": "#/components/schemas/CaptureEngine"
    },
    "flags": {
      "additionalProperties": {
        "$ref": "#/components/schemas/FlagVerdict"
      },
      "description": "per monitor flag cfg80211 accepts: honored (the driver reads it), accepted_ignored (cfg80211 takes it, this driver does not read it), refused (cfg80211 refuses it on this wiphy), unknown (the module names no manifest) One key per nl80211 monitor flag (MonitorFlag).",
      "type": "object"
    },
    "radiotap_rx": {
      "additionalProperties": false,
      "description": "Rtap keys this build fills on every frame, on some (with the condition from api/radiotap.json), or never",
      "properties": {
        "always": {
          "items": {
            "type": "string"
          },
          "type": "array"
        },
        "conditional": {
          "items": {
            "additionalProperties": false,
            "properties": {
              "condition": {
                "type": "string"
              },
              "field": {
                "type": "string"
              }
            },
            "required": [
              "field",
              "condition"
            ],
            "type": "object"
          },
          "type": "array"
        },
        "never": {
          "items": {
            "type": "string"
          },
          "type": "array"
        }
      },
      "required": [
        "always",
        "conditional",
        "never"
      ],
      "type": "object"
    },
    "radiotap_tx": {
      "additionalProperties": false,
      "properties": {
        "fields": {
          "items": {
            "type": "string"
          },
          "type": "array"
        }
      },
      "required": [
        "fields"
      ],
      "type": "object"
    },
    "tsft": {
      "description": "present when the driver's radiotap builder writes TSFT (api/radiotap.json)",
      "enum": [
        "absent",
        "present"
      ],
      "x-policy": "a verdict"
    },
    "tx_status": {
      "description": "present when the driver reports an injected frame's TX status (api/radiotap.json tx.status_reports)",
      "enum": [
        "absent",
        "present"
      ],
      "x-policy": "a verdict"
    }
  },
  "required": [
    "flags",
    "active",
    "radiotap_rx",
    "radiotap_tx",
    "tx_status",
    "tsft",
    "capture_engine"
  ],
  "type": "object"
}
```

### OkEnvelope

```json
{
  "additionalProperties": false,
  "description": "changed and previous on write ops (changed null when the state before is unknown); dry_run and would_send on a dry run of a write op, whose result is null (nothing happened) while changed and previous say what the write would do",
  "properties": {
    "api": {
      "$ref": "#/components/schemas/ApiVersions"
    },
    "changed": {
      "type": [
        "boolean",
        "null"
      ]
    },
    "dry_run": {
      "const": true
    },
    "ok": {
      "const": true
    },
    "op": {
      "type": "string"
    },
    "previous": {
      "type": [
        "object",
        "null"
      ]
    },
    "result": {},
    "warnings": {
      "items": {
        "type": "string"
      },
      "type": "array"
    },
    "would_send": {
      "items": {
        "type": "object"
      },
      "type": "array"
    }
  },
  "required": [
    "ok",
    "op",
    "api",
    "result",
    "warnings"
  ],
  "type": "object"
}
```

### OpsList

```json
{
  "additionalProperties": false,
  "properties": {
    "ops": {
      "items": {
        "additionalProperties": false,
        "properties": {
          "available": {
            "type": "boolean"
          },
          "name": {
            "type": "string"
          },
          "privilege": {
            "type": "string"
          },
          "reason": {
            "type": [
              "string",
              "null"
            ]
          },
          "safety": {
            "$ref": "#/components/schemas/Safety"
          },
          "summary": {
            "type": "string"
          }
        },
        "required": [
          "name",
          "summary",
          "safety",
          "privilege",
          "available",
          "reason"
        ],
        "type": "object"
      },
      "type": "array"
    }
  },
  "required": [
    "ops"
  ],
  "type": "object"
}
```

### Params

```json
{
  "additionalProperties": false,
  "properties": {
    "labeled": {
      "type": "boolean"
    },
    "params": {
      "items": {
        "additionalProperties": false,
        "description": "name and value as the module shows them; when labeled, the manifest's type, perm, live, read_after_load, default and text (absent for a parameter the manifest does not know, with a warning)",
        "properties": {
          "default": {
            "type": [
              "string",
              "null"
            ]
          },
          "live": {
            "type": "boolean"
          },
          "name": {
            "type": "string"
          },
          "perm": {
            "type": "string"
          },
          "read_after_load": {
            "type": "boolean"
          },
          "text": {
            "type": "string"
          },
          "type": {
            "type": "string"
          },
          "value": {
            "type": "string"
          }
        },
        "required": [
          "name",
          "value"
        ],
        "type": "object"
      },
      "type": "array"
    }
  },
  "required": [
    "labeled",
    "params"
  ],
  "type": "object"
}
```

### Rtap

```json
{
  "additionalProperties": false,
  "description": "The radiotap fields of api/radiotap.json, parsed. A field the header did not carry is null, never 0. band and modulation come from the CHANNEL flags; rate_kbps only for CCK and OFDM rates; mcs and vht with bw (MHz) and sgi null when the header does not say.",
  "properties": {
    "ampdu_ref": {
      "type": [
        "integer",
        "null"
      ]
    },
    "antenna": {
      "type": [
        "integer",
        "null"
      ]
    },
    "band": {
      "enum": [
        "2ghz",
        "5ghz",
        "6ghz",
        null
      ]
    },
    "chains": {
      "anyOf": [
        {
          "type": "null"
        },
        {
          "items": {
            "additionalProperties": false,
            "properties": {
              "antenna": {
                "type": "integer"
              },
              "signal_dbm": {
                "type": "integer"
              }
            },
            "required": [
              "antenna",
              "signal_dbm"
            ],
            "type": "object"
          },
          "type": "array"
        }
      ]
    },
    "fcs_included": {
      "type": [
        "boolean",
        "null"
      ]
    },
    "fcs_ok": {
      "type": [
        "boolean",
        "null"
      ]
    },
    "flags": {
      "type": [
        "integer",
        "null"
      ]
    },
    "frag": {
      "type": [
        "boolean",
        "null"
      ]
    },
    "freq": {
      "type": [
        "integer",
        "null"
      ]
    },
    "it_len": {
      "minimum": 8,
      "type": "integer"
    },
    "mcs": {
      "anyOf": [
        {
          "type": "null"
        },
        {
          "additionalProperties": false,
          "properties": {
            "bw": {
              "enum": [
                20,
                40,
                null
              ]
            },
            "index": {
              "type": "integer"
            },
            "sgi": {
              "type": [
                "boolean",
                "null"
              ]
            }
          },
          "required": [
            "index",
            "bw",
            "sgi"
          ],
          "type": "object"
        }
      ]
    },
    "modulation": {
      "enum": [
        "cck",
        "ofdm",
        "dyn",
        null
      ]
    },
    "rate_kbps": {
      "type": [
        "integer",
        "null"
      ]
    },
    "rx_flags": {
      "type": [
        "integer",
        "null"
      ]
    },
    "signal_dbm": {
      "type": [
        "integer",
        "null"
      ]
    },
    "vht": {
      "anyOf": [
        {
          "type": "null"
        },
        {
          "additionalProperties": false,
          "properties": {
            "bw": {
              "enum": [
                20,
                40,
                80,
                160,
                null
              ]
            },
            "mcs": {
              "type": "integer"
            },
            "nss": {
              "type": "integer"
            },
            "sgi": {
              "type": [
                "boolean",
                "null"
              ]
            }
          },
          "required": [
            "mcs",
            "nss",
            "bw",
            "sgi"
          ],
          "type": "object"
        }
      ]
    },
    "wep": {
      "type": [
        "boolean",
        "null"
      ]
    }
  },
  "required": [
    "it_len",
    "flags",
    "fcs_included",
    "fcs_ok",
    "wep",
    "frag",
    "freq",
    "band",
    "modulation",
    "rate_kbps",
    "mcs",
    "vht",
    "signal_dbm",
    "antenna",
    "chains",
    "ampdu_ref",
    "rx_flags"
  ],
  "type": "object"
}
```

### Safety

```json
{
  "enum": [
    "read",
    "reversible",
    "disruptive",
    "transmit",
    "persistent"
  ],
  "x-policy": "the SDK's safety classes"
}
```

### Sample

```json
{
  "additionalProperties": false,
  "properties": {
    "capture": {
      "$ref": "#/components/schemas/CaptureReport"
    },
    "frames": {
      "items": {
        "$ref": "#/components/schemas/Frame"
      },
      "type": "array"
    }
  },
  "required": [
    "frames",
    "capture"
  ],
  "type": "object"
}
```
