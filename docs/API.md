<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->

# rtl8814au control API 2.5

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
| `not_our_driver` | the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet) | Use an interface of this driver (iface.list lists only those); the SDK does not manage other drivers' adapters. | no |
| `permission` | the process lacks the capability the error names, or the access to a daemon's control socket (its ctrl_interface GROUP) | Run with the capability the error names (the op's x-privilege; driver.doctor shows what this process has). | no |
| `unsupported` | a requirement of the op (x-requires) does not hold for the loaded module: the driver cannot do this; nothing was sent | Do not retry unchanged. The message names the requirement that does not hold; ops.list and monitor.profile show what the loaded module offers. | no |
| `invalid_argument` | an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached) | Fix the argument the message, the hint or extack names (the op's parameter schemas are in docs/API.md). Do not retry unchanged. | no |
| `busy` | the kernel answered EBUSY, or the SDK saw beforehand that it would (one monitor vif more than the build takes per adapter: api/nl80211.json monitor_vif) | The adapter is in a state that refuses this (it has every monitor vif the build takes, or another program holds it); change that state (iface.del for a vif), then call again. | no |
| `no_device` | the device went away (ENODEV) | The adapter or interface went away (unplugged, module reloaded). Run adapter.list again before any other call. | no |
| `timeout` | the op did not finish within its timeout | Read the state back before retrying; writes are idempotent, so repeating the call is safe. | yes |
| `drift` | strict mode: the module's API MAJOR differs from the SDK's, writes refused | The module was built from another API major than this SDK. Use the SDK from the module's source tree; reads still work. | no |
| `kernel` | any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which | An errno the SDK does not classify; errno, errno_name and extack say which. Report it with the output of driver.identity. | no |
| `wrong_state` | a live state refuses the op: the interface's (the op's x-preconditions) or the loaded module's (a parameter it reads only at load); nothing was sent; the hint names the op, or the module reload, that fixes it | Nothing was sent. Do what this error's own hint names (the op of the x-preconditions' fixed_by, such as iface.set_type, or a module reload with the parameter), then repeat the call. | no |
| `unavailable` | this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there) | Do not retry here. Off Linux, run on the adapter's Linux host; ops.list answers unavailable there too, so the host-free catalog of this build is manifest.get part="catalog" (describe and tools work anywhere). | no |

## Operations

| Op | Python | Safety | Privilege | Idempotent | Since | Summary |
|:---|:---|:---|:---|:---|:---|:---|
| `driver.identity` | `client().driver.identity` | read | none | yes | 1.0 | Which module is loaded and which manifest it was built from: version, srcversion, rtw_api, kernel release, and per adapter its USB identity and the firmware version its chip runs. |
| `driver.doctor` | `client().driver.doctor` | read | none | yes | 1.0 | What this process can do here: its capabilities, the module, the pyroute2 in use, and for each op whether it may run or why not. |
| `ops.list` | `client().ops.list` | read | none | yes | 1.0 | Every op of this catalog with its safety class, privilege and, against the loaded module and this process, available true or the reason it is not. |
| `manifest.get` | `client().manifest.get` | read | none | yes | 1.0 | The manifest the SDK carries: its API id and versions, or one of its files (params, counters, nl80211, radiotap, catalog). |
| `adapter.list` | `client().adapter.list` | read | none | yes | 1.0 | The wiphys bound to this driver, each with its interfaces; wiphys of other drivers are counted, not described. |
| `adapter.capabilities` | `Adapter.capabilities` | read | none | yes | 1.0 | What the loaded module tells cfg80211 about one adapter (split wiphy dump): interface types, commands, ciphers, feature flags, bands and channels, combinations, limits. |
| `iface.list` | `Adapter.iface.list` | read | none | yes | 1.0 | The network interfaces of this driver's adapters: name, index, wiphy, type, MAC. |
| `iface.info` | `Interface.info` | read | none | yes | 1.0 | One interface: type, MAC, operating frequency and width, TX power level, link state. |
| `counters.read` | `Interface.counters.read` | read | none | yes | 1.0 | The driver's ethtool -S counters of an interface, each with kind, scope, unit and domain from the manifest, and the epoch they count in. |
| `station.list` | `Interface.station.list` | read | none | yes | 1.0 | The stations an interface knows (the GET_STATION dump): a station's AP, an AP's clients; per peer signal, rates, packet and byte counts, retries, inactive and connected time, flags and, on a station's link, the AP's beacon parameters, each null when the driver did not report it. |
| `scan.results` | `Interface.scan.results` | read | none | yes | 1.0 | The BSSes an interface's wiphy has seen (the GET_SCAN dump; nothing is scanned): frequency, signal, beacon fields, status, SSID, the information elements raw and as elements with their declared lengths, and whether each entry is fresh. |
| `counters.telemetry` | `Interface.counters.telemetry` | read | none | yes | 1.3 | The phydm tick's computed values for an interface: per-PHY-type FA/CCA/CRC32 counts, the noise histogram, channel load, carrier frequency offset and the gain they were measured at, each raw as the baseband computed it plus what the SDK derives from it (per-second rates, error percentages, kHz), with the state they were computed in and the diff against a previous read. |
| `params.read` | `client().params.read` | read | none | yes | 1.0 | The module parameters of the loaded module as /sys/module/MODULE/parameters shows them, with type, perm, live, read_after_load, default and text from the manifest. |
| `monitor.profile` | `Monitor.profile` | read | none | yes | 1.0 | The capture profile of an interface: which monitor flags the driver honors, which are active, and which radiotap fields this build always, sometimes and never delivers on receive, and honors on injection. |
| `monitor.sample` | `Monitor.sample` | read | CAP_NET_RAW | yes | 1.0 | Read a bounded number of frames from a monitor interface and return each one's radiotap fields as parsed against the manifest, with the kernel's receive timestamp; the raw header and 802.11 bytes on request; a capture report says how the capture ended, what the kernel stored and dropped, and which engine ran. |
| `monitor.inject` | `Monitor.inject` | transmit | CAP_NET_RAW | no | 1.0 | Send frames out of a monitor interface: every one behind a radiotap header carrying the transmit vector this driver honors (a legacy rate, an HT MCS or a VHT vector, no-ACK, a retry count), a plan of frames sent once or count times, paced or flat out, from a list of frames or a capture file; the answer counts what the kernel accepted. |
| `monitor.capture` | `Monitor.capture` | read | CAP_NET_RAW | no | 1.0 | Capture frames from a monitor interface into a new pcap or pcapng file until a bound is reached (a duration, a frame count or a file size; at least one is required), and return what was written with the capture report. The frames go from the kernel's ring to the file unparsed; a pcapng file names the module that captured it (rtw_api, srcversion, capture profile) in its interface block. |
| `monitor.exchange` | `Monitor.exchange` | transmit | CAP_NET_RAW | no | 1.0 | Send frames out of a monitor interface and collect what answers them: the capture of the same interface is open before the send, and every frame the match rule takes within the window after the last send comes back with its kernel receive time and its delta from the send, with whether the radio heard its own frames come back. |
| `link.set_state` | `Interface.link.set_state` | disruptive | CAP_NET_ADMIN | yes | 1.0 | Bring an interface up or down (rtnetlink, as ip link set up/down). |
| `iface.set_type` | `Interface.set_type` | disruptive | CAP_NET_ADMIN | yes | 1.0 | Change an interface's type (`iftype`: station, monitor, ap, adhoc), as iw dev IF set type. A type change to monitor starts with no monitor flags. |
| `iface.set_monitor_flags` | `Interface.set_monitor_flags` | reversible | CAP_NET_ADMIN | yes | 1.0 | Set the monitor flags of a monitor interface, as iw dev IF set monitor FLAGS: the flags given replace the old ones ([] clears them). v1 offers fcsfail only, the one flag this driver reads; it is refused (nothing sent) on a module that does not read it, and so is any request on the monitor vif of such a module (its driver would apply it to the adapter's interface). On a module that reads no flag, [] is already in force: nothing is sent (the driver would re-open the interface for it). |
| `iface.set_channel` | `Interface.set_channel` | reversible | CAP_NET_ADMIN | yes | 1.0 | Tune a monitor interface: frequency in MHz, width in MHz and, where the frequency alone does not say it, the center frequency; the frequencies and widths this adapter offers now are in adapter.capabilities, and any other is refused before sending with invalid_argument (a channel the regulatory domain disables too, as the kernel would answer EINVAL). The result is the channel read back from the driver. |
| `iface.add_monitor` | `Adapter.iface.add_monitor` | reversible | CAP_NET_ADMIN | yes | 1.0 | Add a monitor vif on an adapter, as iw dev IF interface add NAME type monitor [flags]. One more vif than the driver takes per adapter (api/nl80211.json monitor_vif) is busy: refused before sending on a module this manifest describes, by the kernel on any other. |
| `iface.del` | `Interface.del_` | disruptive | CAP_NET_ADMIN | yes | 1.0 | Delete a virtual interface (a monitor vif), as iw dev IF del. Deleting one that is not there reports changed false. |
| `iface.set_txpower` | `Interface.set_txpower` | reversible | CAP_NET_ADMIN | yes | 1.0 | Set the TX power, as iw dev IF set txpower auto \| limit MBM \| fixed MBM, in nl80211's words: automatic = the power the calibration, the power-by-rate table and the driver's default offset give each rate; limited = the same, no rate above mbm; fixed = every rate at mbm. The power is per transmit path, in mBm (1/100 dBm). This driver keeps one power per adapter (scope adapter): every interface of the adapter changes. The result reads back the power in force (tx_power_mbm, as iface.info shows it), never echoes the request. |
| `reg.get` | `Adapter.reg.get` | read | none | yes | 1.0 | The regulatory domain in force, as iw reg get: the kernel's global domain (alpha2, DFS region, rules), and per adapter of this driver the domain the wiphy holds of its own (this driver registers a custom domain) and its channels as the kernel has them now (disabled, no_ir, radar, the limit flags, max TX power, DFS state), with the driver's channel plan in force (plan) when the module reports it. |
| `reg.set` | `client().reg.set` | persistent | CAP_NET_ADMIN | yes | 1.0 | Tell the kernel the country to use, as iw reg set ALPHA2 (00 = world): a user regulatory hint, system-wide, for every wireless adapter of the machine. The kernel applies a hint asynchronously and may drop it (a code its regulatory database lacks, a hint that comes while an earlier one is not yet applied); the op sends it, waits for the global domain to change and for each adapter that reports its channel plan to take the country, then reads the domain back with the adapters' channels. The result says what the kernel has in force, not what was asked. |
| `params.set` | `client().params.set` | reversible | root | yes | 1.0 | Write a module parameter the driver reads after load (params.read shows it as live: true) through /sys/module/MODULE/parameters, and read it back. A parameter read only at load, or read-only, is refused with nothing written (wrong_state: the module is loaded); its hint says how to set it at load. In force until the module is reloaded. |
| `iface.set_power_save` | `Interface.set_power_save` | reversible | CAP_NET_ADMIN | yes | 1.0 | Turn power save on or off, as iw dev IF set power_save on \| off: the state cfg80211 keeps for the interface (GET_POWER_SAVE reads it back). A build of the driver with power save (LPS) enters it while the interface is a station linked to an AP; a build without it (the default) takes the request too and never sleeps: the state read back is the request, not what the radio does. |
| `iface.set_mac` | `Interface.set_mac` | disruptive | CAP_NET_ADMIN | yes | 1.0 | Set an interface's MAC address, as ip link set IF address MAC: the driver takes it only while the interface is down, and the address is read back from GET_INTERFACE. |
| `scan.run` | `Interface.scan.run` | transmit | CAP_NET_ADMIN | yes | 1.0 | Scan for BSSes, as iw dev IF scan: an active scan probes for the SSIDs given (by default any), a passive one listens; the op waits for the scan to end within the call's timeout and answers the scan results, each entry marked fresh when it was seen since the trigger. |
| `sta.status` | `Interface.sta.status` | read | none | yes | 1.0 | The station state wpa_supplicant reports for an interface of this driver (its STATUS over the control socket): wpa_state, the BSS (bssid, ssid, freq), the network in use (network_id, and ours when sta.connect added it), key management, the pairwise and group ciphers, and the IP address when the daemon knows one. |
| `ap.status` | `Interface.ap.status` | read | none | yes | 1.0 | The access point hostapd runs on an interface of this driver (its STATUS and station list over the control socket): state, the BSS (ssid, bssid, freq, channel) and every associated client with its flags (AUTH, ASSOC, AUTHORIZED, ...), AID, signal, inactivity and connected time. |
| `sta.connect` | `Interface.sta.connect` | disruptive | CAP_NET_ADMIN | yes | 1.0 | Join a network through the wpa_supplicant running on an interface of this driver: add the network (ssid, the key management of its security, the passphrase, management frame protection, optionally a BSSID and a frequency), select it, and wait for wpa_supplicant to report the outcome. The result is the station state after it (as sta.status shows it). |
| `sta.disconnect` | `Interface.sta.disconnect` | disruptive | CAP_NET_ADMIN | yes | 1.0 | Disconnect the station wpa_supplicant runs on an interface of this driver (DISCONNECT) and remove the networks sta.connect added (REMOVE_NETWORK, by id, only those whose id_str is rtl8814au); the result is the station state after it (as sta.status shows it). |
| `events.watch` | `Adapter.events.watch` | read | none | yes | 1.0 | Watch one adapter for a bounded time and deliver its events: from nl80211's mlme multicast group a connect result (its status code, or the timeout and its reason), a roam, a disconnect (its reason when the kernel sent one, and who ended it), a station joining or leaving, a channel switch (started and done) and a MIC failure; from its config group an interface added, removed or changed in type; from its regulatory group a regulatory change; from rtnetlink's link group a link going up or down; and, by polling the interfaces' channels, a channel change no message reports; each event says whether this driver or only the kernel can have sent it, or the SDK's poll observed it. |
| `adapter.wiphy_params` | `Adapter.wiphy_params` | read | none | yes | 1.5 | Read the wiphy parameters in force, as iw phy PHY info shows them: the short and long retry limits (transmissions of a frame), the RTS and fragmentation thresholds (bytes; null is off) and the coverage class, with the raw nl80211 values beside. |
| `adapter.set_wiphy_params` | `Adapter.set_wiphy_params` | reversible | CAP_NET_ADMIN | yes | 1.5 | Set the wiphy parameters, as iw phy PHY set retry short N long N \| rts N\|off \| frag N\|off \| coverage N: one NL80211_CMD_SET_WIPHY with what is given, taken whole or refused whole, then the values in force read back (adapter.wiphy_params). |
| `iface.set_bitrates` | `Interface.set_bitrates` | reversible | CAP_NET_ADMIN | yes | 1.5 | Set or clear the TX rate mask of an interface, as iw dev IF set bitrates legacy-2.4 ... ht-mcs-5 ... vht-mcs-5 ... sgi-5 \| lgi-5 (none: clear): per band, the legacy rates (Mbps), HT MCS indexes, VHT MCS per stream and the guard interval rate adaptation may pick from. A field not given keeps every rate of the band; no bands clears the mask. |
| `iface.send_frame` | `Interface.send_frame` | transmit | CAP_NET_ADMIN | no | 1.6 | Send one management frame through cfg80211's own transmit path (NL80211_CMD_FRAME, the command wpa_supplicant and hostapd use for theirs): the caller's bytes go to the kernel as they are, on the interface's channel or on the frequency given, and the op answers the cookie the kernel's reply names for the frame and its TX status (acked or not) as the driver reported it, within the call's timeout. |
| `counters.watch` | `Interface.counters.watch` | read | none | yes | 1.3 | Two reads of an interface's counters a window apart: their deltas, and the share of A-MPDUs that lost their first MPDU. |
| `station.link` | `Interface.station.link` | read | none | yes | 1.3 | What `iw dev IF link` prints, from nl80211 alone: the BSS the interface is linked to (BSSID, SSID, frequency, beacon interval) and that AP's own entry (signal, rates, counts); not linked is a normal answer. |

### driver.identity

Which module is loaded and which manifest it was built from: version, srcversion, rtw_api, kernel release, and per adapter its USB identity and the firmware version its chip runs.

Per adapter the op reads the version of the firmware the chip runs as the module reports it in ethtool's driver information (`ethtool -i`, fw_version); this release's module reports it. The field is null when the module reports none: the chip runs none (the driver loads the firmware when the adapter's first interface is brought up and powers an idle adapter off), the loaded module was built before it reported the firmware, or no interface of the adapter answers ethtool (a monitor vif answers none).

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
| Transport | nl80211 `{"attrs": [], "cmd": "NL80211_CMD_GET_INTERFACE"}` |
| Transport | ethtool `{"requests": ["ETHTOOL_GDRVINFO"]}` |
| Errors | `invalid_argument`, `no_device`, `timeout`, `kernel`, `unavailable` |

Parameters: none.

Result `identity`: [Identity](#identity)

Example: the module, loaded

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: ethtool_drvinfo, ethtool_values, files (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `driver.identity`, args `{}`.

CLI: `python -m rtl8814au driver.identity`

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
      "wiphy": 207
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
    "rtw_api": "1.6+0512b244a009",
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
| Errors | `invalid_argument`, `no_device`, `timeout`, `kernel`, `unavailable` |

Parameters: none.

Result `doctor`: [Doctor](#doctor)

Example: a process without privileges

Generated by python/tests/catalog_examples.py from the recordings get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `driver.doctor`, args `{}`.

CLI: `python -m rtl8814au driver.doctor`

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
    "rtw_api": "1.6+0512b244a009"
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
    "adapter.set_wiphy_params": {
      "may_run": false,
      "reason": "this process lacks CAP_NET_ADMIN"
    },
    "adapter.wiphy_params": {
      "may_run": true,
      "reason": null
    },
    "ap.status": {
      "may_run": true,
      "reason": null
    },
    "counters.read": {
      "may_run": true,
      "reason": null
    },
    "counters.telemetry": {
      "may_run": true,
      "reason": null
    },
    "counters.watch": {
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
    "events.watch": {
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
    "iface.send_frame": {
      "may_run": false,
      "reason": "this process lacks CAP_NET_ADMIN"
    },
    "iface.set_bitrates": {
      "may_run": false,
      "reason": "this process lacks CAP_NET_ADMIN"
    },
    "iface.set_channel": {
      "may_run": false,
      "reason": "this process lacks CAP_NET_ADMIN"
    },
    "iface.set_mac": {
      "may_run": false,
      "reason": "this process lacks CAP_NET_ADMIN"
    },
    "iface.set_monitor_flags": {
      "may_run": false,
      "reason": "this process lacks CAP_NET_ADMIN"
    },
    "iface.set_power_save": {
      "may_run": false,
      "reason": "this process lacks CAP_NET_ADMIN"
    },
    "iface.set_txpower": {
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
      "reason": "this process lacks CAP_NET_RAW"
    },
    "monitor.exchange": {
      "may_run": false,
      "reason": "this process lacks CAP_NET_RAW"
    },
    "monitor.inject": {
      "may_run": false,
      "reason": "this process lacks CAP_NET_RAW"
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
    },
    "params.set": {
      "may_run": true,
      "reason": null
    },
    "reg.get": {
      "may_run": true,
      "reason": null
    },
    "reg.set": {
      "may_run": false,
      "reason": "this process lacks CAP_NET_ADMIN"
    },
    "scan.results": {
      "may_run": true,
      "reason": null
    },
    "scan.run": {
      "may_run": false,
      "reason": "this process lacks CAP_NET_ADMIN"
    },
    "sta.connect": {
      "may_run": false,
      "reason": "this process lacks CAP_NET_ADMIN"
    },
    "sta.disconnect": {
      "may_run": false,
      "reason": "this process lacks CAP_NET_ADMIN"
    },
    "sta.status": {
      "may_run": true,
      "reason": null
    },
    "station.link": {
      "may_run": true,
      "reason": null
    },
    "station.list": {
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
| Errors | `invalid_argument`, `no_device`, `timeout`, `kernel`, `unavailable` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `available_only` | no | `{"default": false, "type": "boolean"}` | - |
| `safety` | no | [Safety](#safety) | set by the SDK (the SDK's safety classes): one of "read", "reversible", "disruptive", "transmit", "persistent" |

Result `ops`: [OpsList](#opslist)

Example: the read ops, for a process without privileges

Generated by python/tests/catalog_examples.py from the recordings get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `ops.list`, args `{"safety": "read"}`.

CLI: `python -m rtl8814au ops.list --args '{"safety": "read"}'`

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
      "summary": "Which module is loaded and which manifest it was built from: version, srcversion, rtw_api, kernel release, and per adapter its USB identity and the firmware version its chip runs."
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
      "name": "station.list",
      "privilege": "none",
      "reason": null,
      "safety": "read",
      "summary": "The stations an interface knows (the GET_STATION dump): a station's AP, an AP's clients; per peer signal, rates, packet and byte counts, retries, inactive and connected time, flags and, on a station's link, the AP's beacon parameters, each null when the driver did not report it."
    },
    {
      "available": true,
      "name": "scan.results",
      "privilege": "none",
      "reason": null,
      "safety": "read",
      "summary": "The BSSes an interface's wiphy has seen (the GET_SCAN dump; nothing is scanned): frequency, signal, beacon fields, status, SSID, the information elements raw and as elements with their declared lengths, and whether each entry is fresh."
    },
    {
      "available": true,
      "name": "counters.telemetry",
      "privilege": "none",
      "reason": null,
      "safety": "read",
      "summary": "The phydm tick's computed values for an interface: per-PHY-type FA/CCA/CRC32 counts, the noise histogram, channel load, carrier frequency offset and the gain they were measured at, each raw as the baseband computed it plus what the SDK derives from it (per-second rates, error percentages, kHz), with the state they were computed in and the diff against a previous read."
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
      "reason": "this process lacks CAP_NET_RAW",
      "safety": "read",
      "summary": "Capture frames from a monitor interface into a new pcap or pcapng file until a bound is reached (a duration, a frame count or a file size; at least one is required), and return what was written with the capture report. The frames go from the kernel's ring to the file unparsed; a pcapng file names the module that captured it (rtw_api, srcversion, capture profile) in its interface block."
    },
    {
      "available": true,
      "name": "reg.get",
      "privilege": "none",
      "reason": null,
      "safety": "read",
      "summary": "The regulatory domain in force, as iw reg get: the kernel's global domain (alpha2, DFS region, rules), and per adapter of this driver the domain the wiphy holds of its own (this driver registers a custom domain) and its channels as the kernel has them now (disabled, no_ir, radar, the limit flags, max TX power, DFS state), with the driver's channel plan in force (plan) when the module reports it."
    },
    {
      "available": true,
      "name": "sta.status",
      "privilege": "none",
      "reason": null,
      "safety": "read",
      "summary": "The station state wpa_supplicant reports for an interface of this driver (its STATUS over the control socket): wpa_state, the BSS (bssid, ssid, freq), the network in use (network_id, and ours when sta.connect added it), key management, the pairwise and group ciphers, and the IP address when the daemon knows one."
    },
    {
      "available": true,
      "name": "ap.status",
      "privilege": "none",
      "reason": null,
      "safety": "read",
      "summary": "The access point hostapd runs on an interface of this driver (its STATUS and station list over the control socket): state, the BSS (ssid, bssid, freq, channel) and every associated client with its flags (AUTH, ASSOC, AUTHORIZED, ...), AID, signal, inactivity and connected time."
    },
    {
      "available": true,
      "name": "events.watch",
      "privilege": "none",
      "reason": null,
      "safety": "read",
      "summary": "Watch one adapter for a bounded time and deliver its events: from nl80211's mlme multicast group a connect result (its status code, or the timeout and its reason), a roam, a disconnect (its reason when the kernel sent one, and who ended it), a station joining or leaving, a channel switch (started and done) and a MIC failure; from its config group an interface added, removed or changed in type; from its regulatory group a regulatory change; from rtnetlink's link group a link going up or down; and, by polling the interfaces' channels, a channel change no message reports; each event says whether this driver or only the kernel can have sent it, or the SDK's poll observed it."
    },
    {
      "available": true,
      "name": "adapter.wiphy_params",
      "privilege": "none",
      "reason": null,
      "safety": "read",
      "summary": "Read the wiphy parameters in force, as iw phy PHY info shows them: the short and long retry limits (transmissions of a frame), the RTS and fragmentation thresholds (bytes; null is off) and the coverage class, with the raw nl80211 values beside."
    },
    {
      "available": true,
      "name": "counters.watch",
      "privilege": "none",
      "reason": null,
      "safety": "read",
      "summary": "Two reads of an interface's counters a window apart: their deltas, and the share of A-MPDUs that lost their first MPDU."
    },
    {
      "available": true,
      "name": "station.link",
      "privilege": "none",
      "reason": null,
      "safety": "read",
      "summary": "What `iw dev IF link` prints, from nl80211 alone: the BSS the interface is linked to (BSSID, SSID, frequency, beacon interval) and that AP's own entry (signal, rates, counts); not linked is a normal answer."
    }
  ]
}
```

### manifest.get

The manifest the SDK carries: its API id and versions, or one of its files (params, counters, nl80211, radiotap, catalog).

The result is the part itself. With part `catalog` the result is the catalog object: `info`, `methods`, `components`, `x-envelope` and `x-error-codes` at the result's top level, its `openrpc` field only the version string.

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

Op `manifest.get`, args `{}`.

CLI: `python -m rtl8814au manifest.get`

Its `result`:

```json
{
  "catalog": "2.5",
  "major": 1,
  "minor": 6,
  "package": "1.2.5",
  "rtw_api": "1.6+0512b244a009"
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
| Errors | `permission`, `invalid_argument`, `no_device`, `timeout`, `kernel`, `unavailable` |

Parameters: none.

Result `adapters`: [AdapterList](#adapterlist)

Example: an adapter of this driver beside one of another

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, foreign_wiphy (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `adapter.list`, args `{}`.

CLI: `python -m rtl8814au adapter.list`

Its `result`:

```json
{
  "adapters": [
    {
      "interfaces": [
        "wlan0"
      ],
      "phy": "phy0",
      "wiphy": 207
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
| Errors | `not_found`, `not_our_driver`, `invalid_argument`, `no_device`, `timeout`, `kernel`, `unavailable` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `adapter` | yes | [AdapterRef](#adapterref) | - |

Result `capabilities`: [Capabilities](#capabilities)

Example: what the adapter offers now

Generated by python/tests/catalog_examples.py from the recordings get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `adapter.capabilities`, args `{"adapter": "phy0"}`.

CLI: `python -m rtl8814au adapter.capabilities --args '{"adapter": "phy0"}'`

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
  "ext_features": [],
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
  "wiphy": 207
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
| Errors | `not_found`, `not_our_driver`, `invalid_argument`, `no_device`, `timeout`, `kernel`, `unavailable` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `adapter` | no | [AdapterRef](#adapterref) | - |

Result `interfaces`: [IfaceList](#ifacelist)

Example: the adapter's interface

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `iface.list`, args `{}`.

CLI: `python -m rtl8814au iface.list`

Its `result`:

```json
{
  "interfaces": [
    {
      "ifindex": 319,
      "ifname": "wlan0",
      "iftype": "monitor",
      "mac": "02:00:00:00:00:01",
      "wiphy": 207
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
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_IFINDEX"], "cmd": "NL80211_CMD_GET_POWER_SAVE"}` |
| Transport | ethtool `{"requests": ["ETHTOOL_GSSET_INFO", "ETHTOOL_GSTRINGS", "ETHTOOL_GSTATS"]}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_SPLIT_WIPHY_DUMP"], "cmd": "NL80211_CMD_GET_WIPHY"}` |
| Transport | sysfs `{"paths": ["/sys/class/ieee80211/*/device/driver/module"]}` |
| Errors | `not_found`, `not_our_driver`, `invalid_argument`, `no_device`, `timeout`, `kernel`, `unavailable` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `ifname` | yes | [Ifname](#ifname) | - |

Result `interface`: [IfaceInfo](#ifaceinfo)

Example: a monitor interface

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: ethtool_values, files, link_state, power_save (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `iface.info`, args `{"ifname": "wlan0"}`.

CLI: `python -m rtl8814au iface.info --args '{"ifname": "wlan0"}'`

Its `result`:

```json
{
  "center_freq1": 2437,
  "channel_max_mbm": null,
  "freq": 2437,
  "ifindex": 319,
  "ifname": "wlan0",
  "iftype": "monitor",
  "mac": "02:00:00:00:00:01",
  "power_save": null,
  "power_save_requested": false,
  "tx_power_mbm": null,
  "up": true,
  "width": "20_noht",
  "wiphy": 207
}
```

### counters.read

The driver's ethtool -S counters of an interface, each with kind, scope, unit and domain from the manifest, and the epoch they count in.

The RX error classes and the counters that hold them. fcs_error is rx_skip_crc_err (air): a frame with a bad FCS that no interface asked for; one delivered because fcsfail was asked for is not counted, its radiotap flags carry the bad FCS. truncated is rx_drop_runt, rx_drop_hdr_short, rx_drop_mgmt_short and rx_drop_data_short (air). length_mismatch is rx_drop_desc_len and rx_drop_agg_chain (usb), and for a whole transfer rx_urb_bad_len (usb). usb_dropped is every receive (rx_) counter of the domain usb, and rx_urb_skbq_drop (host); the domain parameter usb selects them together with the transmit counters of the bus. Those are apart from usb_dropped: tx_urb_err_transient and tx_urb_err_stall (usb) count the bulk-out transfers that failed while the device stayed, their frames lost, and tx_urb_err_last holds the errno of the last one. The baseband's own CRC32 error counters are not among the driver's counters: this driver does not expose them.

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
| Errors | `not_found`, `not_our_driver`, `invalid_argument`, `no_device`, `timeout`, `kernel`, `unavailable` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `ifname` | yes | [Ifname](#ifname) | - |
| `names` | no | `{"items": {"type": "string"}, "type": "array"}` | - |
| `domain` | no | `{"type": "string", "x-live": "a domain api/counters.json labels a counter with (the driver's stat table); counters.read refuses any other"}` | valid values: a domain api/counters.json labels a counter with (the driver's stat table); counters.read refuses any other |

Result `counters`: [Counters](#counters)

Example: the counters of an interface

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: ethtool_values, files (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `counters.read`, args `{"ifname": "wlan0"}`.

CLI: `python -m rtl8814au counters.read --args '{"ifname": "wlan0"}'`

Its `result`:

```json
{
  "counters": [
    {
      "domain": "usb",
      "kind": "counter",
      "name": "rx_drop_agg_chain",
      "scope": "primary",
      "unit": "transfers",
      "value": 1
    },
    {
      "domain": "air",
      "kind": "counter",
      "name": "rx_skip_crc_err",
      "scope": "primary",
      "unit": "frames",
      "value": 2
    },
    {
      "domain": "air",
      "kind": "counter",
      "name": "tx_acked",
      "scope": "interface",
      "unit": "frames",
      "value": 3
    }
  ],
  "epoch": {
    "boot_id": "00000000-0000-4000-8000-000000000000",
    "ifindex": 319,
    "rtw_api": "1.6+0512b244a009",
    "srcversion": "0123456789ABCDEF0123456",
    "usb_devnum": 3
  },
  "labeled": true,
  "read_from": "wlan0"
}
```

### station.list

The stations an interface knows (the GET_STATION dump): a station's AP, an AP's clients; per peer signal, rates, packet and byte counts, retries, inactive and connected time, flags and, on a station's link, the AP's beacon parameters, each null when the driver did not report it.

| | |
|:---|:---|
| Safety | read |
| Privilege | none |
| Idempotent | yes |
| Since | 1.0 |
| Conformance case | `station_list` |
| Python | `Interface(ifname).station.list(*, timeout_ms=None)` |
| Python, client | `client().station.list(ifname, *, timeout_ms=None)` |
| Tool | `rtl8814au_station_list`; options: timeout_ms |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_IFINDEX"], "cmd": "NL80211_CMD_GET_STATION"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_IFINDEX"], "cmd": "NL80211_CMD_GET_INTERFACE"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_SPLIT_WIPHY_DUMP"], "cmd": "NL80211_CMD_GET_WIPHY"}` |
| Transport | sysfs `{"paths": ["/sys/class/ieee80211/*/device/driver/module"]}` |
| Errors | `not_found`, `not_our_driver`, `invalid_argument`, `no_device`, `timeout`, `kernel`, `unavailable` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `ifname` | yes | [Ifname](#ifname) | - |

Result `stations`: [Stations](#stations)

Example: a station joined to an AP

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, get_interface_channel, station_dump (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `station.list`, args `{"ifname": "wlan0"}`.

CLI: `python -m rtl8814au station.list --args '{"ifname": "wlan0"}'`

Its `result`:

```json
{
  "ifname": "wlan0",
  "stations": [
    {
      "bss_param": {
        "beacon_interval_tu": 100,
        "cts_protection": false,
        "dtim_period": 3,
        "short_preamble": false,
        "short_slot_time": true
      },
      "chain_signal_dbm": [
        -40,
        -43
      ],
      "connected_s": 3600,
      "flags": {
        "associated": true,
        "authenticated": true,
        "authorized": true,
        "mfp": false,
        "short_preamble": null,
        "spp_amsdu": null,
        "tdls_peer": null,
        "wme": true
      },
      "inactive_ms": 120,
      "mac": "02:00:00:00:01:01",
      "rx_bitrate": {
        "kbps": 390000,
        "mcs": null,
        "short_gi": false,
        "vht_mcs": 9,
        "vht_nss": 1,
        "width_mhz": 80
      },
      "rx_bytes": 123456,
      "rx_packets": 1000,
      "signal_avg_dbm": null,
      "signal_dbm": -41,
      "tx_bitrate": {
        "kbps": 866700,
        "mcs": null,
        "short_gi": true,
        "vht_mcs": 9,
        "vht_nss": 2,
        "width_mhz": 80
      },
      "tx_bytes": 654321,
      "tx_failed": 3,
      "tx_packets": 900,
      "tx_retries": 12
    }
  ]
}
```

### scan.results

The BSSes an interface's wiphy has seen (the GET_SCAN dump; nothing is scanned): frequency, signal, beacon fields, status, SSID, the information elements raw and as elements with their declared lengths, and whether each entry is fresh.

The kernel's cache holds what scans found per wiphy, so the list may be older than the last scan. An entry's seen time is when the adapter last heard that BSS (the BSS the interface is linked to: the last scan end): the driver reports only the entries heard since its previous report when a scan ends. fresh says whether an entry was heard within max_age_ms, and a warning says when no entry was (or the list is empty). Every field is null when the kernel did not report it, never 0. An element whose declared length runs past the end of the bytes is kept with its declared length and the bytes there (len); a stray last byte is an element with declared_len null.

| | |
|:---|:---|
| Safety | read |
| Privilege | none |
| Idempotent | yes |
| Since | 1.0 |
| Conformance case | `scan_results` |
| Python | `Interface(ifname).scan.results(*, max_age_ms=30000, timeout_ms=None)` |
| Python, client | `client().scan.results(ifname, *, max_age_ms=30000, timeout_ms=None)` |
| Tool | `rtl8814au_scan_results`; options: timeout_ms |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_IFINDEX"], "cmd": "NL80211_CMD_GET_SCAN"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_IFINDEX"], "cmd": "NL80211_CMD_GET_INTERFACE"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_SPLIT_WIPHY_DUMP"], "cmd": "NL80211_CMD_GET_WIPHY"}` |
| Transport | sysfs `{"paths": ["/sys/class/ieee80211/*/device/driver/module"]}` |
| Errors | `not_found`, `not_our_driver`, `invalid_argument`, `no_device`, `timeout`, `kernel`, `unavailable` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `ifname` | yes | [Ifname](#ifname) | - |
| `max_age_ms` | no | `{"default": 30000, "description": "An entry seen at most this many milliseconds ago is fresh.", "minimum": 0, "type": "integer", "x-policy": "a freshness window the SDK applies, not a kernel bound"}` | set by the SDK (a freshness window the SDK applies, not a kernel bound): >= 0 |

Result `scan`: [ScanResults](#scanresults)

Example: one AP a scan found

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, get_interface_channel, scan_dump (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `scan.results`, args `{"ifname": "wlan0"}`.

CLI: `python -m rtl8814au scan.results --args '{"ifname": "wlan0"}'`

Its `result`:

```json
{
  "bsses": [
    {
      "beacon_ies": "000e72746c3838313461752d74657374010482848b96030106",
      "beacon_interval_tu": 100,
      "beacon_tsf": 123456789,
      "bssid": "02:00:00:00:02:01",
      "capability": 1041,
      "chain_signal_dbm": null,
      "elements": [
        {
          "declared_len": 14,
          "hex": "72746c3838313461752d74657374",
          "id": 0,
          "len": 14
        },
        {
          "declared_len": 4,
          "hex": "82848b96",
          "id": 1,
          "len": 4
        },
        {
          "declared_len": 1,
          "hex": "06",
          "id": 3,
          "len": 1
        }
      ],
      "freq_mhz": 2437,
      "fresh": true,
      "ies": "000e72746c3838313461752d74657374010482848b96030106",
      "last_seen_boottime_ns": 5000000000,
      "probe_response_seen": false,
      "seen_ms_ago": 800,
      "signal_mbm": -4100,
      "ssid": "rtl8814au-test",
      "status": null,
      "tsf": 123456789
    }
  ],
  "ifname": "wlan0",
  "max_age_ms": 30000
}
```

### counters.telemetry

The phydm tick's computed values for an interface: per-PHY-type FA/CCA/CRC32 counts, the noise histogram, channel load, carrier frequency offset and the gain they were measured at, each raw as the baseband computed it plus what the SDK derives from it (per-second rates, error percentages, kHz), with the state they were computed in and the diff against a previous read.

The driver's periodic analysis tick (phydm) computes these every tick (the tick's own period, the phydm_period_ms row) from the baseband's own reports; it copies them into a per-device record the reader reads without waiting, so a read never makes the chip do anything: it is the ethtool -S telemetry rows (the rows the manifest names fa_*, cca_*, crc_*, nhm_*, clm_*, cfo_*, phydm_*, edcca_on), gathered and made readable. raw is those rows only, named and scaled as the table documents them (a row the manifest marks signed comes back signed, not as ethtool's u64); derived is what the SDK computes from raw with no other input: per-second rates (fa and cca counts over the tick's period: the span between two reads only when previous names the immediately preceding tick, else the nominal period, which the answer flags when the reads are further apart), CRC pass/fail shares per PHY type, busy and noise percentages, the histogram bins on a percent scale, and the offset phydm itself averaged, in signed kHz, with the crystal cap it produced. age says how long ago the tick that filled these values ran (the tick stamps CLOCK_BOOTTIME, /proc/uptime counts in the same clock): a stopped tick keeps its last values, and age.stale says when that is what you are reading. The rows are per-tick gauges: two reads see different values even with no traffic change, and a gauge that went down between reads is not a counter wrap (since says what the difference means). cfo is tracked only while a station interface is associated: unavailable says when it means nothing. in_force names the state the values were computed in (interface type, link, association, channel, the baseband's energy-detect flag, what the module parameters asked for) so a reader can tell a telemetry value from a measurement of the live channel.

| | |
|:---|:---|
| Safety | read |
| Privilege | none |
| Idempotent | yes |
| Since | 1.3 |
| Conformance case | `counters_telemetry` |
| Python | `Interface(ifname).counters.telemetry(*, previous=None, timeout_ms=None)` |
| Python, client | `client().counters.telemetry(ifname, *, previous=None, timeout_ms=None)` |
| Tool | `rtl8814au_counters_telemetry`; options: timeout_ms |
| Transport | ethtool `{"requests": ["ETHTOOL_GDRVINFO", "ETHTOOL_GSSET_INFO", "ETHTOOL_GSTRINGS", "ETHTOOL_GSTATS"]}` |
| Transport | rtnetlink |
| Transport | sysfs `{"paths": ["/sys/module/MODULE/srcversion", "/sys/module/MODULE/parameters/rtw_adaptivity_en", "/sys/module/MODULE/parameters/rtw_phydm_hold", "/sys/class/ieee80211/*/device/driver/module", "/sys/class/ieee80211/*/device/../devnum"]}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_IFINDEX"], "cmd": "NL80211_CMD_GET_STATION"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_IFINDEX"], "cmd": "NL80211_CMD_GET_INTERFACE"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_IFINDEX"], "cmd": "NL80211_CMD_GET_STATION"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_SPLIT_WIPHY_DUMP"], "cmd": "NL80211_CMD_GET_WIPHY"}` |
| Transport | procfs `{"paths": ["/proc/sys/kernel/random/boot_id", "/proc/uptime"]}` |
| Errors | `not_found`, `not_our_driver`, `invalid_argument`, `no_device`, `timeout`, `kernel`, `unavailable` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `ifname` | yes | [Ifname](#ifname) | - |
| `previous` | no | `{"additionalProperties": false, "properties": {"epoch": {"$ref": "#/components/schemas/Epoch"}, "raw": {"additionalProperties": {"type": "integer"}, "type": "object"}, "tick": {"type": ["integer", "null"]}, "tick_ns": {"type": ["integer", "null"]}}, "required": ["tick", "tick_ns", "raw", "epoch"], "type": "object"}` | - |

Result `telemetry`: [Telemetry](#telemetry)

Example: one tick's telemetry of an interface

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: ethtool_values, files, link_state (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `counters.telemetry`, args `{"ifname": "wlan0"}`.

CLI: `python -m rtl8814au counters.telemetry --args '{"ifname": "wlan0"}'`

Its `result`:

```json
{
  "age": {
    "ms": 2000,
    "stale": false
  },
  "derived": {
    "cca_per_s": {
      "cck": 100.0,
      "ofdm": 50.0
    },
    "cfo": {
      "adjusted": true,
      "crystal_cap": 126,
      "khz": -3000
    },
    "clm": {
      "busy_ms": 10.0,
      "busy_pct": 23,
      "period_ms": 40.0
    },
    "crc": {
      "all": {
        "err_pct": 8.22,
        "total_ppdus": 2250
      },
      "cck": {
        "err_pct": 10.0,
        "total_ppdus": 1000
      },
      "ht": {
        "err_pct": 10.0,
        "total_ppdus": 100
      },
      "ofdm": {
        "err_pct": 5.0,
        "total_ppdus": 1000
      },
      "vht": {
        "err_pct": 20.0,
        "total_ppdus": 100
      }
    },
    "edcca_on": true,
    "fa_per_s": {
      "cck": 400.0,
      "ofdm": 200.0
    },
    "nhm": {
      "bins_pct": [
        4.71,
        4.31,
        3.92,
        3.53,
        3.14,
        2.75,
        2.35,
        1.96,
        1.57,
        1.18,
        0.78,
        0.39
      ],
      "igi": 94,
      "noise_pct": 7,
      "period_ms": 2.0
    }
  },
  "epoch": {
    "boot_id": "00000000-0000-4000-8000-000000000000",
    "ifindex": 319,
    "rtw_api": "1.6+0512b244a009",
    "srcversion": "0123456789ABCDEF0123456",
    "usb_devnum": 3
  },
  "in_force": {
    "adaptivity_en_requested": null,
    "associated": null,
    "freq_mhz": 2437,
    "iftype": "monitor",
    "phydm_hold_requested": null,
    "up": true,
    "width": "20_noht"
  },
  "labeled": true,
  "period_ms": {
    "nominal": 2000,
    "observed": null,
    "used": 2000
  },
  "raw": {
    "cca_cck": 200,
    "cca_ofdm": 100,
    "cfo_adjusted": 1,
    "cfo_crystal_cap": 126,
    "cfo_khz": -3000,
    "clm_period": 10000,
    "clm_ratio": 23,
    "clm_result": 2500,
    "clm_stamp": 44,
    "crc_err_all": 185,
    "crc_err_cck": 100,
    "crc_err_ht": 10,
    "crc_err_ofdm": 50,
    "crc_err_vht": 20,
    "crc_ok_all": 2065,
    "crc_ok_cck": 900,
    "crc_ok_ht": 90,
    "crc_ok_ofdm": 950,
    "crc_ok_vht": 80,
    "edcca_on": 1,
    "fa_cck": 800,
    "fa_ofdm": 400,
    "nhm_bin_00": 12,
    "nhm_bin_01": 11,
    "nhm_bin_02": 10,
    "nhm_bin_03": 9,
    "nhm_bin_04": 8,
    "nhm_bin_05": 7,
    "nhm_bin_06": 6,
    "nhm_bin_07": 5,
    "nhm_bin_08": 4,
    "nhm_bin_09": 3,
    "nhm_bin_10": 2,
    "nhm_bin_11": 1,
    "nhm_divider": 2,
    "nhm_igi": 94,
    "nhm_incl_cca": 1,
    "nhm_incl_txon": 0,
    "nhm_period": 500,
    "nhm_ratio": 7,
    "nhm_stamp": 33,
    "nhm_sum": 118,
    "nhm_th_00": 90,
    "nhm_th_01": 87,
    "nhm_th_02": 84,
    "nhm_th_03": 81,
    "nhm_th_04": 78,
    "nhm_th_05": 75,
    "nhm_th_06": 72,
    "nhm_th_07": 69,
    "nhm_th_08": 66,
    "nhm_th_09": 63,
    "nhm_th_10": 60,
    "phydm_fa_fresh": 1,
    "phydm_inits": 0,
    "phydm_period_ms": 2000,
    "phydm_tick": 41,
    "phydm_tick_ns": 82000000000,
    "phydm_ticked": 1
  },
  "read_from": "wlan0",
  "since": null,
  "tick": 41,
  "tick_ns": 82000000000,
  "unavailable": {
    "cfo": "the carrier frequency offset is tracked only while a station interface is associated; wlan0 is a monitor interface"
  },
  "unsupported": []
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
| Errors | `not_found`, `invalid_argument`, `timeout`, `kernel`, `unavailable` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `names` | no | `{"items": {"type": "string"}, "type": "array"}` | - |

Result `params`: [Params](#params)

Example: one parameter

Generated by python/tests/catalog_examples.py from no kernel answer; modeled, not yet recorded: files (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `params.read`, args `{"names": ["rtw_drv_log_level"]}`.

CLI: `python -m rtl8814au params.read --args '{"names": ["rtw_drv_log_level"]}'`

Its `result`:

```json
{
  "labeled": true,
  "params": [
    {
      "default": "1",
      "live": true,
      "name": "rtw_drv_log_level",
      "perm": "0644",
      "read_after_load": true,
      "text": "Log level: 0 = none, 1 = always ... 5 = debug; 6 and above count as 5 (see above)",
      "type": "uint",
      "value": "1"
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
| Errors | `not_found`, `not_our_driver`, `invalid_argument`, `no_device`, `timeout`, `kernel`, `unavailable` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `ifname` | yes | [Ifname](#ifname) | - |

Result `profile`: [MonitorProfile](#monitorprofile)

Example: the module of this tree

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: ethtool_values, fcsfail_gauges, files (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `monitor.profile`, args `{"ifname": "wlan0"}`.

CLI: `python -m rtl8814au monitor.profile --args '{"ifname": "wlan0"}'`

Its `result`:

```json
{
  "active": {
    "fcsfail_if": false,
    "fcsfail_vif": false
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
    "fcsfail": "honored",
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
      },
      {
        "condition": "!left && vendor",
        "field": "vendor"
      },
      {
        "condition": "!left && vendor",
        "field": "quality"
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

Op `monitor.profile`, args `{"ifname": "wlan0"}`.

CLI: `python -m rtl8814au monitor.profile --args '{"ifname": "wlan0"}'`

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
  "radiotap_rx": null,
  "radiotap_tx": null,
  "tsft": "unknown",
  "tx_status": "unknown"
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
| Transport | rtnetlink |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_IFINDEX"], "cmd": "NL80211_CMD_GET_INTERFACE"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_SPLIT_WIPHY_DUMP"], "cmd": "NL80211_CMD_GET_WIPHY"}` |
| Transport | sysfs `{"paths": ["/sys/class/ieee80211/*/device/driver/module"]}` |
| Requires | `{"iftype": "monitor"}` |
| Precondition | `{"fixed_by": "iface.set_type", "iface_type": "monitor"}` |
| Precondition | `{"fixed_by": "link.set_state", "link": "up"}` |
| Errors | `not_found`, `not_our_driver`, `permission`, `unsupported`, `invalid_argument`, `no_device`, `timeout`, `kernel`, `wrong_state`, `unavailable` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `ifname` | yes | [Ifname](#ifname) | - |
| `max_frames` | no | `{"default": 16, "maximum": 1000, "minimum": 1, "type": "integer", "x-policy": "an SDK bound on one call's work"}` | set by the SDK (an SDK bound on one call's work): 1..1000 |
| `wait_ms` | no | `{"default": 2000, "maximum": 60000, "minimum": 1, "type": "integer", "x-policy": "an SDK bound on one call's wait"}` | set by the SDK (an SDK bound on one call's wait): 1..60000 |
| `payload` | no | `{"default": false, "type": "boolean"}` | - |

Result `sample`: [Sample](#sample)

Example: on a station interface

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, get_interface_channel (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `monitor.sample`, args `{"ifname": "wlan0"}`.

CLI: `python -m rtl8814au monitor.sample --args '{"ifname": "wlan0"}'`

Refused, nothing sent; the error envelope (abridged):

```json
{
  "error": {
    "code": "wrong_state",
    "hint": "make it a monitor interface first with iface.set_type {\"ifname\": \"wlan0\", \"iftype\": \"monitor\"}, which is disruptive: allow it (CLI --allow disruptive, Python allow=['disruptive'], MCP \"allow\": [\"disruptive\"])"
  },
  "ok": false,
  "op": "monitor.sample"
}
```

Example: a monitor interface whose link is down

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, link_state (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `monitor.sample`, args `{"ifname": "wlan0"}`.

CLI: `python -m rtl8814au monitor.sample --args '{"ifname": "wlan0"}'`

Refused, nothing sent; the error envelope (abridged):

```json
{
  "error": {
    "code": "wrong_state",
    "hint": "bring it up first with link.set_state {\"ifname\": \"wlan0\", \"up\": true}, which is disruptive: allow it (CLI --allow disruptive, Python allow=['disruptive'], MCP \"allow\": [\"disruptive\"])"
  },
  "ok": false,
  "op": "monitor.sample"
}
```

### monitor.inject

Send frames out of a monitor interface: every one behind a radiotap header carrying the transmit vector this driver honors (a legacy rate, an HT MCS or a VHT vector, no-ACK, a retry count), a plan of frames sent once or count times, paced or flat out, from a list of frames or a capture file; the answer counts what the kernel accepted.

An injected frame goes out through the same channel access (CSMA/CA) as every other frame, so an injected ACK lands whenever the medium allows, never at SIFS: fine for a tool that runs its own handshake, useless as an acknowledgment to a live AP.

| | |
|:---|:---|
| Safety | transmit |
| Privilege | CAP_NET_RAW |
| Idempotent | no |
| Since | 1.0 |
| Conformance case | `monitor_inject` |
| Python | `Monitor(ifname).inject(*, frames=None, pcap=None, count=1, interval_ms=0, tx=None, dry_run=False, allow=(), timeout_ms=None)` |
| Python, client | `client().monitor.inject(ifname, *, frames=None, pcap=None, count=1, interval_ms=0, tx=None, dry_run=False, allow=(), timeout_ms=None)` |
| Tool | `rtl8814au_monitor_inject`; options: dry_run, allow, timeout_ms |
| Transport | packet `{"socket": "AF_PACKET SOCK_RAW protocol 0 send, PACKET_QDISC_BYPASS on creation, TPACKET_V2 PACKET_TX_RING for an unpaced plan of 64 frames or more"}` |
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
| `ifname` | yes | [Ifname](#ifname) | - |
| `frames` | no | `{"items": {"pattern": "^[0-9a-fA-F]+$", "type": "string"}, "minItems": 1, "type": "array", "x-policy": "an SDK bound on one call's work"}` | - |
| `pcap` | no | `{"pattern": "^/", "type": "string"}` | - |
| `count` | no | `{"default": 1, "maximum": 1000000, "minimum": 1, "type": "integer", "x-policy": "an SDK bound on one call's work"}` | set by the SDK (an SDK bound on one call's work): 1..1000000 |
| `interval_ms` | no | `{"default": 0, "maximum": 60000, "minimum": 0, "type": "integer", "x-policy": "an SDK bound on one call's work"}` | set by the SDK (an SDK bound on one call's work): 0..60000 |
| `tx` | no | `{"description": "The transmit vector the driver reads out of the frame's radiotap header (monitor.profile's radiotap_tx). One rate kind: rate_kbps (one of the 12 legacy rates), mcs {index 0..31, bw 20\|40, sgi, ldpc, stbc 0..3, sideband 'lower'\|'upper' (a 20 MHz frame in that half of a 40 MHz tuning)} or vht {mcs 0..9, nss 1..4, bw 20\|40\|80, sgi, ldpc, stbc, sideband (a part of the tuned channel: bw 20 on 40 MHz 'lower'\|'upper', bw 40 on 80 MHz 'lower'\|'upper', bw 20 on 80 MHz 'll'\|'lu'\|'ul'\|'uu'), group_id 0..255, partial_aid 0..65535}; no_ack sends once and waits for no ACK, retries (0..63) counts attempts up to one, and the two exclude each other; protect 'rts' (RTS/CTS) or 'cts' (CTS-to-self) ahead of the frame; timestamp (monitor.inject only, monitor.exchange refuses it) asks the kernel for each frame's software transmit stamp, answered as tx_times_ns. A rate wider than the tuned channel, CCK on 5 GHz, a VHT part the tuning does not have and the combinations IEEE leaves undefined are refused naming the value. What the driver takes and passes over (an RTS ahead of a frame to a group address or one sent with no_ack, an HT half off a 40 MHz tuning, a group id or partial AID past api/radiotap.json tx.limits) is sent without it, counted in tx_inject_req_ignored and named in a warning (tx.ignored).", "properties": {"mcs": {"type": "object"}, "no_ack": {"type": "boolean"}, "protect": {"type": "string"}, "rate_kbps": {"type": "integer"}, "retries": {"type": "integer"}, "timestamp": {"type": "boolean"}, "vht": {"type": "object"}}, "type": "object"}` | - |

Result `injection`: [Injection](#injection)

What it replaced (`previous`): `{"description": "an injection replaces no state: the interface keeps its channel, width and flags, so previous is null", "type": "null"}`

Example: on a station interface

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, get_interface_channel (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `monitor.inject`, args `{"frames": ["40003c00ffffffffffff02000000000102000000000100000000"], "ifname": "wlan0"}`, allow `transmit`.

CLI: `python -m rtl8814au monitor.inject --allow transmit --args '{"frames": ["40003c00ffffffffffff02000000000102000000000100000000"], "ifname": "wlan0"}'`

Refused, nothing sent; the error envelope (abridged):

```json
{
  "error": {
    "code": "wrong_state",
    "hint": "make it a monitor interface first with iface.set_type {\"ifname\": \"wlan0\", \"iftype\": \"monitor\"}, which is disruptive: allow it (CLI --allow disruptive, Python allow=['disruptive'], MCP \"allow\": [\"disruptive\"])"
  },
  "ok": false,
  "op": "monitor.inject"
}
```

Example: a monitor interface whose link is down

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, link_state (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `monitor.inject`, args `{"frames": ["40003c00ffffffffffff02000000000102000000000100000000"], "ifname": "wlan0"}`, allow `transmit`.

CLI: `python -m rtl8814au monitor.inject --allow transmit --args '{"frames": ["40003c00ffffffffffff02000000000102000000000100000000"], "ifname": "wlan0"}'`

Refused, nothing sent; the error envelope (abridged):

```json
{
  "error": {
    "code": "wrong_state",
    "hint": "bring it up first with link.set_state {\"ifname\": \"wlan0\", \"up\": true}, which is disruptive: allow it (CLI --allow disruptive, Python allow=['disruptive'], MCP \"allow\": [\"disruptive\"])"
  },
  "ok": false,
  "op": "monitor.inject"
}
```

Example: a probe request, once, asking no ACK

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, link_state, packet_inject (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `monitor.inject`, args `{"frames": ["40003c00ffffffffffff02000000000102000000000100000000"], "ifname": "wlan0", "tx": {"no_ack": true}}`, allow `transmit`.

CLI: `python -m rtl8814au monitor.inject --allow transmit --args '{"frames": ["40003c00ffffffffffff02000000000102000000000100000000"], "ifname": "wlan0", "tx": {"no_ack": true}}'`

Its `result`:

```json
{
  "backpressure_waits": 0,
  "bytes": 26,
  "elapsed_ns": 0,
  "errors": 0,
  "first_errno": null,
  "path": "send",
  "pps": null,
  "qdisc_bypass": true,
  "sent": 1,
  "stopped_at_deadline": false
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
| Python | `Monitor(ifname).capture(path, *, format='pcapng', snaplen=None, duration_ms=None, max_frames=None, max_bytes=None, dry_run=False, timeout_ms=None)` |
| Python, client | `client().monitor.capture(ifname, path, *, format='pcapng', snaplen=None, duration_ms=None, max_frames=None, max_bytes=None, dry_run=False, timeout_ms=None)` |
| Tool | `rtl8814au_monitor_capture`; options: dry_run, timeout_ms |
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
| `ifname` | yes | [Ifname](#ifname) | - |
| `path` | yes | `{"pattern": "^/", "type": "string"}` | - |
| `format` | no | `{"default": "pcapng", "enum": ["pcapng", "pcap"], "x-policy": "the file formats the engine writes"}` | set by the SDK (the file formats the engine writes): one of "pcapng", "pcap" |
| `snaplen` | no | `{"maximum": 4294967295, "minimum": 1, "type": "integer", "x-policy": "a byte count a capture file's 32-bit snap length holds"}` | set by the SDK (a byte count a capture file's 32-bit snap length holds): 1..4294967295 |
| `duration_ms` | no | `{"maximum": 3600000, "minimum": 1, "type": "integer", "x-policy": "an SDK bound on one capture's length"}` | set by the SDK (an SDK bound on one capture's length): 1..3600000 |
| `max_frames` | no | `{"minimum": 1, "type": "integer", "x-policy": "an SDK bound on one call's work"}` | set by the SDK (an SDK bound on one call's work): >= 1 |
| `max_bytes` | no | `{"minimum": 4096, "type": "integer", "x-policy": "a file must hold its headers"}` | set by the SDK (a file must hold its headers): >= 4096 |

Give at least one of `duration_ms`, `max_frames`, `max_bytes`.

Result `file`: [CaptureFile](#capturefile)

Example: on a station interface

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, get_interface_channel (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `monitor.capture`, args `{"duration_ms": 10000, "ifname": "wlan0", "path": "/var/tmp/capture.pcapng"}`.

CLI: `python -m rtl8814au monitor.capture --args '{"duration_ms": 10000, "ifname": "wlan0", "path": "/var/tmp/capture.pcapng"}'`

Refused, nothing sent; the error envelope (abridged):

```json
{
  "error": {
    "code": "wrong_state",
    "hint": "make it a monitor interface first with iface.set_type {\"ifname\": \"wlan0\", \"iftype\": \"monitor\"}, which is disruptive: allow it (CLI --allow disruptive, Python allow=['disruptive'], MCP \"allow\": [\"disruptive\"])"
  },
  "ok": false,
  "op": "monitor.capture"
}
```

Example: a monitor interface whose link is down

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, link_state (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `monitor.capture`, args `{"duration_ms": 10000, "ifname": "wlan0", "path": "/var/tmp/capture.pcapng"}`.

CLI: `python -m rtl8814au monitor.capture --args '{"duration_ms": 10000, "ifname": "wlan0", "path": "/var/tmp/capture.pcapng"}'`

Refused, nothing sent; the error envelope (abridged):

```json
{
  "error": {
    "code": "wrong_state",
    "hint": "bring it up first with link.set_state {\"ifname\": \"wlan0\", \"up\": true}, which is disruptive: allow it (CLI --allow disruptive, Python allow=['disruptive'], MCP \"allow\": [\"disruptive\"])"
  },
  "ok": false,
  "op": "monitor.capture"
}
```

### monitor.exchange

Send frames out of a monitor interface and collect what answers them: the capture of the same interface is open before the send, and every frame the match rule takes within the window after the last send comes back with its kernel receive time and its delta from the send, with whether the radio heard its own frames come back.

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
| `ifname` | yes | [Ifname](#ifname) | - |
| `frames` | no | `{"items": {"pattern": "^[0-9a-fA-F]+$", "type": "string"}, "minItems": 1, "type": "array", "x-policy": "an SDK bound on one call's work"}` | - |
| `pcap` | no | `{"pattern": "^/", "type": "string"}` | - |
| `count` | no | `{"default": 1, "maximum": 1000000, "minimum": 1, "type": "integer", "x-policy": "an SDK bound on one call's work"}` | set by the SDK (an SDK bound on one call's work): 1..1000000 |
| `interval_ms` | no | `{"default": 0, "maximum": 60000, "minimum": 0, "type": "integer", "x-policy": "an SDK bound on one call's work"}` | set by the SDK (an SDK bound on one call's work): 0..60000 |
| `tx` | no | `{"description": "The transmit vector the driver reads out of the frame's radiotap header (monitor.profile's radiotap_tx). One rate kind: rate_kbps (one of the 12 legacy rates), mcs {index 0..31, bw 20\|40, sgi, ldpc, stbc 0..3, sideband 'lower'\|'upper' (a 20 MHz frame in that half of a 40 MHz tuning)} or vht {mcs 0..9, nss 1..4, bw 20\|40\|80, sgi, ldpc, stbc, sideband (a part of the tuned channel: bw 20 on 40 MHz 'lower'\|'upper', bw 40 on 80 MHz 'lower'\|'upper', bw 20 on 80 MHz 'll'\|'lu'\|'ul'\|'uu'), group_id 0..255, partial_aid 0..65535}; no_ack sends once and waits for no ACK, retries (0..63) counts attempts up to one, and the two exclude each other; protect 'rts' (RTS/CTS) or 'cts' (CTS-to-self) ahead of the frame; timestamp (monitor.inject only, monitor.exchange refuses it) asks the kernel for each frame's software transmit stamp, answered as tx_times_ns. A rate wider than the tuned channel, CCK on 5 GHz, a VHT part the tuning does not have and the combinations IEEE leaves undefined are refused naming the value. What the driver takes and passes over (an RTS ahead of a frame to a group address or one sent with no_ack, an HT half off a 40 MHz tuning, a group id or partial AID past api/radiotap.json tx.limits) is sent without it, counted in tx_inject_req_ignored and named in a warning (tx.ignored).", "properties": {"mcs": {"type": "object"}, "no_ack": {"type": "boolean"}, "protect": {"type": "string"}, "rate_kbps": {"type": "integer"}, "retries": {"type": "integer"}, "timestamp": {"type": "boolean"}, "vht": {"type": "object"}}, "type": "object"}` | - |
| `window_ms` | no | `{"default": 200, "maximum": 60000, "minimum": 1, "type": "integer", "x-policy": "an SDK bound on one call's listening"}` | set by the SDK (an SDK bound on one call's listening): 1..60000 |
| `match` | no | `{"properties": {"addr1": {"type": "string"}, "addr2": {"type": "string"}, "addr3": {"type": "string"}, "dialog_token": {"type": "integer"}, "seq": {"type": "integer"}, "subtype": {"type": "integer"}, "type": {"type": "integer"}}, "type": "object", "x-policy": "the rule keys the description names"}` | set by the SDK (the rule keys the description names): any |
| `max_answers` | no | `{"default": 64, "maximum": 1024, "minimum": 1, "type": "integer", "x-policy": "an SDK bound on one call's work"}` | set by the SDK (an SDK bound on one call's work): 1..1024 |

Result `exchange`: [Exchange](#exchange)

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
| Errors | `not_found`, `not_our_driver`, `permission`, `invalid_argument`, `busy`, `no_device`, `timeout`, `drift`, `kernel`, `unavailable` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `ifname` | yes | [Ifname](#ifname) | - |
| `up` | yes | `{"type": "boolean"}` | - |

Result `link`: [LinkState](#linkstate)

What it replaced (`previous`): `{"additionalProperties": false, "properties": {"up": {"type": "boolean"}}, "required": ["up"], "type": "object"}`

Example: take the link down

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, link_state (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `link.set_state`, args `{"ifname": "wlan0", "up": false}`, allow `disruptive`.

CLI: `python -m rtl8814au link.set_state --allow disruptive --args '{"ifname": "wlan0", "up": false}'`

Its `result`:

```json
{
  "ifname": "wlan0",
  "up": false
}
```

### iface.set_type

Change an interface's type (`iftype`: station, monitor, ap, adhoc), as iw dev IF set type. A type change to monitor starts with no monitor flags.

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
| Errors | `not_found`, `not_our_driver`, `permission`, `unsupported`, `invalid_argument`, `busy`, `no_device`, `timeout`, `drift`, `kernel`, `unavailable` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `ifname` | yes | [Ifname](#ifname) | - |
| `iftype` | yes | [Iftype](#iftype) | one of nl80211_iftype's names: unspecified, adhoc, station, ap, ap_vlan, wds, monitor, mesh_point, p2p_client, p2p_go, p2p_device, ocb, nan |

Result `interface`: [IfaceType](#ifacetype)

What it replaced (`previous`): `{"additionalProperties": false, "properties": {"iftype": {"type": ["string", "null"]}}, "required": ["iftype"], "type": "object"}`

Example: make a station interface a monitor (its link down first)

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, get_interface_channel, write_ack_set_interface (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `iface.set_type`, args `{"ifname": "wlan0", "iftype": "monitor"}`, allow `disruptive`.

CLI: `python -m rtl8814au iface.set_type --allow disruptive --args '{"ifname": "wlan0", "iftype": "monitor"}'`

Its `result`:

```json
{
  "ifindex": 319,
  "ifname": "wlan0",
  "iftype": "monitor",
  "mac": "02:00:00:00:00:01",
  "wiphy": 207
}
```

### iface.set_monitor_flags

Set the monitor flags of a monitor interface, as iw dev IF set monitor FLAGS: the flags given replace the old ones ([] clears them). v1 offers fcsfail only, the one flag this driver reads; it is refused (nothing sent) on a module that does not read it, and so is any request on the monitor vif of such a module (its driver would apply it to the adapter's interface). On a module that reads no flag, [] is already in force: nothing is sent (the driver would re-open the interface for it).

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
| Errors | `not_found`, `not_our_driver`, `permission`, `unsupported`, `invalid_argument`, `no_device`, `timeout`, `drift`, `kernel`, `wrong_state`, `unavailable` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `ifname` | yes | [Ifname](#ifname) | - |
| `flags` | yes | `{"items": {"$ref": "#/components/schemas/MonitorFlag"}, "type": "array"}` | each one of nl80211_mntr_flags's names: fcsfail, plcpfail, control, other_bss, cook_frames, active |

Result `monitor`: [MonitorFlagsState](#monitorflagsstate)

What it replaced (`previous`): `{"additionalProperties": false, "properties": {"flags": {"anyOf": [{"items": {"$ref": "#/components/schemas/MonitorFlagResult"}, "type": "array"}, {"const": "unknown"}]}}, "required": ["flags"], "type": "object"}`

Example: ask for frames with a bad FCS

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: ethtool_values, fcsfail_gauges, files, write_ack_set_interface (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `iface.set_monitor_flags`, args `{"flags": ["fcsfail"], "ifname": "wlan0"}`.

CLI: `python -m rtl8814au iface.set_monitor_flags --args '{"flags": ["fcsfail"], "ifname": "wlan0"}'`

Its `result`:

```json
{
  "active": {
    "fcsfail_if": true,
    "fcsfail_vif": false
  },
  "flags": [
    "fcsfail"
  ],
  "ifname": "wlan0"
}
```

Example: clear the flags of a station interface

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, get_interface_channel (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `iface.set_monitor_flags`, args `{"flags": [], "ifname": "wlan0"}`.

CLI: `python -m rtl8814au iface.set_monitor_flags --args '{"flags": [], "ifname": "wlan0"}'`

Refused, nothing sent; the error envelope (abridged):

```json
{
  "error": {
    "code": "wrong_state",
    "hint": "make it a monitor interface first with iface.set_type {\"ifname\": \"wlan0\", \"iftype\": \"monitor\"}, which is disruptive: allow it (CLI --allow disruptive, Python allow=['disruptive'], MCP \"allow\": [\"disruptive\"])"
  },
  "ok": false,
  "op": "iface.set_monitor_flags"
}
```

### iface.set_channel

Tune a monitor interface: frequency in MHz, width in MHz and, where the frequency alone does not say it, the center frequency; the frequencies and widths this adapter offers now are in adapter.capabilities, and any other is refused before sending with invalid_argument (a channel the regulatory domain disables too, as the kernel would answer EINVAL). The result is the channel read back from the driver.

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
| Errors | `not_found`, `not_our_driver`, `permission`, `unsupported`, `invalid_argument`, `busy`, `no_device`, `timeout`, `drift`, `kernel`, `wrong_state`, `unavailable` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `ifname` | yes | [Ifname](#ifname) | - |
| `freq` | yes | [Freq](#freq) | valid values: the frequencies this adapter lists now: adapter.capabilities bands.<band>.freqs (an op refuses any other before sending) |
| `width` | no | `{"anyOf": [{"type": "integer"}, {"$ref": "#/components/schemas/ChanWidth"}], "default": 20, "description": "MHz, or a width word iface.info reports (20_noht: 20 MHz without HT), so a read or a previous can be written back", "x-live": "the widths this adapter offers on the band: adapter.capabilities bands.<band>.widths"}` | valid values: the widths this adapter offers on the band: adapter.capabilities bands.<band>.widths |
| `center_freq1` | no | [Freq](#freq) | valid values: the frequencies this adapter lists now: adapter.capabilities bands.<band>.freqs (an op refuses any other before sending) |

Result `channel`: [Channel](#channel)

What it replaced (`previous`): `{"additionalProperties": false, "properties": {"center_freq1": {"type": ["integer", "null"]}, "freq": {"type": ["integer", "null"]}, "width": {"anyOf": [{"type": "integer"}, {"$ref": "#/components/schemas/ChanWidthResult"}, {"type": "null"}]}}, "required": ["freq", "width", "center_freq1"], "type": "object"}`

Example: the widest width the adapter offers on a free channel

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, get_interface_channel, link_state, write_ack_set_channel (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `iface.set_channel`, args `{"freq": 5180, "ifname": "wlan0", "width": 80}`.

CLI: `python -m rtl8814au iface.set_channel --args '{"freq": 5180, "ifname": "wlan0", "width": 80}'`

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

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, link_state (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `iface.set_channel`, args `{"freq": 5181, "ifname": "wlan0", "width": 80}`.

CLI: `python -m rtl8814au iface.set_channel --args '{"freq": 5181, "ifname": "wlan0", "width": 80}'`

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

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, link_state (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `iface.set_channel`, args `{"freq": 5180, "ifname": "wlan0", "width": 160}`.

CLI: `python -m rtl8814au iface.set_channel --args '{"freq": 5180, "ifname": "wlan0", "width": 160}'`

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

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, get_interface_channel (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `iface.set_channel`, args `{"freq": 5180, "ifname": "wlan0", "width": 80}`.

CLI: `python -m rtl8814au iface.set_channel --args '{"freq": 5180, "ifname": "wlan0", "width": 80}'`

Refused, nothing sent; the error envelope (abridged):

```json
{
  "error": {
    "code": "wrong_state",
    "hint": "make it a monitor interface first with iface.set_type {\"ifname\": \"wlan0\", \"iftype\": \"monitor\"}, which is disruptive: allow it (CLI --allow disruptive, Python allow=['disruptive'], MCP \"allow\": [\"disruptive\"])"
  },
  "ok": false,
  "op": "iface.set_channel"
}
```

Example: a monitor interface whose link is down

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, link_state (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `iface.set_channel`, args `{"freq": 5180, "ifname": "wlan0", "width": 80}`.

CLI: `python -m rtl8814au iface.set_channel --args '{"freq": 5180, "ifname": "wlan0", "width": 80}'`

Refused, nothing sent; the error envelope (abridged):

```json
{
  "error": {
    "code": "wrong_state",
    "hint": "bring wlan0 up first with link.set_state {\"ifname\": \"wlan0\", \"up\": true}, which is disruptive: allow it (CLI --allow disruptive, Python allow=['disruptive'], MCP \"allow\": [\"disruptive\"])"
  },
  "ok": false,
  "op": "iface.set_channel"
}
```

### iface.add_monitor

Add a monitor vif on an adapter, as iw dev IF interface add NAME type monitor [flags]. One more vif than the driver takes per adapter (api/nl80211.json monitor_vif) is busy: refused before sending on a module this manifest describes, by the kernel on any other.

The new vif's mac reads 00:00:00:00:00:00, in this answer and in iface.info, as the kernel reports it (iw dev NAME info shows the same): identify the vif by its ifname or ifindex, never by its mac.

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
| Transport | ethtool |
| Requires | `{"cmd": "NL80211_CMD_NEW_INTERFACE"}` |
| Requires | `{"iftype": "monitor"}` |
| Requires | `{"monitor_flag": "$param:flags"}` |
| Errors | `not_found`, `not_our_driver`, `permission`, `unsupported`, `invalid_argument`, `busy`, `no_device`, `timeout`, `drift`, `kernel`, `unavailable` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `adapter` | yes | [AdapterRef](#adapterref) | - |
| `name` | yes | [Ifname](#ifname) | - |
| `flags` | no | `{"default": [], "items": {"$ref": "#/components/schemas/MonitorFlag"}, "type": "array"}` | each one of nl80211_mntr_flags's names: fcsfail, plcpfail, control, other_bss, cook_frames, active |

Result `interface`: [IfaceType](#ifacetype)

What it replaced (`previous`): `{"additionalProperties": false, "properties": {"exists": {"type": "boolean"}}, "required": ["exists"], "type": "object"}`

Example: a monitor vif beside the interface

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, write_ack_new_interface (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `iface.add_monitor`, args `{"adapter": "phy0", "name": "mon0"}`.

CLI: `python -m rtl8814au iface.add_monitor --args '{"adapter": "phy0", "name": "mon0"}'`

Its `result`:

```json
{
  "ifindex": 320,
  "ifname": "mon0",
  "iftype": "monitor",
  "mac": "02:00:00:00:00:02",
  "wiphy": 207
}
```

Example: a second monitor vif on the same adapter

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `iface.add_monitor`, args `{"adapter": "phy0", "name": "mon1"}`.

CLI: `python -m rtl8814au iface.add_monitor --args '{"adapter": "phy0", "name": "mon1"}'`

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
| Errors | `not_found`, `not_our_driver`, `permission`, `unsupported`, `invalid_argument`, `no_device`, `timeout`, `drift`, `kernel`, `unavailable` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `ifname` | yes | [Ifname](#ifname) | - |

Result `interface`: [IfaceDeleted](#ifacedeleted)

What it replaced (`previous`): `{"additionalProperties": false, "properties": {"exists": {"type": "boolean"}}, "required": ["exists"], "type": "object"}`

Example: delete the monitor vif

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, write_ack_del_interface (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `iface.del`, args `{"ifname": "mon0"}`, allow `disruptive`.

CLI: `python -m rtl8814au iface.del --allow disruptive --args '{"ifname": "mon0"}'`

Its `result`:

```json
{
  "deleted": true,
  "ifname": "mon0"
}
```

Example: it is already gone

Generated by python/tests/catalog_examples.py from the recordings get_interface.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `iface.del`, args `{"ifname": "mon0"}`, allow `disruptive`.

CLI: `python -m rtl8814au iface.del --allow disruptive --args '{"ifname": "mon0"}'`

Its `result`:

```json
{
  "deleted": false,
  "ifname": "mon0"
}
```

### iface.set_txpower

Set the TX power, as iw dev IF set txpower auto | limit MBM | fixed MBM, in nl80211's words: automatic = the power the calibration, the power-by-rate table and the driver's default offset give each rate; limited = the same, no rate above mbm; fixed = every rate at mbm. The power is per transmit path, in mBm (1/100 dBm). This driver keeps one power per adapter (scope adapter): every interface of the adapter changes. The result reads back the power in force (tx_power_mbm, as iface.info shows it), never echoes the request.

Regulatory limits: with the driver's limit tables on, fixed stays under the regulatory limit, while automatic and limited keep the driver's default offset above it (include/rtw_txpwr_user.h); with the tables off nothing but the chip's index range bounds a request, and a request the driver cannot take at all is its own refusal (invalid_argument, from the kernel). The op reads the maximum of the channel the interface is on (max_tx_power_mbm, as reg.get shows it) from the adapter: a power above it is sent all the same (the driver bounds it) with a warning naming it, and a missing power is refused with that maximum in the hint. The driver sets a power in its own steps and reports the power in force, not the request; a warning says when the power read back differs from a limited or fixed request. So changed is true when the power in force moved and null when it did not (a limit above the power in force changes the request, not the power). A module without rtw_api is refused: before this tree a fixed request moved an index offset instead of setting a power in dBm, and a request in dBm without a known base power is refused by the driver (kernel, errno EOPNOTSUPP).

| | |
|:---|:---|
| Safety | reversible |
| Privilege | CAP_NET_ADMIN |
| Idempotent | yes |
| Since | 1.0 |
| Conformance case | `iface_set_txpower` |
| Python | `Interface(ifname).set_txpower(mode, *, mbm=None, dry_run=False, timeout_ms=None)` |
| Python, client | `client().iface.set_txpower(ifname, mode, *, mbm=None, dry_run=False, timeout_ms=None)` |
| Tool | `rtl8814au_iface_set_txpower`; options: dry_run, timeout_ms |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_IFINDEX", "NL80211_ATTR_WIPHY_TX_POWER_SETTING", "NL80211_ATTR_WIPHY_TX_POWER_LEVEL"], "cmd": "NL80211_CMD_SET_WIPHY"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_IFINDEX"], "cmd": "NL80211_CMD_GET_INTERFACE"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_SPLIT_WIPHY_DUMP"], "cmd": "NL80211_CMD_GET_WIPHY"}` |
| Transport | sysfs `{"paths": ["/sys/class/ieee80211/*/device/driver/module"]}` |
| Requires | `{"api": ">=1.0"}` |
| Errors | `not_found`, `not_our_driver`, `permission`, `unsupported`, `invalid_argument`, `no_device`, `timeout`, `drift`, `kernel`, `unavailable` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `ifname` | yes | [Ifname](#ifname) | - |
| `mode` | yes | [TxPowerMode](#txpowermode) | one of nl80211_tx_power_setting's names: automatic, limited, fixed |
| `mbm` | no | [Mbm](#mbm) | - |

Result `txpower`: [TxPower](#txpower)

What it replaced (`previous`): `{"additionalProperties": false, "properties": {"tx_power_mbm": {"type": ["integer", "null"]}}, "required": ["tx_power_mbm"], "type": "object"}`

Example: the automatic power

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, set_wiphy_txpower (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `iface.set_txpower`, args `{"ifname": "wlan0", "mode": "automatic"}`.

CLI: `python -m rtl8814au iface.set_txpower --args '{"ifname": "wlan0", "mode": "automatic"}'`

Its `result`:

```json
{
  "channel_max_mbm": null,
  "ifname": "wlan0",
  "interfaces": [
    "wlan0"
  ],
  "mbm": null,
  "mode": "automatic",
  "scope": "adapter",
  "tx_power_mbm": null
}
```

### reg.get

The regulatory domain in force, as iw reg get: the kernel's global domain (alpha2, DFS region, rules), and per adapter of this driver the domain the wiphy holds of its own (this driver registers a custom domain) and its channels as the kernel has them now (disabled, no_ir, radar, the limit flags, max TX power, DFS state), with the driver's channel plan in force (plan) when the module reports it.

This driver applies its own channel plan to its channels. A module that reports its plan (the ethtool -S rows reg_chplan and reg_country) takes a country a user tells the kernel into that plan, unless its EEPROM enforces one, it has no plan for the country, or its parameter rtw_regd_user_hint is 0; a module without the rows keeps the plan of its load-time parameters (rtw_country_code, rtw_channel_plan), and only the kernel's limits follow a later country. The channels list is therefore what to read for what an adapter may use.

| | |
|:---|:---|
| Safety | read |
| Privilege | none |
| Idempotent | yes |
| Since | 1.0 |
| Conformance case | `reg_get` |
| Python | `Adapter(adapter).reg.get(*, timeout_ms=None)` |
| Python, client | `client().reg.get(*, adapter=None, timeout_ms=None)` |
| Tool | `rtl8814au_reg_get`; options: timeout_ms |
| Transport | nl80211 `{"attrs": [], "cmd": "NL80211_CMD_GET_REG"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_SPLIT_WIPHY_DUMP"], "cmd": "NL80211_CMD_GET_WIPHY"}` |
| Transport | nl80211 `{"attrs": [], "cmd": "NL80211_CMD_GET_INTERFACE"}` |
| Transport | ethtool `{"requests": ["ETHTOOL_GDRVINFO", "ETHTOOL_GSSET_INFO", "ETHTOOL_GSTRINGS", "ETHTOOL_GSTATS"]}` |
| Transport | sysfs `{"paths": ["/sys/class/ieee80211/*/device/driver/module"]}` |
| Errors | `not_found`, `not_our_driver`, `invalid_argument`, `no_device`, `timeout`, `kernel`, `unavailable` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `adapter` | no | [AdapterRef](#adapterref) | - |

Result `regulatory`: [Regulatory](#regulatory)

Example: the domain in force

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: ethtool_values, files, get_reg (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `reg.get`, args `{}`.

CLI: `python -m rtl8814au reg.get`

Its `result`:

```json
{
  "adapters": [
    {
      "channels": [
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 2412,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 2417,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 2422,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 2427,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 2432,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 2437,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 2442,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 2447,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 2452,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 2457,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 2462,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 2467,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 2472,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 2484,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5180,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5200,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5220,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5240,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5260,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5280,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5300,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5320,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5500,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5520,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5540,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5560,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5580,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5600,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5620,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5640,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5660,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5680,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5700,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5720,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5745,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5765,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5785,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5805,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5825,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5845,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5865,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5885,
          "max_tx_power_mbm": null
        }
      ],
      "phy": "phy0",
      "plan": null,
      "regdomain": {
        "alpha2": "99",
        "dfs_region": "unset",
        "rules": [
          {
            "cac_ms": 0,
            "end_khz": 2472000,
            "flags": [],
            "max_ant_gain_mbi": 0,
            "max_bw_khz": 40000,
            "max_eirp_mbm": 2000,
            "max_psd_dbm_mhz": null,
            "start_khz": 2402000
          },
          {
            "cac_ms": 0,
            "end_khz": 2482000,
            "flags": [
              "no_ir"
            ],
            "max_ant_gain_mbi": 0,
            "max_bw_khz": 40000,
            "max_eirp_mbm": 2000,
            "max_psd_dbm_mhz": null,
            "start_khz": 2457000
          },
          {
            "cac_ms": 0,
            "end_khz": 5860000,
            "flags": [
              "no_ir"
            ],
            "max_ant_gain_mbi": 0,
            "max_bw_khz": 40000,
            "max_eirp_mbm": 3000,
            "max_psd_dbm_mhz": null,
            "start_khz": 5140000
          }
        ]
      },
      "self_managed": false,
      "wiphy": 207
    }
  ],
  "global": {
    "alpha2": "00",
    "dfs_region": "unset",
    "rules": [
      {
        "cac_ms": 0,
        "end_khz": 2472000,
        "flags": [],
        "max_ant_gain_mbi": 600,
        "max_bw_khz": 40000,
        "max_eirp_mbm": 2000,
        "max_psd_dbm_mhz": null,
        "start_khz": 2402000
      },
      {
        "cac_ms": 0,
        "end_khz": 2482000,
        "flags": [
          "no_ir",
          "auto_bw"
        ],
        "max_ant_gain_mbi": 600,
        "max_bw_khz": 20000,
        "max_eirp_mbm": 2000,
        "max_psd_dbm_mhz": null,
        "start_khz": 2457000
      },
      {
        "cac_ms": 0,
        "end_khz": 2494000,
        "flags": [
          "no_ofdm",
          "no_ir"
        ],
        "max_ant_gain_mbi": 600,
        "max_bw_khz": 20000,
        "max_eirp_mbm": 2000,
        "max_psd_dbm_mhz": null,
        "start_khz": 2474000
      },
      {
        "cac_ms": 0,
        "end_khz": 5250000,
        "flags": [
          "no_ir",
          "auto_bw"
        ],
        "max_ant_gain_mbi": 600,
        "max_bw_khz": 80000,
        "max_eirp_mbm": 2000,
        "max_psd_dbm_mhz": null,
        "start_khz": 5170000
      },
      {
        "cac_ms": 0,
        "end_khz": 5330000,
        "flags": [
          "dfs",
          "no_ir",
          "auto_bw"
        ],
        "max_ant_gain_mbi": 600,
        "max_bw_khz": 80000,
        "max_eirp_mbm": 2000,
        "max_psd_dbm_mhz": null,
        "start_khz": 5250000
      },
      {
        "cac_ms": 0,
        "end_khz": 5730000,
        "flags": [
          "dfs",
          "no_ir"
        ],
        "max_ant_gain_mbi": 600,
        "max_bw_khz": 160000,
        "max_eirp_mbm": 2000,
        "max_psd_dbm_mhz": null,
        "start_khz": 5490000
      },
      {
        "cac_ms": 0,
        "end_khz": 5835000,
        "flags": [
          "no_ir"
        ],
        "max_ant_gain_mbi": 600,
        "max_bw_khz": 80000,
        "max_eirp_mbm": 2000,
        "max_psd_dbm_mhz": null,
        "start_khz": 5735000
      },
      {
        "cac_ms": 0,
        "end_khz": 63720000,
        "flags": [],
        "max_ant_gain_mbi": 0,
        "max_bw_khz": 2160000,
        "max_eirp_mbm": 0,
        "max_psd_dbm_mhz": null,
        "start_khz": 57240000
      }
    ]
  }
}
```

### reg.set

Tell the kernel the country to use, as iw reg set ALPHA2 (00 = world): a user regulatory hint, system-wide, for every wireless adapter of the machine. The kernel applies a hint asynchronously and may drop it (a code its regulatory database lacks, a hint that comes while an earlier one is not yet applied); the op sends it, waits for the global domain to change and for each adapter that reports its channel plan to take the country, then reads the domain back with the adapters' channels. The result says what the kernel has in force, not what was asked.

The hint is always sent, also when its country is in force already: the kernel decides (it drops a hint for the country in force as already set, unless an AP's country was intersected), and the op reports what is in force after it. in_force says whether the global domain read back is the one asked; changed is true when the domain read back differs from the one before and null when it does not (the hint was dropped, or changed nothing visible), with a warning. A change by the deadline that is not the one asked (98, an intersection with an AP's country, or another hint at the same time) is reported, not taken for the one asked. An adapter whose module reports its channel plan (the ethtool -S rows reg_chplan and reg_country, written last, after the channels and the TX power followed) is read until its rows show the country, so the channels read after are the ones the driver applied; the wait for the rows is bounded from the moment the domain moved. When they do not take the country, a warning names why: rtw_regd_user_hint at 0 (read before the hint; the op then does not wait for the rows, and the warning says how to let the driver follow: the parameter at 1, then the country again after another one, since the kernel drops a hint for the country in force), or else an EEPROM-enforced plan, no plan for the country, or the adapter suspended (the driver applies the country when it resumes; nothing the SDK reads tells this from the others). A warning also says when the country asked is in force already but an adapter's plan is not it (the same sequence fixes it), and when an adapter's rows could not be read back. A 00 hint brings back the load-time plan. For an adapter whose module has no such rows, a warning says when its channel flags did not change: the driver keeps the channel plan of its load-time parameters (rtw_country_code, rtw_channel_plan) and only the kernel's power limits follow the hint. changed is also true when an adapter's plan moved. The wait leaves room for the read-back, and a hint whose read-back the time left cannot cover is not sent (timeout, nothing sent); if the op's time still runs out after the hint was sent, the result carries the last domain read and no adapters, with a warning, never an error that loses previous.

| | |
|:---|:---|
| Safety | persistent |
| Privilege | CAP_NET_ADMIN |
| Idempotent | yes |
| Since | 1.0 |
| Conformance case | `reg_set` |
| Python | `client().reg.set(alpha2, *, dry_run=False, allow=(), timeout_ms=None)` |
| Tool | `rtl8814au_reg_set`; options: dry_run, allow, timeout_ms |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_REG_ALPHA2"], "cmd": "NL80211_CMD_REQ_SET_REG"}` |
| Transport | nl80211 `{"attrs": [], "cmd": "NL80211_CMD_GET_REG"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_SPLIT_WIPHY_DUMP"], "cmd": "NL80211_CMD_GET_WIPHY"}` |
| Transport | nl80211 `{"attrs": [], "cmd": "NL80211_CMD_GET_INTERFACE"}` |
| Transport | ethtool `{"requests": ["ETHTOOL_GDRVINFO", "ETHTOOL_GSSET_INFO", "ETHTOOL_GSTRINGS", "ETHTOOL_GSTATS"]}` |
| Transport | sysfs `{"paths": ["/sys/class/ieee80211/*/device/driver/module", "/sys/module/MODULE/parameters/rtw_regd_user_hint"]}` |
| Errors | `permission`, `invalid_argument`, `no_device`, `timeout`, `drift`, `kernel`, `unavailable` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `alpha2` | yes | [Alpha2](#alpha2) | set by the SDK (the SDK takes a country in capitals, the regulatory database's own form (the kernel's check also lets lowercase letters through)): any |

Result `regulatory`: [RegulatorySet](#regulatoryset)

What it replaced (`previous`): `{"additionalProperties": false, "properties": {"alpha2": {"type": "string"}}, "required": ["alpha2"], "type": "object"}`

Example: the domain already in force

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: ethtool_values, files, get_reg, req_set_reg (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `reg.set`, args `{"alpha2": "00"}`, allow `persistent`.

CLI: `python -m rtl8814au reg.set --allow persistent --args '{"alpha2": "00"}'`

Its `result`:

```json
{
  "adapters": [
    {
      "channels": [
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 2412,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 2417,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 2422,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 2427,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 2432,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 2437,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 2442,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 2447,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 2452,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 2457,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 2462,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 2467,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 2472,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 2484,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5180,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5200,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5220,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5240,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5260,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5280,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5300,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5320,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5500,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5520,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5540,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5560,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5580,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5600,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5620,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5640,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5660,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5680,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5700,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5720,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5745,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5765,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5785,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5805,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5825,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5845,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5865,
          "max_tx_power_mbm": null
        },
        {
          "dfs_cac_ms": null,
          "dfs_state": null,
          "flags": [],
          "freq": 5885,
          "max_tx_power_mbm": null
        }
      ],
      "phy": "phy0",
      "plan": null,
      "regdomain": {
        "alpha2": "99",
        "dfs_region": "unset",
        "rules": [
          {
            "cac_ms": 0,
            "end_khz": 2472000,
            "flags": [],
            "max_ant_gain_mbi": 0,
            "max_bw_khz": 40000,
            "max_eirp_mbm": 2000,
            "max_psd_dbm_mhz": null,
            "start_khz": 2402000
          },
          {
            "cac_ms": 0,
            "end_khz": 2482000,
            "flags": [
              "no_ir"
            ],
            "max_ant_gain_mbi": 0,
            "max_bw_khz": 40000,
            "max_eirp_mbm": 2000,
            "max_psd_dbm_mhz": null,
            "start_khz": 2457000
          },
          {
            "cac_ms": 0,
            "end_khz": 5860000,
            "flags": [
              "no_ir"
            ],
            "max_ant_gain_mbi": 0,
            "max_bw_khz": 40000,
            "max_eirp_mbm": 3000,
            "max_psd_dbm_mhz": null,
            "start_khz": 5140000
          }
        ]
      },
      "self_managed": false,
      "wiphy": 207
    }
  ],
  "global": {
    "alpha2": "00",
    "dfs_region": "unset",
    "rules": [
      {
        "cac_ms": 0,
        "end_khz": 2472000,
        "flags": [],
        "max_ant_gain_mbi": 600,
        "max_bw_khz": 40000,
        "max_eirp_mbm": 2000,
        "max_psd_dbm_mhz": null,
        "start_khz": 2402000
      },
      {
        "cac_ms": 0,
        "end_khz": 2482000,
        "flags": [
          "no_ir",
          "auto_bw"
        ],
        "max_ant_gain_mbi": 600,
        "max_bw_khz": 20000,
        "max_eirp_mbm": 2000,
        "max_psd_dbm_mhz": null,
        "start_khz": 2457000
      },
      {
        "cac_ms": 0,
        "end_khz": 2494000,
        "flags": [
          "no_ofdm",
          "no_ir"
        ],
        "max_ant_gain_mbi": 600,
        "max_bw_khz": 20000,
        "max_eirp_mbm": 2000,
        "max_psd_dbm_mhz": null,
        "start_khz": 2474000
      },
      {
        "cac_ms": 0,
        "end_khz": 5250000,
        "flags": [
          "no_ir",
          "auto_bw"
        ],
        "max_ant_gain_mbi": 600,
        "max_bw_khz": 80000,
        "max_eirp_mbm": 2000,
        "max_psd_dbm_mhz": null,
        "start_khz": 5170000
      },
      {
        "cac_ms": 0,
        "end_khz": 5330000,
        "flags": [
          "dfs",
          "no_ir",
          "auto_bw"
        ],
        "max_ant_gain_mbi": 600,
        "max_bw_khz": 80000,
        "max_eirp_mbm": 2000,
        "max_psd_dbm_mhz": null,
        "start_khz": 5250000
      },
      {
        "cac_ms": 0,
        "end_khz": 5730000,
        "flags": [
          "dfs",
          "no_ir"
        ],
        "max_ant_gain_mbi": 600,
        "max_bw_khz": 160000,
        "max_eirp_mbm": 2000,
        "max_psd_dbm_mhz": null,
        "start_khz": 5490000
      },
      {
        "cac_ms": 0,
        "end_khz": 5835000,
        "flags": [
          "no_ir"
        ],
        "max_ant_gain_mbi": 600,
        "max_bw_khz": 80000,
        "max_eirp_mbm": 2000,
        "max_psd_dbm_mhz": null,
        "start_khz": 5735000
      },
      {
        "cac_ms": 0,
        "end_khz": 63720000,
        "flags": [],
        "max_ant_gain_mbi": 0,
        "max_bw_khz": 2160000,
        "max_eirp_mbm": 0,
        "max_psd_dbm_mhz": null,
        "start_khz": 57240000
      }
    ]
  },
  "in_force": true,
  "requested": "00"
}
```

### params.set

Write a module parameter the driver reads after load (params.read shows it as live: true) through /sys/module/MODULE/parameters, and read it back. A parameter read only at load, or read-only, is refused with nothing written (wrong_state: the module is loaded); its hint says how to set it at load. In force until the module is reloaded.

Only a module built from this SDK's manifest (its rtw_api equal to the SDK's) is written: which parameters a module reads after load is a fact of the tree it was built from, so a module with no rtw_api is refused by the op's requirement (x-requires: the module reports an API; unsupported, before any name is looked up) and one built from another rtw_api is drift, and the hint names the SDK of the module's tree. A name this SDK's manifest does not know is an invalid_argument whose hint names the manifest's closest parameters; a name the manifest knows and the loaded module lacks is not_found; a parameter of a type params.set does not write is unavailable (this SDK build cannot, nothing about the driver). The value is checked against the parameter's type (int, uint) before anything is written; the kernel's own parse then decides (invalid_argument). Nothing is written when the parameter already has the value (changed false).

| | |
|:---|:---|
| Safety | reversible |
| Privilege | root |
| Idempotent | yes |
| Since | 1.0 |
| Conformance case | `params_set` |
| Python | `client().params.set(name, value, *, dry_run=False, timeout_ms=None)` |
| Tool | `rtl8814au_params_set`; options: dry_run, timeout_ms |
| Transport | sysfs `{"paths": ["/sys/module/MODULE/parameters/*"]}` |
| Requires | `{"api": ">=1.0"}` |
| Errors | `not_found`, `permission`, `unsupported`, `invalid_argument`, `timeout`, `drift`, `kernel`, `wrong_state`, `unavailable` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `name` | yes | [ParamName](#paramname) | - |
| `value` | yes | `{"type": ["integer", "string"]}` | - |

Result `param`: [ParamSet](#paramset)

What it replaced (`previous`): `{"additionalProperties": false, "properties": {"value": {"type": "string"}}, "required": ["value"], "type": "object"}`

Example: a live parameter, to the value it has

Generated by python/tests/catalog_examples.py from no kernel answer; modeled, not yet recorded: files (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `params.set`, args `{"name": "rtw_drv_log_level", "value": "1"}`.

CLI: `python -m rtl8814au params.set --args '{"name": "rtw_drv_log_level", "value": "1"}'`

Its `result`:

```json
{
  "name": "rtw_drv_log_level",
  "requested": "1",
  "value": "1"
}
```

Example: a parameter read only at load time

Generated by python/tests/catalog_examples.py from no kernel answer; modeled, not yet recorded: files (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `params.set`, args `{"name": "rtw_led_ctrl", "value": "1"}`.

CLI: `python -m rtl8814au params.set --args '{"name": "rtw_led_ctrl", "value": "1"}'`

Refused, nothing sent; the error envelope (abridged):

```json
{
  "error": {
    "code": "wrong_state",
    "hint": "set it when the module loads: modprobe 8814au rtw_led_ctrl=1, or a line \"options 8814au rtw_led_ctrl=1\" in /etc/modprobe.d/8814au.conf; the module must be unloaded first (modprobe -r 8814au), and every adapter of this driver goes away until it loads again"
  },
  "ok": false,
  "op": "params.set"
}
```

### iface.set_power_save

Turn power save on or off, as iw dev IF set power_save on | off: the state cfg80211 keeps for the interface (GET_POWER_SAVE reads it back). A build of the driver with power save (LPS) enters it while the interface is a station linked to an AP; a build without it (the default) takes the request too and never sleeps: the state read back is the request, not what the radio does.

cfg80211 hands the driver a request only when it changes the state it keeps, and applies the state again each time a station interface comes up. The driver records the request in every build and answers 0. A build without power save (no LPS: CONFIG_POWER_SAVING = n, the default) takes on like any other, and the state then reads on although nothing puts the radio to sleep: what is read back is the last request cfg80211 accepted, not the radio's state. A build with LPS records the state on any interface of its own and, when it is turned off, leaves its low power state at once. The driver enters low power only as a station associated with an AP, never as a monitor. So the op refuses, before anything is sent, the monitor vif as invalid_argument (no op gives it power save; the hint names the adapter's own interface) and the adapter's own interface in monitor mode as wrong_state (iface.set_type makes it a station); on any other interface that is no station it sets the state with a warning.

| | |
|:---|:---|
| Safety | reversible |
| Privilege | CAP_NET_ADMIN |
| Idempotent | yes |
| Since | 1.0 |
| Conformance case | `iface_set_power_save` |
| Python | `Interface(ifname).set_power_save(enabled, *, dry_run=False, timeout_ms=None)` |
| Python, client | `client().iface.set_power_save(ifname, enabled, *, dry_run=False, timeout_ms=None)` |
| Tool | `rtl8814au_iface_set_power_save`; options: dry_run, timeout_ms |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_IFINDEX", "NL80211_ATTR_PS_STATE"], "cmd": "NL80211_CMD_SET_POWER_SAVE"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_IFINDEX"], "cmd": "NL80211_CMD_GET_POWER_SAVE"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_IFINDEX"], "cmd": "NL80211_CMD_GET_INTERFACE"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_SPLIT_WIPHY_DUMP"], "cmd": "NL80211_CMD_GET_WIPHY"}` |
| Transport | sysfs `{"paths": ["/sys/class/ieee80211/*/device/driver/module"]}` |
| Errors | `not_found`, `not_our_driver`, `permission`, `unsupported`, `invalid_argument`, `no_device`, `timeout`, `drift`, `kernel`, `wrong_state`, `unavailable` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `ifname` | yes | [Ifname](#ifname) | - |
| `enabled` | yes | `{"type": "boolean"}` | - |

Result `power_save`: [PowerSave](#powersave)

What it replaced (`previous`): `{"additionalProperties": false, "properties": {"enabled": {"type": ["boolean", "null"]}}, "required": ["enabled"], "type": "object"}`

Example: power save off on a station

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, get_interface_channel, power_save (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `iface.set_power_save`, args `{"enabled": false, "ifname": "wlan0"}`.

CLI: `python -m rtl8814au iface.set_power_save --args '{"enabled": false, "ifname": "wlan0"}'`

Its `result`:

```json
{
  "enabled": false,
  "ifname": "wlan0"
}
```

### iface.set_mac

Set an interface's MAC address, as ip link set IF address MAC: the driver takes it only while the interface is down, and the address is read back from GET_INTERFACE.

The adapter's own interface takes a new address while it is down and idle (not associated with an AP, associating or scanning) and sets it in the chip; it keeps it when it comes up again. The monitor vif's address is its own interface's alone. Each interface needs only itself down. An up interface and an address the driver refuses (all zero, broadcast, a group address) are refused before anything is sent. An access point runs only while its interface is up, so its address changes only with the access point stopped.

| | |
|:---|:---|
| Safety | disruptive |
| Privilege | CAP_NET_ADMIN |
| Idempotent | yes |
| Since | 1.0 |
| Conformance case | `iface_set_mac` |
| Python | `Interface(ifname).set_mac(mac, *, dry_run=False, allow=(), timeout_ms=None)` |
| Python, client | `client().iface.set_mac(ifname, mac, *, dry_run=False, allow=(), timeout_ms=None)` |
| Tool | `rtl8814au_iface_set_mac`; options: dry_run, allow, timeout_ms |
| Transport | rtnetlink `{"attrs": ["IFLA_ADDRESS"], "msg": "RTM_NEWLINK"}` |
| Transport | rtnetlink |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_IFINDEX"], "cmd": "NL80211_CMD_GET_INTERFACE"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_SPLIT_WIPHY_DUMP"], "cmd": "NL80211_CMD_GET_WIPHY"}` |
| Transport | sysfs `{"paths": ["/sys/class/ieee80211/*/device/driver/module"]}` |
| Errors | `not_found`, `not_our_driver`, `permission`, `unsupported`, `invalid_argument`, `no_device`, `timeout`, `drift`, `kernel`, `wrong_state`, `unavailable` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `ifname` | yes | [Ifname](#ifname) | - |
| `mac` | yes | [MacAddress](#macaddress) | - |

Result `address`: [IfaceMac](#ifacemac)

What it replaced (`previous`): `{"additionalProperties": false, "properties": {"mac": {"type": ["string", "null"]}}, "required": ["mac"], "type": "object"}`

Example: a new address on a down interface

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, link_state, set_mac (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `iface.set_mac`, args `{"ifname": "wlan0", "mac": "02:00:00:00:10:01"}`, allow `disruptive`.

CLI: `python -m rtl8814au iface.set_mac --allow disruptive --args '{"ifname": "wlan0", "mac": "02:00:00:00:10:01"}'`

Its `result`:

```json
{
  "ifname": "wlan0",
  "mac": "02:00:00:00:10:01"
}
```

### scan.run

Scan for BSSes, as iw dev IF scan: an active scan probes for the SSIDs given (by default any), a passive one listens; the op waits for the scan to end within the call's timeout and answers the scan results, each entry marked fresh when it was seen since the trigger.

The op joins nl80211's scan multicast group before it sends TRIGGER_SCAN, then waits for the interface's own end event: NEW_SCAN_RESULTS ends it and the GET_SCAN dump is the result; SCAN_ABORTED (the interface went down, or the driver ended the scan) is busy and retryable; no end within the call's timeout is timeout, retryable, with the trigger sent. The driver reports at a scan end only the entries it heard since the previous report, so fresh marks an entry heard during this scan: its seen_ms_ago is at most the milliseconds from the moment the trigger was sent to the scan's end event (the linked BSS is reported at every scan end, so it reads fresh even when the scan was declined). A scan the driver declines (traffic, a link in progress, another scan) reports nothing new nearby: no entry but the linked BSS is fresh and the answer warns that it heard nothing new (the warning judges only the entries that are not the link, which always reads fresh); fresh is null when the kernel gave no seen_ms_ago. The monitor vif does not scan (the driver refuses it): invalid_argument, the hint names the adapter's own interface. The adapter's own interface in monitor mode is wrong_state (iface.set_type makes it a station), and so is a down interface (link.set_state brings it up); all three before anything is sent. A scan transmits probe requests (an active one) and leaves the operating channel, so it runs only when the call allows transmit. A dwell per channel (dwell_tu) goes only to an adapter whose wiphy advertises SET_SCAN_DWELL: nl80211 hands a dwell to any driver, and one that does not advertise it drops it, so the op refuses it there as unsupported before anything is sent; this driver surveys each channel of such a request once, for the dwell rounded up to the ms, and refuses one its survey cannot hold (invalid_argument, the driver's EINVAL).

| | |
|:---|:---|
| Safety | transmit |
| Privilege | CAP_NET_ADMIN |
| Idempotent | yes |
| Since | 1.0 |
| Conformance case | `scan_run` |
| Python | `Interface(ifname).scan.run(*, ssids=None, passive=False, freqs=None, dwell_tu=None, dwell_mandatory=False, dry_run=False, allow=(), timeout_ms=None)` |
| Python, client | `client().scan.run(ifname, *, ssids=None, passive=False, freqs=None, dwell_tu=None, dwell_mandatory=False, dry_run=False, allow=(), timeout_ms=None)` |
| Tool | `rtl8814au_scan_run`; options: dry_run, allow, timeout_ms |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_IFINDEX", "NL80211_ATTR_SCAN_FREQUENCIES", "NL80211_ATTR_SCAN_SSIDS", "NL80211_ATTR_MEASUREMENT_DURATION", "NL80211_ATTR_MEASUREMENT_DURATION_MANDATORY"], "cmd": "NL80211_CMD_TRIGGER_SCAN"}` |
| Transport | nl80211 `{"cmd": "NL80211_CMD_NEW_SCAN_RESULTS", "requests": ["the scan multicast group, joined before the trigger: its NL80211_CMD_TRIGGER_SCAN, NL80211_CMD_NEW_SCAN_RESULTS and NL80211_CMD_SCAN_ABORTED events end the wait"]}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_IFINDEX"], "cmd": "NL80211_CMD_GET_SCAN"}` |
| Transport | rtnetlink |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_IFINDEX"], "cmd": "NL80211_CMD_GET_INTERFACE"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_SPLIT_WIPHY_DUMP"], "cmd": "NL80211_CMD_GET_WIPHY"}` |
| Transport | sysfs `{"paths": ["/sys/class/ieee80211/*/device/driver/module"]}` |
| Errors | `not_found`, `not_our_driver`, `permission`, `unsupported`, `invalid_argument`, `busy`, `no_device`, `timeout`, `drift`, `kernel`, `wrong_state`, `unavailable` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `ifname` | yes | [Ifname](#ifname) | - |
| `ssids` | no | `{"items": {"type": "string"}, "type": "array"}` | - |
| `passive` | no | `{"default": false, "type": "boolean"}` | - |
| `freqs` | no | `{"items": {"$ref": "#/components/schemas/Freq"}, "type": "array"}` | each valid values: the frequencies this adapter lists now: adapter.capabilities bands.<band>.freqs (an op refuses any other before sending) |
| `dwell_tu` | no | `{"maximum": 65535, "minimum": 1, "type": "integer", "x-policy": "what the nl80211 u16 carries (0 names no dwell: omit the param); the driver's own range is its answer"}` | set by the SDK (what the nl80211 u16 carries (0 names no dwell: omit the param); the driver's own range is its answer): 1..65535 |
| `dwell_mandatory` | no | `{"default": false, "type": "boolean"}` | - |

Result `scan`: [ScanRun](#scanrun)

What it replaced (`previous`): `{"description": "a scan replaces no state: previous is null", "type": "null"}`

Example: a station interface whose link is down

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, get_interface_channel, link_state (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `scan.run`, args `{"ifname": "wlan0"}`, allow `transmit`.

CLI: `python -m rtl8814au scan.run --allow transmit --args '{"ifname": "wlan0"}'`

Refused, nothing sent; the error envelope (abridged):

```json
{
  "error": {
    "code": "wrong_state",
    "hint": "bring it up first with link.set_state {\"ifname\": \"wlan0\", \"up\": true}, which is disruptive: allow it (CLI --allow disruptive, Python allow=['disruptive'], MCP \"allow\": [\"disruptive\"])"
  },
  "ok": false,
  "op": "scan.run"
}
```

### sta.status

The station state wpa_supplicant reports for an interface of this driver (its STATUS over the control socket): wpa_state, the BSS (bssid, ssid, freq), the network in use (network_id, and ours when sta.connect added it), key management, the pairwise and group ciphers, and the IP address when the daemon knows one.

The SDK drives the wpa_supplicant already running on the interface and never starts or configures it: with no daemon on the control socket CTRL_DIR/IFNAME the op answers unavailable (nothing sent) with a hint naming how to start it. A socket this process may not use is permission (the daemon's ctrl_interface GROUP decides), a daemon that does not answer is timeout. The ssid is the daemon's escaped text decoded to UTF-8. Fields the daemon does not report in its state are null.

| | |
|:---|:---|
| Safety | read |
| Privilege | none |
| Idempotent | yes |
| Since | 1.0 |
| Conformance case | `sta_status` |
| Python | `Interface(ifname).sta.status(*, ctrl_dir='/run/wpa_supplicant', timeout_ms=None)` |
| Python, client | `client().sta.status(ifname, *, ctrl_dir='/run/wpa_supplicant', timeout_ms=None)` |
| Tool | `rtl8814au_sta_status`; options: timeout_ms |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_IFINDEX"], "cmd": "NL80211_CMD_GET_INTERFACE"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_SPLIT_WIPHY_DUMP"], "cmd": "NL80211_CMD_GET_WIPHY"}` |
| Transport | sysfs `{"paths": ["/sys/class/ieee80211/*/device/driver/module"]}` |
| Transport | wpa_ctrl `{"paths": ["CTRL_DIR/IFNAME"], "requests": ["STATUS"]}` |
| Errors | `not_found`, `not_our_driver`, `permission`, `invalid_argument`, `no_device`, `timeout`, `kernel`, `unavailable` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `ifname` | yes | [Ifname](#ifname) | - |
| `ctrl_dir` | no | `{"$ref": "#/components/schemas/CtrlDir", "default": "/run/wpa_supplicant"}` | - |

Result `station`: [StaStatus](#stastatus)

Example: a station connected to a network

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, wpa_ctrl (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `sta.status`, args `{"ifname": "wlan0"}`.

CLI: `python -m rtl8814au sta.status --args '{"ifname": "wlan0"}'`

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

Example: no wpa_supplicant on the interface

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `sta.status`, args `{"ifname": "wlan0"}`.

CLI: `python -m rtl8814au sta.status --args '{"ifname": "wlan0"}'`

Refused, nothing sent; the error envelope (abridged):

```json
{
  "error": {
    "code": "unavailable",
    "hint": "wpa_supplicant is not running on wlan0 with its control interface in /run/wpa_supplicant; the SDK does not start it: start it with a ctrl_interface (for one: wpa_supplicant -B -i wlan0 -c CONF, with ctrl_interface=/run/wpa_supplicant in CONF), or name the directory it uses (ctrl_dir)"
  },
  "ok": false,
  "op": "sta.status"
}
```

### ap.status

The access point hostapd runs on an interface of this driver (its STATUS and station list over the control socket): state, the BSS (ssid, bssid, freq, channel) and every associated client with its flags (AUTH, ASSOC, AUTHORIZED, ...), AID, signal, inactivity and connected time.

The SDK drives the hostapd already running on the interface and never starts or configures it: with no daemon on the control socket CTRL_DIR/IFNAME the op answers unavailable (nothing sent) with a hint naming how to start it. The clients come from STA-FIRST and STA-NEXT, as hostapd_cli all_sta lists them; a list that names a station twice is cut with a kernel error rather than read forever. A socket this process may not use is permission, a daemon that does not answer is timeout.

| | |
|:---|:---|
| Safety | read |
| Privilege | none |
| Idempotent | yes |
| Since | 1.0 |
| Conformance case | `ap_status` |
| Python | `Interface(ifname).ap.status(*, ctrl_dir='/run/hostapd', timeout_ms=None)` |
| Python, client | `client().ap.status(ifname, *, ctrl_dir='/run/hostapd', timeout_ms=None)` |
| Tool | `rtl8814au_ap_status`; options: timeout_ms |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_IFINDEX"], "cmd": "NL80211_CMD_GET_INTERFACE"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_SPLIT_WIPHY_DUMP"], "cmd": "NL80211_CMD_GET_WIPHY"}` |
| Transport | sysfs `{"paths": ["/sys/class/ieee80211/*/device/driver/module"]}` |
| Transport | wpa_ctrl `{"paths": ["CTRL_DIR/IFNAME"], "requests": ["STATUS", "STA-FIRST", "STA-NEXT"]}` |
| Errors | `not_found`, `not_our_driver`, `permission`, `invalid_argument`, `no_device`, `timeout`, `kernel`, `unavailable` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `ifname` | yes | [Ifname](#ifname) | - |
| `ctrl_dir` | no | `{"$ref": "#/components/schemas/CtrlDir", "default": "/run/hostapd"}` | - |

Result `ap`: [ApStatus](#apstatus)

Example: an access point with two clients

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, wpa_ctrl (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `ap.status`, args `{"ifname": "wlan0"}`.

CLI: `python -m rtl8814au ap.status --args '{"ifname": "wlan0"}'`

Its `result`:

```json
{
  "bssid": "02:00:00:00:00:01",
  "channel": 6,
  "clients": [
    {
      "aid": 1,
      "connected_s": 42,
      "flags": [
        "AUTH",
        "ASSOC",
        "AUTHORIZED",
        "WMM",
        "HT"
      ],
      "inactive_ms": 300,
      "mac": "02:00:00:00:00:10",
      "signal_dbm": -41
    },
    {
      "aid": 2,
      "connected_s": 42,
      "flags": [
        "AUTH",
        "ASSOC"
      ],
      "inactive_ms": 300,
      "mac": "02:00:00:00:00:11",
      "signal_dbm": -67
    }
  ],
  "freq": 2437,
  "ifname": "wlan0",
  "ssid": "example-ap",
  "state": "ENABLED"
}
```

### sta.connect

Join a network through the wpa_supplicant running on an interface of this driver: add the network (ssid, the key management of its security, the passphrase, management frame protection, optionally a BSSID and a frequency), select it, and wait for wpa_supplicant to report the outcome. The result is the station state after it (as sta.status shows it).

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
| `ifname` | yes | [Ifname](#ifname) | - |
| `ssid` | yes | `{"type": "string"}` | - |
| `security` | yes | [StaSecurity](#stasecurity) | set by the SDK (the security setups sta.connect builds a wpa_supplicant network for): one of "open", "wpa2-psk", "sae", "wpa2-psk+sae" |
| `passphrase` | no | [Passphrase](#passphrase) | - |
| `bssid` | no | [Bssid](#bssid) | - |
| `freq` | no | `{"description": "MHz", "type": "integer"}` | - |
| `ctrl_dir` | no | `{"$ref": "#/components/schemas/CtrlDir", "default": "/run/wpa_supplicant"}` | - |

Result `station`: [StaStatus](#stastatus)

What it replaced (`previous`): `{"additionalProperties": false, "properties": {"bssid": {"type": ["string", "null"]}, "enabled_networks": {"description": "the ids of the daemon's own networks (not the SDK's) that were enabled before the op: SELECT_NETWORK leaves them disabled", "items": {"minimum": 0, "type": "integer"}, "type": "array"}, "network_id": {"type": ["integer", "null"]}, "ours": {"type": "boolean"}, "ssid": {"type": ["string", "null"]}, "wpa_state": {"type": "string"}}, "required": ["wpa_state", "ssid", "bssid", "network_id", "ours", "enabled_networks"], "type": "object"}`

Example: join a WPA2 network

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, wpa_ctrl (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `sta.connect`, args `{"ifname": "wlan0", "passphrase": "example passphrase", "security": "wpa2-psk", "ssid": "example-net"}`, allow `disruptive`.

CLI: `python -m rtl8814au sta.connect --allow disruptive --passphrase-env PASSPHRASE --args '{"ifname": "wlan0", "security": "wpa2-psk", "ssid": "example-net"}'`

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

CLI: `python -m rtl8814au sta.connect --allow disruptive --passphrase-env PASSPHRASE --args '{"ifname": "wlan0", "security": "wpa2-psk", "ssid": "example-net"}'`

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

### sta.disconnect

Disconnect the station wpa_supplicant runs on an interface of this driver (DISCONNECT) and remove the networks sta.connect added (REMOVE_NETWORK, by id, only those whose id_str is rtl8814au); the result is the station state after it (as sta.status shows it).

The networks the SDK did not add stay in the daemon; DISCONNECT keeps wpa_supplicant from reconnecting until a network is selected again (sta.connect). A station that is neither connected nor trying to connect (wpa_state DISCONNECTED, INACTIVE or INTERFACE_DISABLED) with no network of the SDK left: changed false and nothing sent. The SDK never starts, configures or saves the daemon; with no daemon on the control socket CTRL_DIR/IFNAME the op answers unavailable (nothing sent).

| | |
|:---|:---|
| Safety | disruptive |
| Privilege | CAP_NET_ADMIN |
| Idempotent | yes |
| Since | 1.0 |
| Conformance case | `sta_disconnect` |
| Python | `Interface(ifname).sta.disconnect(*, ctrl_dir='/run/wpa_supplicant', dry_run=False, allow=(), timeout_ms=None)` |
| Python, client | `client().sta.disconnect(ifname, *, ctrl_dir='/run/wpa_supplicant', dry_run=False, allow=(), timeout_ms=None)` |
| Tool | `rtl8814au_sta_disconnect`; options: dry_run, allow, timeout_ms |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_IFINDEX"], "cmd": "NL80211_CMD_GET_INTERFACE"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_SPLIT_WIPHY_DUMP"], "cmd": "NL80211_CMD_GET_WIPHY"}` |
| Transport | sysfs `{"paths": ["/sys/class/ieee80211/*/device/driver/module"]}` |
| Transport | wpa_ctrl `{"paths": ["CTRL_DIR/IFNAME"], "requests": ["STATUS", "LIST_NETWORKS", "GET_NETWORK", "DISCONNECT", "REMOVE_NETWORK"]}` |
| Errors | `not_found`, `not_our_driver`, `permission`, `invalid_argument`, `no_device`, `timeout`, `drift`, `kernel`, `unavailable` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `ifname` | yes | [Ifname](#ifname) | - |
| `ctrl_dir` | no | `{"$ref": "#/components/schemas/CtrlDir", "default": "/run/wpa_supplicant"}` | - |

Result `station`: [StaStatus](#stastatus)

What it replaced (`previous`): `{"additionalProperties": false, "properties": {"bssid": {"type": ["string", "null"]}, "network_id": {"type": ["integer", "null"]}, "ours": {"type": "boolean"}, "ssid": {"type": ["string", "null"]}, "wpa_state": {"type": "string"}}, "required": ["wpa_state", "ssid", "bssid", "network_id", "ours"], "type": "object"}`

Example: leave the network sta.connect joined

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, wpa_ctrl (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `sta.disconnect`, args `{"ifname": "wlan0"}`, allow `disruptive`.

CLI: `python -m rtl8814au sta.disconnect --allow disruptive --args '{"ifname": "wlan0"}'`

Its `result`:

```json
{
  "bssid": null,
  "freq": null,
  "group_cipher": null,
  "ifname": "wlan0",
  "ip_address": null,
  "key_mgmt": null,
  "network_id": null,
  "ours": false,
  "pairwise_cipher": null,
  "ssid": null,
  "wpa_state": "DISCONNECTED"
}
```

### events.watch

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
| `adapter` | yes | [AdapterRef](#adapterref) | - |
| `duration_ms` | yes | `{"minimum": 1, "type": "integer", "x-policy": "an SDK bound on one watch"}` | set by the SDK (an SDK bound on one watch): >= 1 |
| `max_events` | no | `{"default": 256, "maximum": 4096, "minimum": 1, "type": "integer", "x-policy": "an SDK bound on one watch"}` | set by the SDK (an SDK bound on one watch): 1..4096 |
| `kinds` | no | `{"anyOf": [{"items": {"$ref": "#/components/schemas/EventKind"}, "minItems": 1, "type": "array"}, {"type": "null"}], "default": null}` | - |
| `channel_poll_ms` | no | `{"default": 1000, "minimum": 100, "type": "integer", "x-policy": "an SDK bound on one watch"}` | set by the SDK (an SDK bound on one watch): >= 100 |

Result `events`: [EventWatch](#eventwatch)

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

### adapter.wiphy_params

Read the wiphy parameters in force, as iw phy PHY info shows them: the short and long retry limits (transmissions of a frame), the RTS and fragmentation thresholds (bytes; null is off) and the coverage class, with the raw nl80211 values beside.

The values are the split wiphy dump's (NL80211_ATTR_WIPHY_RETRY_SHORT, _RETRY_LONG, _RTS_THRESHOLD, _FRAG_THRESHOLD, _COVERAGE_CLASS); raw holds them as nl80211 carries them (a threshold of 4294967295, (u32)-1, is off). From rtw_api 1.5 this driver publishes what it programs: the retry limits it writes to the chip (48/48 at load, a station's), its RTS threshold (the module's rtw_rts_thresh; one above the longest frame, 2346 bytes, adds RTS to no frame and reads off, as the default 2347 does at load), so standing is reported: the kernel's read-back of the driver's values, not a measurement of the air. A module before 1.5 left the wiphy at cfg80211's defaults (7/4), which this driver never programmed. Stated limits of this driver: the retry limits are the adapter's, one pair for every interface of it, and a limit set stays in force until the module reloads (no request brings back the driver's own default); with no limit set, an ad-hoc (IBSS) join programs the chip's retry limit 7 while the wiphy still reports 48; the limits and the RTS threshold reach the frames the driver sends for its interfaces, not injected frames, which carry their own (radiotap or per-frame); on a build with one wiphy for every interface (RTW_P2P_GROUP_INTERFACE=1) an interface added after an RTS threshold was set starts at the module's rtw_rts_thresh while the wiphy reports the value set. adapter.set_wiphy_params sets them.

| | |
|:---|:---|
| Safety | read |
| Privilege | none |
| Idempotent | yes |
| Since | 1.5 |
| Conformance case | `adapter_wiphy_params` |
| Python | `Adapter(adapter).wiphy_params(*, timeout_ms=None)` |
| Python, client | `client().adapter.wiphy_params(adapter, *, timeout_ms=None)` |
| Tool | `rtl8814au_adapter_wiphy_params`; options: timeout_ms |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_SPLIT_WIPHY_DUMP"], "cmd": "NL80211_CMD_GET_WIPHY"}` |
| Transport | sysfs `{"paths": ["/sys/class/ieee80211/*/device/driver/module"]}` |
| Errors | `not_found`, `not_our_driver`, `invalid_argument`, `no_device`, `timeout`, `kernel`, `unavailable` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `adapter` | yes | [AdapterRef](#adapterref) | - |

Result `wiphy_params`: [WiphyParams](#wiphyparams)

Example: a module before rtw_api 1.5: cfg80211's defaults, never programmed

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `adapter.wiphy_params`, args `{"adapter": "wlan0"}`.

CLI: `python -m rtl8814au adapter.wiphy_params --args '{"adapter": "wlan0"}'`

Its `result`:

```json
{
  "coverage_class": null,
  "frag_threshold": null,
  "phy": "phy0",
  "raw": {
    "coverage_class": null,
    "frag_threshold": 4294967295,
    "retry_long": 4,
    "retry_short": 7,
    "rts_threshold": 4294967295
  },
  "retry_long": 4,
  "retry_short": 7,
  "rts_threshold": null,
  "standing": "reported",
  "wiphy": 207
}
```

### adapter.set_wiphy_params

Set the wiphy parameters, as iw phy PHY set retry short N long N | rts N|off | frag N|off | coverage N: one NL80211_CMD_SET_WIPHY with what is given, taken whole or refused whole, then the values in force read back (adapter.wiphy_params).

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
| `adapter` | yes | [AdapterRef](#adapterref) | - |
| `retry_short` | no | `{"maximum": 255, "minimum": 1, "type": "integer", "x-policy": "what the nl80211 u8 carries and nl80211 takes (0 is EINVAL); the driver's own range is its answer"}` | set by the SDK (what the nl80211 u8 carries and nl80211 takes (0 is EINVAL); the driver's own range is its answer): 1..255 |
| `retry_long` | no | `{"maximum": 255, "minimum": 1, "type": "integer", "x-policy": "what the nl80211 u8 carries and nl80211 takes (0 is EINVAL); the driver's own range is its answer"}` | set by the SDK (what the nl80211 u8 carries and nl80211 takes (0 is EINVAL); the driver's own range is its answer): 1..255 |
| `rts_threshold` | no | [WiphyThreshold](#wiphythreshold) | - |
| `frag_threshold` | no | [WiphyThreshold](#wiphythreshold) | - |
| `coverage_class` | no | `{"maximum": 255, "minimum": 0, "type": "integer", "x-policy": "what the nl80211 u8 carries; the driver's answer is its own"}` | set by the SDK (what the nl80211 u8 carries; the driver's answer is its own): 0..255 |

Give at least one of `retry_short`, `retry_long`, `rts_threshold`, `frag_threshold`, `coverage_class`.

Result `wiphy_params`: [WiphyParams](#wiphyparams)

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

### iface.set_bitrates

Set or clear the TX rate mask of an interface, as iw dev IF set bitrates legacy-2.4 ... ht-mcs-5 ... vht-mcs-5 ... sgi-5 | lgi-5 (none: clear): per band, the legacy rates (Mbps), HT MCS indexes, VHT MCS per stream and the guard interval rate adaptation may pick from. A field not given keeps every rate of the band; no bands clears the mask.

One NL80211_CMD_SET_TX_BITRATE_MASK with NL80211_ATTR_TX_RATES nested by band: legacy rates in 500 kbps units, HT MCS indexes, struct nl80211_txrate_vht (a bitmap of MCS 0-9 per stream, 8 streams) and NL80211_TXRATE_GI. Each rate is checked against the live wiphy's band first (legacy against NL80211_BAND_ATTR_RATES, HT against the RX MCS mask, VHT against the TX MCS map, as the kernel checks them): a rate, MCS or band the adapter lacks is invalid_argument with nothing sent and the hint lists what the band takes; a wiphy that reports no rates for a band is sent the request with a warning, and the kernel checks it. The kernel stops reading the bands at the first one with no legacy rate but an MCS: that band goes out last, and two such bands are refused with nothing sent. The kernel refuses a band left with no rate at all (invalid_argument, errno EINVAL). The driver (rtw_api 1.5) keeps one mask per interface and ANDs it into each peer's rate mask; it forces no short guard interval (sgi: unsupported, errno EOPNOTSUPP), takes no per-peer mask, answers busy (errno EBUSY) when its command thread cannot take the mask (not running, or the device going away), and refuses the monitor vif, whose frames carry their own rate: the op refuses the vif first (wrong_state) and names the adapter's own interface. Stated limits: nl80211 has no read path for the mask, so the result is the request as the driver took it (standing requested) and previous is null; station.list shows the rate each peer is sent at; a peer left with no rate in the mask keeps its own rates; a band's mask of one rate family is taken (VHT MCS alone, or HT MCS alone), and a peer of the kind it holds no rate for keeps its own rates; on 2.4 GHz, where nl80211 carries no VHT MCS, a VHT peer is cut to the HT MCS asked for on the VHT rates of the same streams (HT MCS 8s+n as VHT MCS n of s+1 streams, VHT MCS 8 and 9 following MCS 7), with the legacy rates as given; a long guard interval asked for (lgi) holds for every peer of the band, also one that keeps its own rates; the mask does not reach injected frames. A clear (no bands) puts every rate back.

| | |
|:---|:---|
| Safety | reversible |
| Privilege | CAP_NET_ADMIN |
| Idempotent | yes |
| Since | 1.5 |
| Conformance case | `iface_set_bitrates` |
| Python | `Interface(ifname).set_bitrates(*, bands=None, dry_run=False, timeout_ms=None)` |
| Python, client | `client().iface.set_bitrates(ifname, *, bands=None, dry_run=False, timeout_ms=None)` |
| Tool | `rtl8814au_iface_set_bitrates`; options: dry_run, timeout_ms |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_IFINDEX", "NL80211_ATTR_TX_RATES"], "cmd": "NL80211_CMD_SET_TX_BITRATE_MASK"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_IFINDEX"], "cmd": "NL80211_CMD_GET_INTERFACE"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_SPLIT_WIPHY_DUMP"], "cmd": "NL80211_CMD_GET_WIPHY"}` |
| Transport | sysfs `{"paths": ["/sys/class/ieee80211/*/device/driver/module"]}` |
| Requires | `{"api": ">=1.5"}` |
| Errors | `not_found`, `not_our_driver`, `permission`, `unsupported`, `invalid_argument`, `no_device`, `busy`, `timeout`, `drift`, `kernel`, `wrong_state`, `unavailable` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `ifname` | yes | [Ifname](#ifname) | - |
| `bands` | no | [BitrateBands](#bitratebands) | - |

Result `bitrates`: [Bitrates](#bitrates)

What it replaced (`previous`): `{"additionalProperties": false, "properties": {"bands": {"description": "nl80211 has no read path for the mask in force", "type": "null"}}, "required": ["bands"], "type": "object"}`

Example: OFDM rates only on 2.4 GHz

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: band_rates, files, tx_bitrate_mask (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `iface.set_bitrates`, args `{"bands": {"2ghz": {"legacy": [6, 12, 24, 54]}}, "ifname": "wlan0"}`.

CLI: `python -m rtl8814au iface.set_bitrates --args '{"bands": {"2ghz": {"legacy": [6, 12, 24, 54]}}, "ifname": "wlan0"}'`

Its `result`:

```json
{
  "bands": {
    "2ghz": {
      "gi": "default",
      "ht_mcs": null,
      "legacy_mbps": [
        6,
        12,
        24,
        54
      ],
      "legacy_raw": [
        12,
        24,
        48,
        108
      ],
      "vht_mcs": null,
      "vht_raw": null
    }
  },
  "cleared": false,
  "ifname": "wlan0",
  "scope": "interface",
  "standing": "requested"
}
```

### iface.send_frame

Send one management frame through cfg80211's own transmit path (NL80211_CMD_FRAME, the command wpa_supplicant and hostapd use for theirs): the caller's bytes go to the kernel as they are, on the interface's channel or on the frequency given, and the op answers the cookie the kernel's reply names for the frame and its TX status (acked or not) as the driver reported it, within the call's timeout.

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
| `ifname` | yes | [Ifname](#ifname) | - |
| `frame` | yes | `{"pattern": "^([0-9a-fA-F]{2})+$", "type": "string"}` | - |
| `freq` | no | [Freq](#freq) | valid values: the frequencies this adapter lists now: adapter.capabilities bands.<band>.freqs (an op refuses any other before sending) |
| `wait_ms` | no | `{"maximum": 4294967295, "minimum": 10, "type": "integer", "x-policy": "NL80211_MIN_REMAIN_ON_CHANNEL_TIME is the kernel's floor; the ceiling is the wiphy's MAX_REMAIN_ON_CHANNEL_DURATION, checked live"}` | set by the SDK (NL80211_MIN_REMAIN_ON_CHANNEL_TIME is the kernel's floor; the ceiling is the wiphy's MAX_REMAIN_ON_CHANNEL_DURATION, checked live): 10..4294967295 |
| `dont_wait_for_ack` | no | `{"default": false, "type": "boolean"}` | - |

Result `frame`: [FrameSent](#framesent)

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

### counters.watch

Two reads of an interface's counters a window apart: their deltas, and the share of A-MPDUs that lost their first MPDU.

The counters are read, the op waits duration_ms, and they are read again; each counter (kind counter in api/counters.json) comes with both values and the delta. A window is not valid when the two reads do not count in one record: the epoch changed, or a counter went backward; deltas and the estimate are then null, never negative. head_loss estimates, from the four monitor A-MPDU counters, the share of A-MPDUs the interface received whose first MPDU did not arrive or came without its PHY status: b = orphan_burst / (orphan_burst + head), with its Wilson 95 % interval, and m, the share of aggregated MPDUs that had neither a PHY status of their own nor a match. Both are lower bounds: two such A-MPDUs in a row with one transmitter, rate and scrambler seed count as one, and an MPDU behind a lost first MPDU can match the A-MPDU before it. The counters move only for frames monitor mode delivers to the adapter interface (read_from), also when the op is called on a vif. Their meaning depends on the receive filter: with fcsfail (mon_fcsfail_if 1) a first MPDU with a bad FCS counts as head; without it such an MPDU is not taken, and its A-MPDU counts as one whose first MPDU did not arrive. A counter this module does not have is named in head_loss.absent, never read as 0.

| | |
|:---|:---|
| Safety | read |
| Privilege | none |
| Idempotent | yes |
| Since | 1.3 |
| Conformance case | `counters_watch` |
| Python | `Interface(ifname).counters.watch(duration_ms, *, names=None, timeout_ms=None)` |
| Python, client | `client().counters.watch(ifname, duration_ms, *, names=None, timeout_ms=None)` |
| Tool | `rtl8814au_counters_watch`; options: timeout_ms |
| Transport | ethtool `{"requests": ["ETHTOOL_GDRVINFO", "ETHTOOL_GSSET_INFO", "ETHTOOL_GSTRINGS", "ETHTOOL_GSTATS"]}` |
| Transport | sysfs `{"paths": ["/sys/module/MODULE/srcversion", "/sys/class/ieee80211/*/device/driver/module", "/sys/class/ieee80211/*/device/../devnum"]}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_IFINDEX"], "cmd": "NL80211_CMD_GET_INTERFACE"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_SPLIT_WIPHY_DUMP"], "cmd": "NL80211_CMD_GET_WIPHY"}` |
| Transport | procfs `{"paths": ["/proc/sys/kernel/random/boot_id"]}` |
| Errors | `not_found`, `not_our_driver`, `invalid_argument`, `no_device`, `timeout`, `kernel`, `unavailable` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `ifname` | yes | [Ifname](#ifname) | - |
| `duration_ms` | yes | `{"minimum": 1, "type": "integer", "x-policy": "an SDK bound on one watch"}` | set by the SDK (an SDK bound on one watch): >= 1 |
| `names` | no | `{"items": {"type": "string"}, "type": "array"}` | - |

Result `watch`: [CountersWatch](#counterswatch)

Example: two seconds of a monitor interface receiving A-MPDUs

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: ethtool_values, files (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `counters.watch`, args `{"duration_ms": 2000, "ifname": "wlan0"}`.

CLI: `python -m rtl8814au counters.watch --args '{"duration_ms": 2000, "ifname": "wlan0"}'`

Its `result`:

```json
{
  "counters": [
    {
      "delta": 0,
      "end": 1,
      "name": "rx_drop_agg_chain",
      "start": 1,
      "unit": "transfers"
    },
    {
      "delta": 0,
      "end": 2,
      "name": "rx_skip_crc_err",
      "start": 2,
      "unit": "frames"
    },
    {
      "delta": 0,
      "end": 3,
      "name": "tx_acked",
      "start": 3,
      "unit": "frames"
    },
    {
      "delta": 1000,
      "end": 6000,
      "name": "rx_mon_ampdu_head",
      "start": 5000,
      "unit": "PPDUs"
    },
    {
      "delta": 3000,
      "end": 18000,
      "name": "rx_mon_ampdu_hit",
      "start": 15000,
      "unit": "MPDUs"
    },
    {
      "delta": 30,
      "end": 70,
      "name": "rx_mon_ampdu_orphan",
      "start": 40,
      "unit": "MPDUs"
    },
    {
      "delta": 12,
      "end": 16,
      "name": "rx_mon_ampdu_orphan_burst",
      "start": 4,
      "unit": "PPDUs"
    }
  ],
  "elapsed_ms": 2000,
  "epoch": {
    "boot_id": "00000000-0000-4000-8000-000000000000",
    "ifindex": 319,
    "rtw_api": "1.6+0512b244a009",
    "srcversion": "0123456789ABCDEF0123456",
    "usb_devnum": 3
  },
  "head_loss": {
    "absent": [],
    "b": 0.011857707509881422,
    "b_high": 0.020611547512268392,
    "b_low": 0.006795875062274724,
    "m": 0.007444168734491315,
    "mpdus_per_burst": 3.9822134387351777,
    "n": 1012,
    "reason": null
  },
  "invalid_reason": null,
  "read_from": "wlan0",
  "receive_filter": {
    "changed": false,
    "mon_fcsfail_if": 0,
    "mon_fcsfail_vif": 0,
    "state": "default"
  },
  "valid": true
}
```

Example: a gauge named as a counter

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: ethtool_values, fcsfail_gauges, files (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `counters.watch`, args `{"duration_ms": 10, "ifname": "wlan0", "names": ["mon_fcsfail_if"]}`.

CLI: `python -m rtl8814au counters.watch --args '{"duration_ms": 10, "ifname": "wlan0", "names": ["mon_fcsfail_if"]}'`

Refused, nothing sent; the error envelope (abridged):

```json
{
  "error": {
    "code": "invalid_argument",
    "hint": "counters.read reads gauges and thresholds as they are now"
  },
  "ok": false,
  "op": "counters.watch"
}
```

### station.link

What `iw dev IF link` prints, from nl80211 alone: the BSS the interface is linked to (BSSID, SSID, frequency, beacon interval) and that AP's own entry (signal, rates, counts); not linked is a normal answer.

The link is the GET_SCAN entry of this interface that carries a status (cfg80211 puts one only on the BSS the interface is authenticated with, linked to or joined to); its BSSID, SSID (from the entry's SSID element), frequency and beacon interval come from that entry, and station is that AP's own entry, read with GET_STATION of that BSSID, in the shape station.list gives each peer. No entry with a status is connected false with every other field null, not an error: a monitor interface, the monitor vif and a station with no link all answer so. A link whose station entry is gone by the second read (the link went down between the reads) keeps the BSS with station null and a warning. No wpa_supplicant is needed: sta.status is the op that reads one.

| | |
|:---|:---|
| Safety | read |
| Privilege | none |
| Idempotent | yes |
| Since | 1.3 |
| Conformance case | `station_link` |
| Python | `Interface(ifname).station.link(*, timeout_ms=None)` |
| Python, client | `client().station.link(ifname, *, timeout_ms=None)` |
| Tool | `rtl8814au_station_link`; options: timeout_ms |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_IFINDEX"], "cmd": "NL80211_CMD_GET_SCAN"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_IFINDEX", "NL80211_ATTR_MAC"], "cmd": "NL80211_CMD_GET_STATION"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_IFINDEX"], "cmd": "NL80211_CMD_GET_INTERFACE"}` |
| Transport | nl80211 `{"attrs": ["NL80211_ATTR_SPLIT_WIPHY_DUMP"], "cmd": "NL80211_CMD_GET_WIPHY"}` |
| Transport | sysfs `{"paths": ["/sys/class/ieee80211/*/device/driver/module"]}` |
| Errors | `not_found`, `not_our_driver`, `invalid_argument`, `no_device`, `timeout`, `kernel`, `unavailable` |

Parameters:

| Name | Required | Schema | Values |
|:---|:---|:---|:---|
| `ifname` | yes | [Ifname](#ifname) | - |

Result `link`: [StationLink](#stationlink)

Example: a station associated with an AP

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, get_interface_channel, scan_dump, station_get (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `station.link`, args `{"ifname": "wlan0"}`.

CLI: `python -m rtl8814au station.link --args '{"ifname": "wlan0"}'`

Its `result`:

```json
{
  "beacon_interval_tu": 100,
  "bssid": "02:00:00:00:02:01",
  "connected": true,
  "freq_mhz": 2437,
  "ifname": "wlan0",
  "ssid": "rtl8814au-test",
  "station": {
    "bss_param": {
      "beacon_interval_tu": 100,
      "cts_protection": false,
      "dtim_period": 3,
      "short_preamble": false,
      "short_slot_time": true
    },
    "chain_signal_dbm": [
      -40,
      -43
    ],
    "connected_s": 3600,
    "flags": {
      "associated": true,
      "authenticated": true,
      "authorized": true,
      "mfp": false,
      "short_preamble": null,
      "spp_amsdu": null,
      "tdls_peer": null,
      "wme": true
    },
    "inactive_ms": 120,
    "mac": "02:00:00:00:02:01",
    "rx_bitrate": {
      "kbps": 390000,
      "mcs": null,
      "short_gi": false,
      "vht_mcs": 9,
      "vht_nss": 1,
      "width_mhz": 80
    },
    "rx_bytes": 123456,
    "rx_packets": 1000,
    "signal_avg_dbm": null,
    "signal_dbm": -41,
    "tx_bitrate": {
      "kbps": 866700,
      "mcs": null,
      "short_gi": true,
      "vht_mcs": 9,
      "vht_nss": 2,
      "width_mhz": 80
    },
    "tx_bytes": 654321,
    "tx_failed": 3,
    "tx_packets": 900,
    "tx_retries": 12
  },
  "status": "associated"
}
```

Example: a monitor interface, linked to nothing

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, scan_dump (python/tests/owed.json). One adapter's answer: yours reports its own.

Op `station.link`, args `{"ifname": "wlan0"}`.

CLI: `python -m rtl8814au station.link --args '{"ifname": "wlan0"}'`

Its `result`:

```json
{
  "beacon_interval_tu": null,
  "bssid": null,
  "connected": false,
  "freq_mhz": null,
  "ifname": "wlan0",
  "ssid": null,
  "station": null,
  "status": null
}
```

## Schemas

### AdapterIdentity

```json
{
  "additionalProperties": false,
  "description": "An adapter of this driver: its wiphy, its USB device (null when sysfs does not show it), the version of the firmware its chip runs as the driver reports it (ethtool's driver information, fw_version; null when it reports none: the chip runs none because the adapter is down or the driver keeps it powered off while idle, the module was built before it reported the firmware, or no interface of the adapter answers ethtool), and chip_cut, null in this version: the driver does not report the chip's cut",
  "properties": {
    "chip_cut": {
      "type": "null"
    },
    "firmware": {
      "type": [
        "string",
        "null"
      ]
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

### Alpha2

```json
{
  "description": "An ISO 3166-1 alpha-2 country code in capitals, or 00 for the world domain.",
  "pattern": "^([A-Z]{2}|00)$",
  "type": "string",
  "x-policy": "the SDK takes a country in capitals, the regulatory database's own form (the kernel's check also lets lowercase letters through)"
}
```

### Answer

```json
{
  "additionalProperties": false,
  "description": "One received frame the exchange took as an answer.",
  "properties": {
    "delta_ns": {
      "description": "ts_ns minus the host's estimated time of the last send at or before the frame's arrival (see Exchange)",
      "type": "integer"
    },
    "frame": {
      "$ref": "#/components/schemas/Frame"
    },
    "ts_ns": {
      "description": "the kernel's receive timestamp of the frame, nanoseconds since the epoch",
      "type": "integer"
    }
  },
  "required": [
    "ts_ns",
    "delta_ns",
    "frame"
  ],
  "type": "object"
}
```

### ApClient

```json
{
  "additionalProperties": false,
  "description": "One associated client as hostapd lists it (STA-FIRST, STA-NEXT); null where the daemon reports nothing",
  "properties": {
    "aid": {
      "type": [
        "integer",
        "null"
      ]
    },
    "connected_s": {
      "type": [
        "integer",
        "null"
      ]
    },
    "flags": {
      "description": "hostapd's station flags, as it names them: AUTH, ASSOC, AUTHORIZED, WMM, HT, VHT, MFP, ...",
      "items": {
        "type": "string"
      },
      "type": "array"
    },
    "inactive_ms": {
      "type": [
        "integer",
        "null"
      ]
    },
    "mac": {
      "type": "string"
    },
    "signal_dbm": {
      "description": "dBm, from the driver's station dump; null where hostapd reports none, as for a client none of whose frames the driver measured yet",
      "type": [
        "integer",
        "null"
      ]
    }
  },
  "required": [
    "mac",
    "flags",
    "aid",
    "signal_dbm",
    "inactive_ms",
    "connected_s"
  ],
  "type": "object"
}
```

### ApStatus

```json
{
  "additionalProperties": false,
  "description": "An access point as hostapd reports it (STATUS, its first BSS) with its associated clients; null where the daemon reports nothing",
  "properties": {
    "bssid": {
      "type": [
        "string",
        "null"
      ]
    },
    "channel": {
      "type": [
        "integer",
        "null"
      ]
    },
    "clients": {
      "items": {
        "$ref": "#/components/schemas/ApClient"
      },
      "type": "array"
    },
    "freq": {
      "description": "MHz",
      "type": [
        "integer",
        "null"
      ]
    },
    "ifname": {
      "$ref": "#/components/schemas/Ifname"
    },
    "ssid": {
      "description": "the SSID's bytes as UTF-8 text",
      "type": [
        "string",
        "null"
      ]
    },
    "state": {
      "description": "hostapd's interface state: ENABLED (running), DISABLED, COUNTRY_UPDATE, ACS, HT_SCAN, DFS, UNINITIALIZED, ...",
      "pattern": "^[A-Z0-9_]+$",
      "type": "string"
    }
  },
  "required": [
    "ifname",
    "state",
    "ssid",
    "bssid",
    "freq",
    "channel",
    "clients"
  ],
  "type": "object"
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

### BitrateBand

```json
{
  "additionalProperties": false,
  "properties": {
    "gi": {
      "description": "the guard interval: default (rate adaptation picks), lgi (long only, for every peer of the band, also one the rates leave its own), sgi (short forced; this driver refuses it)",
      "enum": [
        "default",
        "lgi",
        "sgi"
      ]
    },
    "ht_mcs": {
      "description": "HT MCS indexes; [] leaves none",
      "items": {
        "maximum": 76,
        "minimum": 0,
        "type": "integer",
        "x-policy": "the 77 MCS bits of the HT mask nl80211 carries; the band's own MCS are checked at call time"
      },
      "type": "array"
    },
    "legacy": {
      "description": "legacy rates, Mbps (1, 2, 5.5, 11, 6 ... 54 as the band lists them); [] leaves none",
      "items": {
        "maximum": 63.5,
        "minimum": 0.5,
        "type": "number",
        "x-policy": "what a legacy rate byte carries (7 bits of 500 kbps); the band's own rates are checked at call time"
      },
      "type": "array"
    },
    "vht_mcs": {
      "description": "VHT MCS per stream: item n lists the MCS of n+1 streams (at most 8 streams); a stream not listed gets none",
      "items": {
        "items": {
          "maximum": 9,
          "minimum": 0,
          "type": "integer",
          "x-policy": "the 10 MCS bits per stream of struct nl80211_txrate_vht; the band's own map is checked at call time"
        },
        "type": "array"
      },
      "type": "array"
    }
  },
  "type": "object"
}
```

### BitrateBandResult

```json
{
  "additionalProperties": false,
  "properties": {
    "gi": {
      "enum": [
        "default",
        "lgi",
        "sgi"
      ]
    },
    "ht_mcs": {
      "items": {
        "type": "integer"
      },
      "type": [
        "array",
        "null"
      ]
    },
    "legacy_mbps": {
      "items": {
        "type": "number"
      },
      "type": [
        "array",
        "null"
      ]
    },
    "legacy_raw": {
      "description": "NL80211_TXRATE_LEGACY as sent: 500 kbps units",
      "items": {
        "type": "integer"
      },
      "type": [
        "array",
        "null"
      ]
    },
    "vht_mcs": {
      "items": {
        "items": {
          "type": "integer"
        },
        "type": "array"
      },
      "type": [
        "array",
        "null"
      ]
    },
    "vht_raw": {
      "description": "NL80211_TXRATE_VHT as sent: the 16 bytes of struct nl80211_txrate_vht (__u16 mcs[8], host order)",
      "items": {
        "type": "integer"
      },
      "type": [
        "array",
        "null"
      ]
    }
  },
  "required": [
    "legacy_mbps",
    "legacy_raw",
    "ht_mcs",
    "vht_mcs",
    "vht_raw",
    "gi"
  ],
  "type": "object"
}
```

### BitrateBands

```json
{
  "additionalProperties": {
    "$ref": "#/components/schemas/BitrateBand"
  },
  "description": "band word (2ghz, 5ghz, ...) -> its mask",
  "type": "object"
}
```

### Bitrates

```json
{
  "additionalProperties": false,
  "properties": {
    "bands": {
      "additionalProperties": {
        "$ref": "#/components/schemas/BitrateBandResult"
      },
      "description": "each band given, as sent (null: the field was not given and keeps every rate of the band)",
      "type": "object"
    },
    "cleared": {
      "description": "true: no bands were given, every rate is back",
      "type": "boolean"
    },
    "ifname": {
      "type": "string"
    },
    "scope": {
      "description": "the driver keeps one mask per interface",
      "enum": [
        "interface"
      ]
    },
    "standing": {
      "description": "requested: the mask as the driver took it (its ACK); nl80211 has no read path for the mask in force",
      "enum": [
        "requested"
      ]
    }
  },
  "required": [
    "ifname",
    "scope",
    "cleared",
    "bands",
    "standing"
  ],
  "type": "object"
}
```

### Bss

```json
{
  "additionalProperties": false,
  "description": "one entry of the GET_SCAN dump; every field but probe_response_seen is null when the kernel did not put it, never 0. ies are the elements of the last beacon or probe response, beacon_ies those of the last beacon; hex strings",
  "properties": {
    "beacon_ies": {
      "type": [
        "string",
        "null"
      ]
    },
    "beacon_interval_tu": {
      "type": [
        "integer",
        "null"
      ]
    },
    "beacon_tsf": {
      "type": [
        "integer",
        "null"
      ]
    },
    "bssid": {
      "type": [
        "string",
        "null"
      ]
    },
    "capability": {
      "type": [
        "integer",
        "null"
      ]
    },
    "chain_signal_dbm": {
      "description": "dBm per receive chain, indexed by chain number; null for a chain not reported",
      "items": {
        "type": [
          "integer",
          "null"
        ]
      },
      "type": [
        "array",
        "null"
      ]
    },
    "elements": {
      "items": {
        "$ref": "#/components/schemas/Element"
      },
      "type": [
        "array",
        "null"
      ]
    },
    "freq_mhz": {
      "type": [
        "integer",
        "null"
      ]
    },
    "fresh": {
      "description": "scan.results: seen_ms_ago is at most max_age_ms; scan.run: seen_ms_ago is at most elapsed_ms, the milliseconds from the moment the trigger was sent to the scan's end event, so fresh means this scan heard the entry; null when the kernel gave no seen_ms_ago",
      "type": [
        "boolean",
        "null"
      ]
    },
    "ies": {
      "type": [
        "string",
        "null"
      ]
    },
    "last_seen_boottime_ns": {
      "type": [
        "integer",
        "null"
      ]
    },
    "probe_response_seen": {
      "type": "boolean"
    },
    "seen_ms_ago": {
      "type": [
        "integer",
        "null"
      ]
    },
    "signal_mbm": {
      "type": [
        "integer",
        "null"
      ]
    },
    "ssid": {
      "description": "the SSID element as UTF-8 text, empty for a hidden SSID; null without one or when it is not UTF-8 (its element keeps the bytes)",
      "type": [
        "string",
        "null"
      ]
    },
    "status": {
      "anyOf": [
        {
          "$ref": "#/components/schemas/BssStatusResult"
        },
        {
          "type": "null"
        }
      ]
    },
    "tsf": {
      "type": [
        "integer",
        "null"
      ]
    }
  },
  "required": [
    "bssid",
    "freq_mhz",
    "signal_mbm",
    "chain_signal_dbm",
    "seen_ms_ago",
    "last_seen_boottime_ns",
    "fresh",
    "tsf",
    "beacon_tsf",
    "beacon_interval_tu",
    "capability",
    "status",
    "ssid",
    "probe_response_seen",
    "ies",
    "beacon_ies",
    "elements"
  ],
  "type": "object"
}
```

### BssStatus

```json
{
  "description": "nl80211's BSS status: this interface is authenticated with, associated with, or joined to the BSS",
  "enum": [
    "authenticated",
    "associated",
    "ibss_joined"
  ],
  "x-uapi-enum": "nl80211_bss_status"
}
```

### BssStatusResult

```json
{
  "anyOf": [
    {
      "$ref": "#/components/schemas/BssStatus"
    },
    {
      "pattern": "^unknown:[0-9]+$",
      "type": "string"
    }
  ],
  "description": "BssStatus as a result reports it: a value the vendored uAPI names do not have reads unknown:<the kernel's number>, with a warning"
}
```

### Bssid

```json
{
  "description": "a BSS's MAC address, colon hex",
  "pattern": "^[0-9A-Fa-f]{2}(:[0-9A-Fa-f]{2}){5}$",
  "type": "string"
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
    "ext_features": {
      "description": "the extended features the wiphy advertises (NL80211_ATTR_EXT_FEATURES), as nl80211_ext_feature_index names them without NL80211_EXT_FEATURE_, in index order; a bit the SDK's vendored names lack reads unknown:<N>",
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
        "$ref": "#/components/schemas/IftypeResult"
      },
      "type": "array"
    },
    "phy": {
      "type": "string"
    },
    "software_iftypes": {
      "items": {
        "$ref": "#/components/schemas/IftypeResult"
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
    "ext_features",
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
  "description": "What the capture did (declared == delivered). kernel_stored = frames that passed the kernel filter and got a place in the ring, kernel_dropped = those that found it full (PACKET_STATISTICS, summed); accounting is exact when kernel_stored == frames_returned + frames_unread held at close, else inexact with the numbers as measured. ended: timeout ends a monitor.sample, duration and max_bytes end a monitor.capture, the rest either. snaplen: radiotap (cut behind the radiotap header), full, or the bytes stored per frame. netdev_rx_dropped_delta = frames the interface itself dropped while the capture ran (its backlog was full), which no capture socket sees: its rx_dropped counter at the end minus at the start, not a count since boot; null when the counter could not be read or went back. no_signal = returned frames whose radiotap header names no signal field (no dBm antenna signal, no per-chain one), read from its presence words alone, ampdu + unknown == frames: ampdu = those carrying an A-MPDU status (a first MPDU whose PHY status gave no bandwidth, and with rtw_mon_ampdu_reuse=1 the MPDUs matched to one), unknown = the rest. At rtw_mon_ampdu_reuse=0 unknown is mostly the later MPDUs of A-MPDUs: the hardware gives a PHY status to the first MPDU only, and the driver does not guess which A-MPDU a later one belongs to; rtw_mon_ampdu_reuse=1 is the opt-in that groups them with their first MPDU (transmitter, rate, scrambler seed) and gives them its signal. The rest of unknown came without a PHY status or decoded no signal; the header does not say which. Frames whose header is not all stored or cannot be followed are in none. Null in a stream's report, which looks at no frame.",
  "properties": {
    "accounting": {
      "enum": [
        "exact",
        "inexact"
      ]
    },
    "completeness": {
      "description": "kernel_stored / mac_received: the frames the capture stored over the frames the MAC received intact in the same window, a ratio (1: every intact frame reached the ring). It is computed afresh for each capture from its own window, so nothing carries over between captures; the driver's totals carry on across a hardware init and start over only when the adapter is probed again, which reads `went_back`. As measured, never clamped and never 0 for want of data: above 1 when the ring stored frames the MAC did not count as intact (frames with a failed FCS, asked for with the monitor flag fcsfail) or from the window's ends. Below 1, the loss is split by stage in mac_fifo_dropped (the chip's FIFO), netdev_rx_dropped_delta (the interface's backlog) and kernel_dropped (the ring). Null, with the reason in completeness_unavailable, when it cannot be had. mac_received is a lower bound in a normal build: the frames of a period no read covered (a failed read, power save) are in no MAC total, so the figure can exceed 1 for that reason too; mac_reads tells how many periods were read. In MP mode or a DBG_RX_COUNTER_DUMP build, whose dumps reset the counters, the totals gain about a lap of the counter at each reset and the figure means nothing. While rtw_mac_rx_counters=1 the driver reads the counters with 19 control transfers on the command thread every watchdog period, and a command queued behind them (a channel hop sent with wait-for-ack) waits for them. Its standing is mac_received's: not confirmed on hardware until the rig case passes.",
      "minimum": 0,
      "type": [
        "number",
        "null"
      ]
    },
    "completeness_unavailable": {
      "additionalProperties": false,
      "description": "Why completeness is null; null when it is there. code: `no_ethtool` (no interface of the adapter answers ethtool -S; the reason names each one and its error), `no_rows` (the module has no mac_rx_* rows: it is older than these counters), `not_read` (mac_rx_reads did not move: rtw_mac_rx_counters is 0, or the capture ended within one watchdog period; set it to 1 and capture for longer), `went_back` (a total went back: the adapter was probed again during the capture), `filtered` (a capture filter kept only part of the frames; the mac_* counts are still given), `none_received` (the MAC counted no intact frame; the mac_* counts are 0, not null), `open` (a running stream's stats: the counts are read at its close). reason: the same, as a sentence.",
      "properties": {
        "code": {
          "enum": [
            "no_ethtool",
            "no_rows",
            "not_read",
            "went_back",
            "filtered",
            "none_received",
            "open"
          ]
        },
        "reason": {
          "type": "string"
        }
      },
      "required": [
        "code",
        "reason"
      ],
      "type": [
        "object",
        "null"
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
    "mac_fifo_dropped": {
      "description": "Frames the MAC dropped with its receive FIFO full while the capture ran (MPDUs): mac_rx_fifo_drop at the close minus at the open, the loss before the USB transfer that no host counter sees. Null when mac_received is.",
      "minimum": 0,
      "type": [
        "integer",
        "null"
      ]
    },
    "mac_reads": {
      "description": "The driver's reads of the MAC counters inside the window (events): mac_rx_reads at the close minus at the open, at least 1 when the counts are there; with few reads the window's ends weigh more. A watchdog period whose read failed (a failed USB transfer) is no read, and the periods power save skips are not read either: their frames are in no MAC total, so mac_reads against the capture's duration over 2 s tells how many periods were missed. Null when mac_received is.",
      "minimum": 0,
      "type": [
        "integer",
        "null"
      ]
    },
    "mac_received": {
      "description": "Frames the MAC received with a good FCS while the capture ran (MPDUs): the sum of the ethtool -S rows mac_rx_ok_cck, mac_rx_ok_ofdm, mac_rx_ok_ht and mac_rx_ok_vht at the close minus at the open, read from the capture interface or, when it has no ethtool -S (a monitor vif), another interface of the same wiphy. The driver keeps these totals only while the module parameter rtw_mac_rx_counters=1 (default 0, settable at run time) and folds the MAC's counts into them once a watchdog period (2 s), so the window is exact to one watchdog period at each end. The parameter must stay 1 for the whole capture: frames received while it was 0 are in no total. Null when completeness_unavailable has the code `no_ethtool`, `no_rows`, `not_read`, `went_back` or `open`. Which selector of the MAC's counter register holds which count on this chip, and the counters' width, are not confirmed on hardware yet: the number is provisional until the rig case passes.",
      "minimum": 0,
      "type": [
        "integer",
        "null"
      ]
    },
    "malformed": {
      "minimum": 0,
      "type": "integer"
    },
    "netdev_rx_dropped_delta": {
      "minimum": 0,
      "type": [
        "integer",
        "null"
      ]
    },
    "no_signal": {
      "additionalProperties": false,
      "properties": {
        "ampdu": {
          "minimum": 0,
          "type": "integer"
        },
        "frames": {
          "minimum": 0,
          "type": "integer"
        },
        "unknown": {
          "minimum": 0,
          "type": "integer"
        }
      },
      "required": [
        "frames",
        "ampdu",
        "unknown"
      ],
      "type": [
        "object",
        "null"
      ]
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
    "engine",
    "netdev_rx_dropped_delta",
    "no_signal",
    "mac_received",
    "mac_fifo_dropped",
    "mac_reads",
    "completeness",
    "completeness_unavailable"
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

### ChanWidthResult

```json
{
  "anyOf": [
    {
      "$ref": "#/components/schemas/ChanWidth"
    },
    {
      "pattern": "^unknown:[0-9]+$",
      "type": "string"
    }
  ],
  "description": "ChanWidth as a result reports it: a value the vendored uAPI names do not have reads unknown:<the kernel's number>, with a warning"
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

### CounterDelta

```json
{
  "additionalProperties": false,
  "properties": {
    "delta": {
      "description": "end - start; null when the window is not valid, never negative",
      "minimum": 0,
      "type": [
        "integer",
        "null"
      ]
    },
    "end": {
      "description": "null when the end read lacks the counter",
      "type": [
        "integer",
        "null"
      ]
    },
    "name": {
      "type": "string"
    },
    "start": {
      "type": "integer"
    },
    "unit": {
      "type": [
        "string",
        "null"
      ]
    }
  },
  "required": [
    "name",
    "unit",
    "start",
    "end",
    "delta"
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
            "description": "the row's number as the row documents it: a row the manifest marks signed is decoded from ethtool's u64 back to its sign, so it can be negative",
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
      "$ref": "#/components/schemas/Epoch"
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

### CountersWatch

```json
{
  "additionalProperties": false,
  "properties": {
    "counters": {
      "items": {
        "$ref": "#/components/schemas/CounterDelta"
      },
      "type": "array"
    },
    "elapsed_ms": {
      "description": "the time between the two reads, on the monotonic clock",
      "minimum": 0,
      "type": "integer"
    },
    "epoch": {
      "$ref": "#/components/schemas/Epoch"
    },
    "head_loss": {
      "$ref": "#/components/schemas/HeadLoss"
    },
    "invalid_reason": {
      "type": [
        "string",
        "null"
      ]
    },
    "read_from": {
      "description": "the interface whose counters were read: the one named, or for a monitor vif (no ethtool statistics of its own) the adapter interface on its wiphy",
      "type": "string"
    },
    "receive_filter": {
      "$ref": "#/components/schemas/ReceiveFilter"
    },
    "valid": {
      "description": "false when the two reads do not count in one record: the epoch changed (the module reloaded, the interface was recreated, the machine rebooted) or a counter went backward; every delta and estimate is then null",
      "type": "boolean"
    }
  },
  "required": [
    "read_from",
    "elapsed_ms",
    "valid",
    "invalid_reason",
    "counters",
    "head_loss",
    "receive_filter",
    "epoch"
  ],
  "type": "object"
}
```

### CrcShare

```json
{
  "additionalProperties": false,
  "description": "a PHY type's CRC32 verdicts of the last tick period; null when its rows are missing",
  "properties": {
    "err_pct": {
      "description": "the failing share of the verdicts, null when there were none",
      "type": [
        "number",
        "null"
      ]
    },
    "total_ppdus": {
      "minimum": 0,
      "type": [
        "integer",
        "null"
      ]
    }
  },
  "required": [
    "total_ppdus",
    "err_pct"
  ],
  "type": [
    "object",
    "null"
  ]
}
```

### CtrlDir

```json
{
  "description": "An absolute directory of a daemon's control sockets (its ctrl_interface), printable ASCII without spaces; the socket path stays inside the 104 bytes a unix socket address holds",
  "pattern": "^/[!-~]{0,80}$",
  "type": "string"
}
```

### DfsRegion

```json
{
  "description": "nl80211's DFS regions",
  "enum": [
    "unset",
    "fcc",
    "etsi",
    "jp"
  ],
  "x-uapi-enum": "nl80211_dfs_regions"
}
```

### DfsRegionResult

```json
{
  "anyOf": [
    {
      "$ref": "#/components/schemas/DfsRegion"
    },
    {
      "pattern": "^unknown:[0-9]+$",
      "type": "string"
    }
  ],
  "description": "DfsRegion as a result reports it: a value the vendored uAPI names do not have reads unknown:<the kernel's number>, with a warning"
}
```

### DfsState

```json
{
  "description": "nl80211's DFS states of a channel",
  "enum": [
    "usable",
    "unavailable",
    "available"
  ],
  "x-uapi-enum": "nl80211_dfs_state"
}
```

### DfsStateResult

```json
{
  "anyOf": [
    {
      "$ref": "#/components/schemas/DfsState"
    },
    {
      "pattern": "^unknown:[0-9]+$",
      "type": "string"
    }
  ],
  "description": "DfsState as a result reports it: a value the vendored uAPI names do not have reads unknown:<the kernel's number>, with a warning"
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

### Element

```json
{
  "additionalProperties": false,
  "description": "one information element of ies: its id, the length its header declares (null for a stray last byte), the bytes there (len, hex); len < declared_len when the bytes end first",
  "properties": {
    "declared_len": {
      "maximum": 255,
      "minimum": 0,
      "type": [
        "integer",
        "null"
      ]
    },
    "hex": {
      "type": "string"
    },
    "id": {
      "maximum": 255,
      "minimum": 0,
      "type": "integer"
    },
    "len": {
      "minimum": 0,
      "type": "integer"
    }
  },
  "required": [
    "id",
    "declared_len",
    "len",
    "hex"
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

### Epoch

```json
{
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
            "wrong_state",
            "unavailable"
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

### Event

```json
{
  "additionalProperties": false,
  "properties": {
    "absent": {
      "description": "The sorted names of the data fields of this kind the kernel did not send, and, as old.<field>, of the old fields the watch did not know; a flag is never absent (absent reads false).",
      "items": {
        "type": "string"
      },
      "type": "array"
    },
    "cmd": {
      "description": "The uAPI command of the message (NL80211_CMD_CONNECT, ...; RTM_NEWLINK for link; NL80211_CMD_GET_INTERFACE for channel, the dump the poll read).",
      "type": "string"
    },
    "data": {
      "$ref": "#/components/schemas/EventData"
    },
    "emitted_by": {
      "description": "driver when the loaded module calls a cfg80211 sender of this kind (api/nl80211.json), kernel when it calls none (the interface, link and regulatory kinds have no such sender), sdk_poll for channel: no message was sent, the SDK observed the change by polling",
      "enum": [
        "driver",
        "kernel",
        "sdk_poll"
      ]
    },
    "ifindex": {
      "description": "The interface index the message carried, null when it carried none.",
      "type": [
        "integer",
        "null"
      ]
    },
    "ifname": {
      "description": "The name of that interface in the adapter's interface set (read when the watch opened, and kept by the interface events since), null when the ifindex was not in it.",
      "type": [
        "string",
        "null"
      ]
    },
    "kind": {
      "$ref": "#/components/schemas/EventKind"
    },
    "old": {
      "anyOf": [
        {
          "$ref": "#/components/schemas/EventOld"
        },
        {
          "type": "null"
        }
      ],
      "description": "What the event changed, as it was before: the channel (ch_switch, ch_switch_started), the interface type (iface_type), the link state (link), the alpha2 (reg_change), the BSS the station was linked to (roam), the channel the poll had seen last (channel); null for every other kind."
    },
    "t_ms": {
      "description": "Milliseconds from the opening of the subscription to reading this message (for channel: to the poll that observed it).",
      "minimum": 0,
      "type": "integer"
    },
    "wiphy": {
      "description": "The wiphy the message carried, null when it carried none (the station, channel-switch and link messages send only an ifindex; a regulatory change of the kernel's own domain names no wiphy).",
      "type": [
        "integer",
        "null"
      ]
    }
  },
  "required": [
    "kind",
    "t_ms",
    "wiphy",
    "ifindex",
    "ifname",
    "cmd",
    "emitted_by",
    "data",
    "old",
    "absent"
  ],
  "type": "object"
}
```

### EventData

```json
{
  "additionalProperties": false,
  "description": "What the event's message carried, per kind: a field the kernel did not send is null and its name is in the event's absent, and a field of another kind is not present at all.",
  "properties": {
    "alpha2": {
      "description": "the country of the domain the change set; the kernel sends it only for a country domain, null otherwise (reg_change)",
      "type": [
        "string",
        "null"
      ]
    },
    "block_tx": {
      "description": "the announced switch blocks TX meanwhile; the kernel's flag, false when absent (ch_switch_started)",
      "type": "boolean"
    },
    "bssid": {
      "description": "the BSS the connect or roam named (connect, roam)",
      "type": [
        "string",
        "null"
      ]
    },
    "by_ap": {
      "description": "the AP ended the session rather than this station; the kernel's flag, false when absent (disconnect)",
      "type": "boolean"
    },
    "center_freq1": {
      "description": "MHz, the first center frequency of the new channel (ch_switch, ch_switch_started, channel)",
      "type": [
        "integer",
        "null"
      ]
    },
    "center_freq2": {
      "description": "MHz, the second center frequency (160 MHz and 80+80) (ch_switch, ch_switch_started, channel)",
      "type": [
        "integer",
        "null"
      ]
    },
    "count": {
      "description": "the announced switch's count (ch_switch_started)",
      "type": [
        "integer",
        "null"
      ]
    },
    "freq": {
      "description": "MHz of the channel switched to (ch_switch, ch_switch_started, channel)",
      "type": [
        "integer",
        "null"
      ]
    },
    "ifname": {
      "description": "the interface's name as the message carried it (iface_new, iface_del)",
      "type": [
        "string",
        "null"
      ]
    },
    "iftype": {
      "anyOf": [
        {
          "$ref": "#/components/schemas/IftypeResult"
        },
        {
          "type": "null"
        }
      ],
      "description": "the interface's type, new or changed to, as iface.list writes a type (iface_new, iface_type)"
    },
    "initiator": {
      "anyOf": [
        {
          "$ref": "#/components/schemas/RegInitiatorResult"
        },
        {
          "type": "null"
        }
      ],
      "description": "who asked for the regulatory change (reg_change)"
    },
    "key_idx": {
      "description": "the index of the key that failed (mic_failure)",
      "type": [
        "integer",
        "null"
      ]
    },
    "key_seq": {
      "description": "the key sequence of the frame whose MIC failed, hex text (mic_failure)",
      "type": [
        "string",
        "null"
      ]
    },
    "key_type": {
      "anyOf": [
        {
          "$ref": "#/components/schemas/KeyTypeResult"
        },
        {
          "type": "null"
        }
      ],
      "description": "the type of the key that failed (mic_failure)"
    },
    "mac": {
      "description": "the station that joined or left (station_new, station_del)",
      "type": [
        "string",
        "null"
      ]
    },
    "reason_code": {
      "description": "the disconnect's reason code, null when the kernel sent none (disconnect)",
      "type": [
        "integer",
        "null"
      ]
    },
    "req_ie": {
      "description": "the request information elements the kernel sent, hex text (connect, roam)",
      "type": [
        "string",
        "null"
      ]
    },
    "resp_ie": {
      "description": "the response information elements the kernel sent, hex text (connect, roam)",
      "type": [
        "string",
        "null"
      ]
    },
    "self_managed": {
      "description": "the change is of a wiphy that manages its own regulatory domain; the kernel's flag, false when absent (reg_change)",
      "type": "boolean"
    },
    "status_code": {
      "description": "the status code of the connect result; 1 with timed_out is a connect that timed out (connect)",
      "type": [
        "integer",
        "null"
      ]
    },
    "ta": {
      "description": "the transmitter address of the frame whose MIC failed (mic_failure)",
      "type": [
        "string",
        "null"
      ]
    },
    "timed_out": {
      "description": "the connect timed out; the kernel's flag, false when absent (connect)",
      "type": "boolean"
    },
    "timeout_reason": {
      "description": "nl80211's reason for the timed-out connect (connect)",
      "type": [
        "integer",
        "null"
      ]
    },
    "type": {
      "anyOf": [
        {
          "$ref": "#/components/schemas/RegTypeResult"
        },
        {
          "type": "null"
        }
      ],
      "description": "the kind of domain the change set (reg_change)"
    },
    "up": {
      "description": "the link is up: IFF_UP of the link message's flags (link)",
      "type": "boolean"
    },
    "width": {
      "anyOf": [
        {
          "type": "integer"
        },
        {
          "$ref": "#/components/schemas/ChanWidthResult"
        },
        {
          "type": "null"
        }
      ],
      "description": "the new channel width, as iface.info writes a width (ch_switch, ch_switch_started, channel)"
    }
  },
  "type": "object"
}
```

### EventKind

```json
{
  "description": "The events of one adapter that events.watch reads: from nl80211's mlme multicast group (connect to mic_failure), its config group (iface_new, iface_del, iface_type), its regulatory group (reg_change) and rtnetlink's link group (link), and the channel changes the SDK observed by polling the interfaces' channels (channel). Event.cmd names the command behind the kind",
  "enum": [
    "connect",
    "roam",
    "disconnect",
    "station_new",
    "station_del",
    "ch_switch",
    "ch_switch_started",
    "mic_failure",
    "iface_new",
    "iface_del",
    "iface_type",
    "link",
    "reg_change",
    "channel"
  ],
  "x-policy": "the SDK's names for the events nl80211 reports in its mlme, config and regulatory multicast groups and rtnetlink in its link group, and for the channel changes the SDK's own poll observes (Event.cmd names the command behind each)"
}
```

### EventOld

```json
{
  "additionalProperties": false,
  "description": "The old value of what an event changed, per kind, from the snapshot the watch read after it joined its groups and each event since: a field the watch did not know is null and named in the event's absent as old.<field>, and a field of another kind is not present at all.",
  "properties": {
    "alpha2": {
      "description": "the alpha2 before the change: the adapter's own domain's when the event names this wiphy, else the kernel's; null after a change that carried none (reg_change)",
      "type": [
        "string",
        "null"
      ]
    },
    "bssid": {
      "description": "the BSS the station was linked to before the roam: the one it was linked to when the watch opened, or the one a successful connect or the roam before named since; null when it was linked to none (a disconnect or a failed connect since) (roam)",
      "type": [
        "string",
        "null"
      ]
    },
    "center_freq1": {
      "description": "MHz, the first center frequency before the switch (ch_switch, ch_switch_started, channel)",
      "type": [
        "integer",
        "null"
      ]
    },
    "center_freq2": {
      "description": "MHz, the second center frequency before the switch (ch_switch, ch_switch_started, channel)",
      "type": [
        "integer",
        "null"
      ]
    },
    "freq": {
      "description": "MHz of the channel before the switch (ch_switch, ch_switch_started, channel)",
      "type": [
        "integer",
        "null"
      ]
    },
    "iftype": {
      "anyOf": [
        {
          "$ref": "#/components/schemas/IftypeResult"
        },
        {
          "type": "null"
        }
      ],
      "description": "the interface's type before the change (iface_type)"
    },
    "up": {
      "description": "whether the link was up before; null for the first link message of an interface added while the watch ran (link)",
      "type": [
        "boolean",
        "null"
      ]
    },
    "width": {
      "anyOf": [
        {
          "type": "integer"
        },
        {
          "$ref": "#/components/schemas/ChanWidthResult"
        },
        {
          "type": "null"
        }
      ],
      "description": "the channel width before the switch, as iface.info writes a width (ch_switch, ch_switch_started, channel)"
    }
  },
  "type": "object"
}
```

### EventWatch

```json
{
  "additionalProperties": false,
  "properties": {
    "channel_polls": {
      "description": "How many interface dumps the channel poll read (one each channel_poll_ms and one when the window ends; none when channel was not asked for).",
      "minimum": 0,
      "type": "integer"
    },
    "elapsed_ms": {
      "description": "Milliseconds from the opening of the subscription to the end of the watch.",
      "minimum": 0,
      "type": "integer"
    },
    "ended": {
      "description": "duration: the window passed; max_events: max_events were delivered first",
      "enum": [
        "duration",
        "max_events"
      ]
    },
    "events": {
      "description": "The events of this adapter the watch read, in the order they arrived.",
      "items": {
        "$ref": "#/components/schemas/Event"
      },
      "type": "array"
    },
    "groups": {
      "description": "The nl80211 multicast groups the watch joined, sorted: those the asked kinds need (mlme, config, regulatory), plus, when its kinds include one whose messages send only an ifindex, the config group too, whether or not an interface kind was asked for (the interface set is what those messages are recognized by); a watch of channel joins the config group too",
      "items": {
        "type": "string"
      },
      "type": "array"
    },
    "lost": {
      "description": "a socket buffer of the watch overran at least once: events were lost and this list is incomplete",
      "type": "boolean"
    },
    "overruns": {
      "description": "How many times a socket buffer of the watch overran, the nl80211 socket's and the rtnetlink socket's counted together (each loses an unknown number of events).",
      "minimum": 0,
      "type": "integer"
    },
    "rtnetlink": {
      "description": "The rtnetlink multicast groups the watch joined, on a socket of its own: RTMGRP_LINK when link was asked for, else none",
      "items": {
        "type": "string"
      },
      "type": "array"
    },
    "wiphy": {
      "description": "The watched adapter.",
      "type": "integer"
    }
  },
  "required": [
    "wiphy",
    "events",
    "ended",
    "elapsed_ms",
    "lost",
    "overruns",
    "groups",
    "rtnetlink",
    "channel_polls"
  ],
  "type": "object"
}
```

### Exchange

```json
{
  "additionalProperties": false,
  "description": "What one monitor.exchange call sent and heard. The frames heard are stamped by the kernel's clock for the instant it took them; the sends are stamped by the transport for the instant the kernel took each frame's bytes, waits included. These are two clocks, not corrected for drift between them: delta_ns is the honest as-measured difference from the send the pacing plan places the frame at (send k begins interval_ms*k after the first, the loop's own rule), sound for a self-echo or an exchange of tens of milliseconds, not a sub-microsecond claim about the air. The window opens at the first send and closes window_ms after the last one, on the real send stamps; stopped_at_deadline says the call's timeout_ms closed it first. A frame received inside the window whose bytes are one of the frames that was sent (the FCS the hardware appends not counted) is the interface hearing itself: counted in self_rx, never an answer. Whether a radio hears its own transmission at all is a property of the radio; it is reported, never assumed. An injected frame goes out behind the same channel access as every other frame, so nothing here is timed at SIFS.",
  "properties": {
    "answers": {
      "description": "the frames received inside the window that the match rule took, in receive order, at most max_answers of them",
      "items": {
        "$ref": "#/components/schemas/Answer"
      },
      "type": "array"
    },
    "errors": {
      "description": "frames the kernel refused, each of them not sent",
      "minimum": 0,
      "type": "integer"
    },
    "first_errno": {
      "anyOf": [
        {
          "type": "integer"
        },
        {
          "type": "null"
        }
      ],
      "description": "the errno of the first refused frame (105 is ENOBUFS, the driver's transmit pool full), null when errors is 0"
    },
    "self_rx": {
      "$ref": "#/components/schemas/SelfRx"
    },
    "sent": {
      "description": "frames the kernel accepted",
      "minimum": 0,
      "type": "integer"
    },
    "stopped_at_deadline": {
      "description": "the call's timeout_ms closed the window before window_ms after the last send had come",
      "type": "boolean"
    },
    "window_ms": {
      "description": "the window the call was asked to listen",
      "minimum": 1,
      "type": "integer"
    }
  },
  "required": [
    "sent",
    "errors",
    "first_errno",
    "answers",
    "self_rx",
    "window_ms",
    "stopped_at_deadline"
  ],
  "type": "object"
}
```

### FcsfailActive

```json
{
  "additionalProperties": false,
  "description": "whether the adapter's interface and its monitor vif ask for FCS-error frames now, from the module's gauges mon_fcsfail_if and mon_fcsfail_vif (nl80211 never reports monitor flags back); unknown when the module has no such gauges. The gauges report the ask, not the delivery: beside a station a monitor vif's flag delivers nothing, FCS-error frames reach a monitor interface only while it is in monitor mode",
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

### FrameSent

```json
{
  "additionalProperties": false,
  "description": "One frame iface.send_frame handed to cfg80211, and what the kernel answered about it: the cookie and the TX status event of that cookie.",
  "properties": {
    "acked": {
      "description": "the ACK flag of the TX status event of this cookie (docs/limitations.md says what it means on this driver), null when no status was requested",
      "type": [
        "boolean",
        "null"
      ]
    },
    "cookie": {
      "description": "the cookie the kernel's reply names for the frame (drawn by cfg80211, or by the driver on older kernels), null when no status was requested",
      "minimum": 0,
      "type": [
        "integer",
        "null"
      ]
    },
    "freq_mhz": {
      "description": "the frequency the frame was sent on, null when none was asked for (the driver's current channel)",
      "type": [
        "integer",
        "null"
      ]
    },
    "ifname": {
      "type": "string"
    },
    "len": {
      "description": "the frame's length in octets, as sent",
      "minimum": 0,
      "type": "integer"
    },
    "off_channel": {
      "description": "the op asked cfg80211 for off-channel transmit (OFFCHANNEL_TX_OK)",
      "type": "boolean"
    },
    "status_requested": {
      "description": "false with dont_wait_for_ack: no cookie and no status were asked for",
      "type": "boolean"
    },
    "wait_ms": {
      "description": "the wait on the channel asked for (DURATION), null when none was",
      "type": [
        "integer",
        "null"
      ]
    }
  },
  "required": [
    "ifname",
    "len",
    "freq_mhz",
    "off_channel",
    "wait_ms",
    "status_requested",
    "cookie",
    "acked"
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

### HeadLoss

```json
{
  "additionalProperties": false,
  "description": "the share of A-MPDUs the interface received whose first MPDU did not arrive or came without its PHY status, from the deltas of rx_mon_ampdu_head, _hit, _orphan and _orphan_burst",
  "properties": {
    "absent": {
      "description": "the four counters this module does not have (its live string set); the estimate is null while any is absent",
      "items": {
        "type": "string"
      },
      "type": "array"
    },
    "b": {
      "description": "orphan_burst / n, a lower bound on the share",
      "type": [
        "number",
        "null"
      ]
    },
    "b_high": {
      "description": "its high end; with no burst seen (b = 0) the most the share can be, z^2 / (n + z^2)",
      "type": [
        "number",
        "null"
      ]
    },
    "b_low": {
      "description": "the Wilson 95 % interval of b (z = 1.96), low end",
      "type": [
        "number",
        "null"
      ]
    },
    "m": {
      "description": "orphan / (head + hit + orphan): the MPDUs without a PHY status of their own and without a match, among the aggregated MPDUs counted; a point estimate",
      "type": [
        "number",
        "null"
      ]
    },
    "mpdus_per_burst": {
      "description": "(head + hit + orphan) / n",
      "type": [
        "number",
        "null"
      ]
    },
    "n": {
      "description": "the A-MPDUs counted: head + orphan_burst",
      "minimum": 0,
      "type": [
        "integer",
        "null"
      ]
    },
    "reason": {
      "description": "why b is null; null when it is not",
      "type": [
        "string",
        "null"
      ]
    }
  },
  "required": [
    "absent",
    "n",
    "b",
    "b_low",
    "b_high",
    "m",
    "mpdus_per_burst",
    "reason"
  ],
  "type": "object"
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
    "channel_max_mbm": {
      "description": "the maximum TX power the kernel's regulatory rules allow on the channel the interface is on, mBm (reg.get shows every channel's max_tx_power_mbm); always present, null when the interface is on no channel or the kernel reports no maximum for it. A request above it is sent and bounded by the driver (iface.set_txpower warns).",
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
      "$ref": "#/components/schemas/IftypeResult"
    },
    "mac": {
      "type": [
        "string",
        "null"
      ]
    },
    "power_save": {
      "description": "whether power save can run on the interface, from the driver (its ethtool -S row power_save): true when the build has power save (LPS), the module was loaded with it (rtw_power_mgnt other than 0), it is asked for and the interface is a station; the radio then sleeps while it is linked to an AP and idle. false otherwise, and always in the default build, which cannot sleep. null for the monitor vif, which has none, and from a module without the row (built before it): the state is then unknown, and power_save_requested is not it",
      "type": [
        "boolean",
        "null"
      ]
    },
    "power_save_requested": {
      "description": "the power save state cfg80211 keeps for the interface (GET_POWER_SAVE, what iw get power_save shows): the last request it accepted, which iface.set_power_save sets, not what the radio does (power_save says that); null for the monitor vif, which has none, and when the kernel reports none",
      "type": [
        "boolean",
        "null"
      ]
    },
    "tx_power_mbm": {
      "description": "the TX power in force, mBm per transmit path: as the driver reports it now (GET_INTERFACE); null when it reports none (the chip is not up, or no base power is known). iface.set_txpower sets it.",
      "type": [
        "integer",
        "null"
      ]
    },
    "up": {
      "type": "boolean"
    },
    "width": {
      "anyOf": [
        {
          "type": "integer"
        },
        {
          "$ref": "#/components/schemas/ChanWidthResult"
        },
        {
          "type": "null"
        }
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
    "channel_max_mbm",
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

### IfaceMac

```json
{
  "additionalProperties": false,
  "properties": {
    "ifname": {
      "type": "string"
    },
    "mac": {
      "description": "the address the interface reports after the request (GET_INTERFACE), lowercase",
      "type": [
        "string",
        "null"
      ]
    }
  },
  "required": [
    "ifname",
    "mac"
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
      "$ref": "#/components/schemas/IftypeResult"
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

### IftypeResult

```json
{
  "anyOf": [
    {
      "$ref": "#/components/schemas/Iftype"
    },
    {
      "pattern": "^unknown:[0-9]+$",
      "type": "string"
    }
  ],
  "description": "Iftype as a result reports it: a value the vendored uAPI names do not have reads unknown:<the kernel's number>, with a warning"
}
```

### Injection

```json
{
  "additionalProperties": false,
  "description": "What one monitor.inject call put on the air. sent counts the frames the kernel accepted, and a frame the driver drops after accepting it (a rate it cannot send on the band, width or chain count in force, a channel-plan or stopped-interface drop) is in sent too: acceptance is all the kernel answers about a frame, and what the driver did with an accepted frame afterwards shows only in the interface's netdev statistics (/sys/class/net/IF/statistics/tx_dropped). A frame the kernel itself refused (a transmit pool that stayed full through the transport's own waits, or any other send error) is counted in errors and the loop went on to the next frame. Injection uses the regulatory domain in force. An injected ACK or other control frame goes out behind the same channel access as every other frame, so it is NOT sent at SIFS (fine for a tool that runs its own exchange, useless as an acknowledgment to a live AP). path names which transmit path the call used and qdisc_bypass whether the sending socket bypassed the qdisc.",
  "properties": {
    "backpressure_waits": {
      "description": "waits of 10 ms the loop spent on a full transmit pool across the whole call",
      "minimum": 0,
      "type": "integer"
    },
    "bytes": {
      "description": "the 802.11 payload of the accepted frames, the radiotap header not counted",
      "minimum": 0,
      "type": "integer"
    },
    "elapsed_ns": {
      "description": "nanoseconds from the first send to the last",
      "minimum": 0,
      "type": "integer"
    },
    "errors": {
      "description": "frames the kernel refused, each of them not sent",
      "minimum": 0,
      "type": "integer"
    },
    "first_errno": {
      "anyOf": [
        {
          "type": "integer"
        },
        {
          "type": "null"
        }
      ],
      "description": "the errno of the first refused frame (105 is ENOBUFS, the driver's transmit pool full), null when errors is 0"
    },
    "path": {
      "description": "how the frames went out: 'ring' is the kernel's mapped TPACKET_V2 transmit ring (PACKET_TX_RING), which the SDK uses for an unpaced plan of 64 or more frames (count times the frames of the plan): one send() hands over a whole filled batch instead of one per frame; 'send' is the per-frame path, used for smaller plans, whenever interval_ms is not 0, and where the kernel has no transmit ring",
      "enum": [
        "ring",
        "send"
      ]
    },
    "pps": {
      "anyOf": [
        {
          "type": "number"
        },
        {
          "type": "null"
        }
      ],
      "description": "frames per second over elapsed_ns"
    },
    "qdisc_bypass": {
      "description": "whether the sending socket got the kernel's PACKET_QDISC_BYPASS: true means the frames were handed to the driver without the qdisc queueing them (and are not seen by other packet sockets), false means they passed the qdisc as any other socket's do",
      "type": "boolean"
    },
    "sent": {
      "description": "frames the kernel accepted",
      "minimum": 0,
      "type": "integer"
    },
    "stopped_at_deadline": {
      "description": "the call's timeout_ms stopped the loop; the rest of the plan was not sent",
      "type": "boolean"
    },
    "tx_times_ns": {
      "description": "only with tx.timestamp: the software transmit stamp of each accepted frame that got one, in send order, CLOCK_REALTIME nanoseconds (SO_TIMESTAMPING, SCM_TSTAMP_SND). It is the moment the driver submitted the USB transfer that carries the frame (frames that share a transfer share it), not the time it went on the air: no retry count and no completion status come with it, and a frame the driver dropped before the submit has none (fewer stamps than sent, and a warning says how many)",
      "items": {
        "minimum": 0,
        "type": "integer"
      },
      "type": "array"
    }
  },
  "required": [
    "sent",
    "errors",
    "first_errno",
    "backpressure_waits",
    "bytes",
    "elapsed_ns",
    "stopped_at_deadline",
    "pps",
    "path",
    "qdisc_bypass"
  ],
  "type": "object"
}
```

### KeyType

```json
{
  "description": "nl80211's MIC key types; the MIC failure event names the key type that failed",
  "enum": [
    "group",
    "pairwise",
    "peerkey"
  ],
  "x-uapi-enum": "nl80211_key_type"
}
```

### KeyTypeResult

```json
{
  "anyOf": [
    {
      "$ref": "#/components/schemas/KeyType"
    },
    {
      "pattern": "^unknown:[0-9]+$",
      "type": "string"
    }
  ],
  "description": "KeyType as a result reports it: a value the vendored uAPI names do not have reads unknown:<the kernel's number>, with a warning"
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

### MacAddress

```json
{
  "pattern": "^[0-9A-Fa-f]{2}(:[0-9A-Fa-f]{2}){5}$",
  "type": "string"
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

### Mbm

```json
{
  "description": "A power in mBm (1/100 dBm) per transmit path; what the adapter may use on a channel is that channel's max_tx_power_mbm (reg.get).",
  "type": "integer"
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

### MonitorFlagResult

```json
{
  "anyOf": [
    {
      "$ref": "#/components/schemas/MonitorFlag"
    },
    {
      "pattern": "^unknown:[0-9]+$",
      "type": "string"
    }
  ],
  "description": "MonitorFlag as a result reports it: a value the vendored uAPI names do not have reads unknown:<the kernel's number>, with a warning"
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
        "$ref": "#/components/schemas/MonitorFlagResult"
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
      "description": "Rtap keys this build fills on every frame, on some (with the condition from api/radiotap.json), or never; null when the module names no manifest of this SDK's MAJOR (no rtw_api, or another MAJOR), with a warning",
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
      "type": [
        "object",
        "null"
      ]
    },
    "radiotap_tx": {
      "additionalProperties": false,
      "description": "the radiotap fields this build reads on injection; null as radiotap_rx",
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
      "type": [
        "object",
        "null"
      ]
    },
    "tsft": {
      "description": "present when the driver's radiotap builder writes TSFT (api/radiotap.json); unknown when radiotap_rx is null",
      "enum": [
        "absent",
        "present",
        "unknown"
      ],
      "x-policy": "a verdict"
    },
    "tx_status": {
      "description": "present when the driver reports an injected frame's TX status (api/radiotap.json tx.status_reports); unknown when radiotap_rx is null",
      "enum": [
        "absent",
        "present",
        "unknown"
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

### ParamName

```json
{
  "pattern": "^[A-Za-z][A-Za-z0-9_]{0,63}$",
  "type": "string"
}
```

### ParamSet

```json
{
  "additionalProperties": false,
  "properties": {
    "name": {
      "type": "string"
    },
    "requested": {
      "description": "the text written (or, with nothing to write, the value asked for)",
      "type": "string"
    },
    "value": {
      "description": "the value read back from the module after the write, as params.read shows it; null when the read-back failed (a warning says why)",
      "type": [
        "string",
        "null"
      ]
    }
  },
  "required": [
    "name",
    "value",
    "requested"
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

### Passphrase

```json
{
  "description": "text with no control characters (the SDK's guard: 1 to 8192 characters, one control command's worth, any script); the bounds that bite are the daemon's, measured in bytes, which the op checks against the security: a WPA2 passphrase is 8 to 63 bytes of it, an SAE password 1 to 8192 bytes",
  "pattern": "^[^\\x00-\\x1f\\x7f]{1,8192}$",
  "type": "string"
}
```

### PowerSave

```json
{
  "additionalProperties": false,
  "properties": {
    "enabled": {
      "description": "the power save state cfg80211 keeps for the interface, read back after the request (GET_POWER_SAVE); null when the kernel reports none",
      "type": [
        "boolean",
        "null"
      ]
    },
    "ifname": {
      "type": "string"
    }
  },
  "required": [
    "ifname",
    "enabled"
  ],
  "type": "object"
}
```

### ReceiveFilter

```json
{
  "additionalProperties": false,
  "description": "whether the interface read takes frames with an FCS error (the gauges mon_fcsfail_if and mon_fcsfail_vif, read with each read of the counters), which changes what head and orphan count",
  "properties": {
    "changed": {
      "description": "a gauge differed between the two reads: the estimate is then null",
      "type": [
        "boolean",
        "null"
      ]
    },
    "mon_fcsfail_if": {
      "type": [
        "integer",
        "null"
      ]
    },
    "mon_fcsfail_vif": {
      "type": [
        "integer",
        "null"
      ]
    },
    "state": {
      "description": "fcsfail when mon_fcsfail_if is 1 at the end read, default when it is 0, null when the module reports no such gauge",
      "enum": [
        "default",
        "fcsfail",
        null
      ]
    }
  },
  "required": [
    "state",
    "changed",
    "mon_fcsfail_if",
    "mon_fcsfail_vif"
  ],
  "type": "object"
}
```

### RegAdapter

```json
{
  "additionalProperties": false,
  "properties": {
    "channels": {
      "items": {
        "$ref": "#/components/schemas/RegChannel"
      },
      "type": "array"
    },
    "phy": {
      "type": [
        "string",
        "null"
      ]
    },
    "plan": {
      "anyOf": [
        {
          "$ref": "#/components/schemas/RegPlan"
        },
        {
          "type": "null"
        }
      ],
      "description": "the driver's channel plan in force, from its ethtool -S rows reg_chplan and reg_country (the names x-regplan gives); null, with a warning that says why, when this SDK's manifest lacks those facts, no interface of the adapter answers ethtool -S, or the module has no such rows (it keeps the plan of its load-time parameters)"
    },
    "regdomain": {
      "anyOf": [
        {
          "$ref": "#/components/schemas/RegDomain"
        },
        {
          "type": "null"
        }
      ],
      "description": "the domain the wiphy holds of its own (the kernel keeps the custom domain a driver registers), null when it has none"
    },
    "self_managed": {
      "type": "boolean"
    },
    "wiphy": {
      "type": "integer"
    }
  },
  "required": [
    "wiphy",
    "phy",
    "regdomain",
    "self_managed",
    "channels",
    "plan"
  ],
  "type": "object"
}
```

### RegChannel

```json
{
  "additionalProperties": false,
  "properties": {
    "dfs_cac_ms": {
      "type": [
        "integer",
        "null"
      ]
    },
    "dfs_state": {
      "anyOf": [
        {
          "$ref": "#/components/schemas/DfsStateResult"
        },
        {
          "type": "null"
        }
      ]
    },
    "flags": {
      "description": "the channel's flags as the kernel has them: each NL80211_FREQUENCY_ATTR_* flag attribute the map types (disabled, no_ir, radar, the limit flags, ...), lowercase without the prefix, in uAPI order",
      "items": {
        "type": "string"
      },
      "type": "array"
    },
    "freq": {
      "type": "integer"
    },
    "max_tx_power_mbm": {
      "type": [
        "integer",
        "null"
      ]
    }
  },
  "required": [
    "freq",
    "flags",
    "max_tx_power_mbm",
    "dfs_state",
    "dfs_cac_ms"
  ],
  "type": "object"
}
```

### RegDomain

```json
{
  "additionalProperties": false,
  "properties": {
    "alpha2": {
      "description": "the country, 00 for the world domain, 99 for a domain a driver built, 98 for an intersection",
      "type": "string"
    },
    "dfs_region": {
      "$ref": "#/components/schemas/DfsRegionResult"
    },
    "rules": {
      "items": {
        "$ref": "#/components/schemas/RegRule"
      },
      "type": "array"
    }
  },
  "required": [
    "alpha2",
    "dfs_region",
    "rules"
  ],
  "type": "object"
}
```

### RegInitiator

```json
{
  "description": "nl80211's regulatory initiators: who asked for the regulatory change an event reports",
  "enum": [
    "core",
    "user",
    "driver",
    "country_ie"
  ],
  "x-uapi-enum": "nl80211_reg_initiator"
}
```

### RegInitiatorResult

```json
{
  "anyOf": [
    {
      "$ref": "#/components/schemas/RegInitiator"
    },
    {
      "pattern": "^unknown:[0-9]+$",
      "type": "string"
    }
  ],
  "description": "RegInitiator as a result reports it: a value the vendored uAPI names do not have reads unknown:<the kernel's number>, with a warning"
}
```

### RegPlan

```json
{
  "additionalProperties": false,
  "properties": {
    "chplan": {
      "description": "the driver's channel plan id in force",
      "type": "integer"
    },
    "country": {
      "description": "the country the plan was chosen by (a user's hint or the load-time country), null when it was chosen by plan id; unknown:<N> (N the raw row value) when the row spells no two-letter code",
      "type": [
        "string",
        "null"
      ]
    }
  },
  "required": [
    "chplan",
    "country"
  ],
  "type": "object"
}
```

### RegRule

```json
{
  "additionalProperties": false,
  "properties": {
    "cac_ms": {
      "type": [
        "integer",
        "null"
      ]
    },
    "end_khz": {
      "type": "integer"
    },
    "flags": {
      "description": "the rule's NL80211_RRF_* flags in lowercase without the prefix (no_ir, dfs, auto_bw, ...); a bit the vendored uAPI names do not name is bitN",
      "items": {
        "type": "string"
      },
      "type": "array"
    },
    "max_ant_gain_mbi": {
      "type": "integer"
    },
    "max_bw_khz": {
      "type": "integer"
    },
    "max_eirp_mbm": {
      "type": "integer"
    },
    "max_psd_dbm_mhz": {
      "description": "the rule's power spectral density limit in dBm/MHz (v6.12 sends it for a rule with the psd flag, v6.1 has none); null when the kernel sent none",
      "type": [
        "integer",
        "null"
      ]
    },
    "start_khz": {
      "type": "integer"
    }
  },
  "required": [
    "start_khz",
    "end_khz",
    "max_bw_khz",
    "max_ant_gain_mbi",
    "max_eirp_mbm",
    "max_psd_dbm_mhz",
    "cac_ms",
    "flags"
  ],
  "type": "object"
}
```

### RegType

```json
{
  "description": "nl80211's regulatory domain types: what kind of domain a regulatory change set",
  "enum": [
    "country",
    "world",
    "custom_world",
    "intersection"
  ],
  "x-uapi-enum": "nl80211_reg_type"
}
```

### RegTypeResult

```json
{
  "anyOf": [
    {
      "$ref": "#/components/schemas/RegType"
    },
    {
      "pattern": "^unknown:[0-9]+$",
      "type": "string"
    }
  ],
  "description": "RegType as a result reports it: a value the vendored uAPI names do not have reads unknown:<the kernel's number>, with a warning"
}
```

### Regulatory

```json
{
  "additionalProperties": false,
  "properties": {
    "adapters": {
      "items": {
        "$ref": "#/components/schemas/RegAdapter"
      },
      "type": "array"
    },
    "global": {
      "$ref": "#/components/schemas/RegDomain"
    }
  },
  "required": [
    "global",
    "adapters"
  ],
  "type": "object"
}
```

### RegulatorySet

```json
{
  "additionalProperties": false,
  "properties": {
    "adapters": {
      "items": {
        "$ref": "#/components/schemas/RegAdapter"
      },
      "type": "array"
    },
    "global": {
      "$ref": "#/components/schemas/RegDomain"
    },
    "in_force": {
      "description": "the global domain read back is the one asked for",
      "type": "boolean"
    },
    "requested": {
      "$ref": "#/components/schemas/Alpha2"
    }
  },
  "required": [
    "requested",
    "in_force",
    "global",
    "adapters"
  ],
  "type": "object"
}
```

### Rtap

```json
{
  "additionalProperties": false,
  "description": "The radiotap fields of api/radiotap.json, parsed. A field the header did not carry is null, never 0. band and modulation come from the CHANNEL flags; rate_kbps only for CCK and OFDM rates; mcs and vht with bw (MHz) and sgi null when the header does not say. freq and band are the channel the adapter was on when the USB transfer that carried the frame completed, not the one it is on when the frame is delivered: a capture that hops channels labels each frame with the channel it was received on (a hop inside one transfer, a few milliseconds, can still mislabel a frame: the chip names no channel), and the counter rx_mon_ch_changed (counters.read) counts the frames a hop came between. A vendor namespace in the header is no error: every other key reads as without it. quality is the driver's own block (the OUI and sub-namespace of api/radiotap.json rx.vendor, which the module writes where it was loaded with rtw_mon_phy_quality=1 and an interface takes monitor frames), null when the header has none: valid is the mask of the values that were measured and every value whose bit is clear is null; snr_db is per receive path and evm_db per spatial stream, in dB, in steps of 0.5; sig_evm_db is the error vector magnitude of the signal field of a legacy OFDM frame; cfo_short_khz and cfo_tail_khz are the carrier frequency offset the receiver estimated on paths A and B, from the short training field and from the end of the frame, in kHz, in steps of 312.5 / 128. vendor lists every other vendor namespace block, null when there is none: oui as aa:bb:cc, sub_namespace, length in bytes, raw the first 64 bytes of the block as hex and truncated true when the block is longer.",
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
    "quality": {
      "anyOf": [
        {
          "type": "null"
        },
        {
          "additionalProperties": false,
          "properties": {
            "cfo_short_khz": {
              "items": {
                "type": [
                  "number",
                  "null"
                ]
              },
              "minItems": 2,
              "type": "array"
            },
            "cfo_tail_khz": {
              "items": {
                "type": [
                  "number",
                  "null"
                ]
              },
              "minItems": 2,
              "type": "array"
            },
            "evm_db": {
              "items": {
                "type": [
                  "number",
                  "null"
                ]
              },
              "minItems": 4,
              "type": "array"
            },
            "sig_evm_db": {
              "type": [
                "number",
                "null"
              ]
            },
            "snr_db": {
              "items": {
                "type": [
                  "number",
                  "null"
                ]
              },
              "minItems": 4,
              "type": "array"
            },
            "valid": {
              "minimum": 0,
              "type": "integer"
            }
          },
          "required": [
            "valid",
            "snr_db",
            "evm_db",
            "sig_evm_db",
            "cfo_short_khz",
            "cfo_tail_khz"
          ],
          "type": "object"
        }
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
    "vendor": {
      "anyOf": [
        {
          "type": "null"
        },
        {
          "items": {
            "additionalProperties": false,
            "properties": {
              "length": {
                "minimum": 0,
                "type": "integer"
              },
              "oui": {
                "pattern": "^[0-9a-f]{2}(:[0-9a-f]{2}){2}$",
                "type": "string"
              },
              "raw": {
                "pattern": "^([0-9a-f]{2})*$",
                "type": "string"
              },
              "sub_namespace": {
                "maximum": 255,
                "minimum": 0,
                "type": "integer"
              },
              "truncated": {
                "type": "boolean"
              }
            },
            "required": [
              "oui",
              "sub_namespace",
              "length",
              "raw",
              "truncated"
            ],
            "type": "object"
          },
          "minItems": 1,
          "type": "array"
        }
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
    "rx_flags",
    "vendor",
    "quality"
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

### ScanResults

```json
{
  "additionalProperties": false,
  "properties": {
    "bsses": {
      "items": {
        "$ref": "#/components/schemas/Bss"
      },
      "type": "array"
    },
    "ifname": {
      "type": "string"
    },
    "max_age_ms": {
      "minimum": 0,
      "type": "integer"
    }
  },
  "required": [
    "ifname",
    "max_age_ms",
    "bsses"
  ],
  "type": "object"
}
```

### ScanRun

```json
{
  "additionalProperties": false,
  "properties": {
    "bsses": {
      "items": {
        "$ref": "#/components/schemas/Bss"
      },
      "type": "array"
    },
    "elapsed_ms": {
      "description": "Milliseconds from the moment TRIGGER_SCAN was sent to the scan's end event.",
      "minimum": 0,
      "type": "integer"
    },
    "ifname": {
      "type": "string"
    },
    "passive": {
      "description": "true when no SSID was probed for (a passive scan)",
      "type": "boolean"
    }
  },
  "required": [
    "ifname",
    "passive",
    "elapsed_ms",
    "bsses"
  ],
  "type": "object"
}
```

### SelfRx

```json
{
  "additionalProperties": false,
  "description": "Whether the radio heard the frames this call sent: frames received inside the window whose bytes are one of the frames sent (the FCS the hardware appends not counted).",
  "properties": {
    "count": {
      "description": "echoes heard inside the window",
      "minimum": 0,
      "type": "integer"
    },
    "first_ts_ns": {
      "anyOf": [
        {
          "type": "integer"
        },
        {
          "type": "null"
        }
      ],
      "description": "the kernel timestamp of the first echo heard, null when heard is false"
    },
    "heard": {
      "type": "boolean"
    }
  },
  "required": [
    "heard",
    "count",
    "first_ts_ns"
  ],
  "type": "object"
}
```

### StaSecurity

```json
{
  "description": "open: key_mgmt NONE; wpa2-psk: WPA-PSK, PMF optional; sae: SAE (WPA3-Personal), PMF required; wpa2-psk+sae: both (WPA3 transition), PMF optional",
  "enum": [
    "open",
    "wpa2-psk",
    "sae",
    "wpa2-psk+sae"
  ],
  "x-policy": "the security setups sta.connect builds a wpa_supplicant network for"
}
```

### StaStatus

```json
{
  "additionalProperties": false,
  "description": "A station as wpa_supplicant reports it (STATUS); null where the daemon reports nothing",
  "properties": {
    "bssid": {
      "type": [
        "string",
        "null"
      ]
    },
    "freq": {
      "description": "MHz",
      "type": [
        "integer",
        "null"
      ]
    },
    "group_cipher": {
      "type": [
        "string",
        "null"
      ]
    },
    "ifname": {
      "$ref": "#/components/schemas/Ifname"
    },
    "ip_address": {
      "type": [
        "string",
        "null"
      ]
    },
    "key_mgmt": {
      "description": "as the daemon names it: NONE, WPA2-PSK, SAE, ...",
      "type": [
        "string",
        "null"
      ]
    },
    "network_id": {
      "description": "the daemon's id of the network in use",
      "type": [
        "integer",
        "null"
      ]
    },
    "ours": {
      "description": "the network in use is one sta.connect added (its id_str is rtl8814au)",
      "type": "boolean"
    },
    "pairwise_cipher": {
      "type": [
        "string",
        "null"
      ]
    },
    "ssid": {
      "description": "the SSID's bytes as UTF-8 text",
      "type": [
        "string",
        "null"
      ]
    },
    "wpa_state": {
      "description": "wpa_supplicant's state word: DISCONNECTED, INTERFACE_DISABLED, INACTIVE, SCANNING, AUTHENTICATING, ASSOCIATING, ASSOCIATED, 4WAY_HANDSHAKE, GROUP_HANDSHAKE, COMPLETED (connected)",
      "pattern": "^[A-Z0-9_]+$",
      "type": "string"
    }
  },
  "required": [
    "ifname",
    "wpa_state",
    "bssid",
    "ssid",
    "freq",
    "network_id",
    "ours",
    "key_mgmt",
    "pairwise_cipher",
    "group_cipher",
    "ip_address"
  ],
  "type": "object"
}
```

### Station

```json
{
  "additionalProperties": false,
  "description": "one peer of the GET_STATION dump; every field but mac is null when the driver did not fill it (its STA_INFO attribute is absent), never 0",
  "properties": {
    "bss_param": {
      "anyOf": [
        {
          "type": "null"
        },
        {
          "additionalProperties": false,
          "description": "the AP's beacon parameters as a station's link uses them (NL80211_STA_INFO_BSS_PARAM): the DTIM period, the beacon interval in TU, and the CTS protection, short preamble and short slot time flags (false when the kernel put no flag); null when the driver left them out (an AP's clients, or a link whose DTIM period is not known yet)",
          "properties": {
            "beacon_interval_tu": {
              "type": [
                "integer",
                "null"
              ]
            },
            "cts_protection": {
              "type": "boolean"
            },
            "dtim_period": {
              "type": [
                "integer",
                "null"
              ]
            },
            "short_preamble": {
              "type": "boolean"
            },
            "short_slot_time": {
              "type": "boolean"
            }
          },
          "required": [
            "dtim_period",
            "beacon_interval_tu",
            "cts_protection",
            "short_preamble",
            "short_slot_time"
          ],
          "type": "object"
        }
      ]
    },
    "chain_signal_dbm": {
      "description": "dBm per receive chain, indexed by chain number; null for a chain the driver did not report (outside its chain mask)",
      "items": {
        "type": [
          "integer",
          "null"
        ]
      },
      "type": [
        "array",
        "null"
      ]
    },
    "connected_s": {
      "type": [
        "integer",
        "null"
      ]
    },
    "flags": {
      "additionalProperties": {
        "type": [
          "boolean",
          "null"
        ]
      },
      "description": "each nl80211_sta_flags flag (lowercase, without NL80211_STA_FLAG_) as the driver reports it: true or false when it is in the update's mask, null when the driver did not say",
      "type": [
        "object",
        "null"
      ]
    },
    "inactive_ms": {
      "type": [
        "integer",
        "null"
      ]
    },
    "mac": {
      "type": [
        "string",
        "null"
      ]
    },
    "rx_bitrate": {
      "anyOf": [
        {
          "type": "null"
        },
        {
          "additionalProperties": false,
          "description": "a TX or RX rate as nl80211_rate_info carries it: kbit/s (null when no bitrate came), the HT MCS or the VHT MCS and streams, the width (20 MHz when no width flag came) and the short guard interval (false also where the driver cannot see it: this driver's receive rate never has it, the chip's receive status names none)",
          "properties": {
            "kbps": {
              "type": [
                "integer",
                "null"
              ]
            },
            "mcs": {
              "type": [
                "integer",
                "null"
              ]
            },
            "short_gi": {
              "type": "boolean"
            },
            "vht_mcs": {
              "type": [
                "integer",
                "null"
              ]
            },
            "vht_nss": {
              "type": [
                "integer",
                "null"
              ]
            },
            "width_mhz": {
              "type": "integer"
            }
          },
          "required": [
            "kbps",
            "mcs",
            "vht_mcs",
            "vht_nss",
            "width_mhz",
            "short_gi"
          ],
          "type": "object"
        }
      ],
      "description": "the rate of the peer's last unicast data frame as received, not as accepted: taken from the frame's receive status before the driver checks the frame"
    },
    "rx_bytes": {
      "description": "bytes of the peer's data frames as received, not as accepted: counted as they arrived, 802.11 header included and before reordering, so a duplicate the reorder window drops counts twice",
      "type": [
        "integer",
        "null"
      ]
    },
    "rx_packets": {
      "type": [
        "integer",
        "null"
      ]
    },
    "signal_avg_dbm": {
      "type": [
        "integer",
        "null"
      ]
    },
    "signal_dbm": {
      "description": "dBm, as the driver measured the peer's frames; null where it reported none, as for an AP's client none of whose frames it measured yet (never a stand-in number)",
      "type": [
        "integer",
        "null"
      ]
    },
    "tx_bitrate": {
      "anyOf": [
        {
          "type": "null"
        },
        {
          "additionalProperties": false,
          "description": "a TX or RX rate as nl80211_rate_info carries it: kbit/s (null when no bitrate came), the HT MCS or the VHT MCS and streams, the width (20 MHz when no width flag came) and the short guard interval (false also where the driver cannot see it: this driver's receive rate never has it, the chip's receive status names none)",
          "properties": {
            "kbps": {
              "type": [
                "integer",
                "null"
              ]
            },
            "mcs": {
              "type": [
                "integer",
                "null"
              ]
            },
            "short_gi": {
              "type": "boolean"
            },
            "vht_mcs": {
              "type": [
                "integer",
                "null"
              ]
            },
            "vht_nss": {
              "type": [
                "integer",
                "null"
              ]
            },
            "width_mhz": {
              "type": "integer"
            }
          },
          "required": [
            "kbps",
            "mcs",
            "vht_mcs",
            "vht_nss",
            "width_mhz",
            "short_gi"
          ],
          "type": "object"
        }
      ]
    },
    "tx_bytes": {
      "type": [
        "integer",
        "null"
      ]
    },
    "tx_failed": {
      "type": [
        "integer",
        "null"
      ]
    },
    "tx_packets": {
      "type": [
        "integer",
        "null"
      ]
    },
    "tx_retries": {
      "type": [
        "integer",
        "null"
      ]
    }
  },
  "required": [
    "mac",
    "signal_dbm",
    "signal_avg_dbm",
    "chain_signal_dbm",
    "inactive_ms",
    "connected_s",
    "rx_bytes",
    "tx_bytes",
    "rx_packets",
    "tx_packets",
    "tx_retries",
    "tx_failed",
    "tx_bitrate",
    "rx_bitrate",
    "bss_param",
    "flags"
  ],
  "type": "object"
}
```

### StationLink

```json
{
  "additionalProperties": false,
  "properties": {
    "beacon_interval_tu": {
      "description": "the linked BSS's beacon interval in TU; null when not connected or not reported",
      "type": [
        "integer",
        "null"
      ]
    },
    "bssid": {
      "anyOf": [
        {
          "$ref": "#/components/schemas/Bssid"
        },
        {
          "type": "null"
        }
      ],
      "description": "the linked BSS; null when not connected"
    },
    "connected": {
      "description": "a GET_SCAN entry of this interface carries a status: the interface is authenticated with, associated with or joined to that BSS",
      "type": "boolean"
    },
    "freq_mhz": {
      "description": "the linked BSS's frequency; null when not connected",
      "type": [
        "integer",
        "null"
      ]
    },
    "ifname": {
      "type": "string"
    },
    "ssid": {
      "description": "the linked entry's SSID element as UTF-8 text, empty for a hidden SSID; null when not connected, when the entry has no SSID element or when it is not UTF-8",
      "type": [
        "string",
        "null"
      ]
    },
    "station": {
      "anyOf": [
        {
          "$ref": "#/components/schemas/Station"
        },
        {
          "type": "null"
        }
      ],
      "description": "the AP's station entry (GET_STATION of the BSSID); null when not connected or when the entry is gone by the second read"
    },
    "status": {
      "anyOf": [
        {
          "$ref": "#/components/schemas/BssStatusResult"
        },
        {
          "type": "null"
        }
      ],
      "description": "the linked entry's status; null when not connected"
    }
  },
  "required": [
    "ifname",
    "connected",
    "status",
    "bssid",
    "ssid",
    "freq_mhz",
    "beacon_interval_tu",
    "station"
  ],
  "type": "object"
}
```

### Stations

```json
{
  "additionalProperties": false,
  "properties": {
    "ifname": {
      "type": "string"
    },
    "stations": {
      "items": {
        "$ref": "#/components/schemas/Station"
      },
      "type": "array"
    }
  },
  "required": [
    "ifname",
    "stations"
  ],
  "type": "object"
}
```

### Telemetry

```json
{
  "additionalProperties": false,
  "properties": {
    "age": {
      "additionalProperties": false,
      "description": "how long ago the tick that filled these values ran: the stamp is CLOCK_BOOTTIME and /proc/uptime counts in the same clock; null when the stamp or the clock is unavailable",
      "properties": {
        "ms": {
          "minimum": 0,
          "type": "integer"
        },
        "stale": {
          "description": "more than three nominal periods ago: the tick stopped and these are the values it left behind; null when this module reports no nominal period",
          "type": [
            "boolean",
            "null"
          ]
        }
      },
      "required": [
        "ms",
        "stale"
      ],
      "type": [
        "object",
        "null"
      ]
    },
    "derived": {
      "additionalProperties": false,
      "description": "what the SDK computes from raw and period_ms with no other input; each part null when its rows are missing (an older module) rather than guessed",
      "properties": {
        "cca_per_s": {
          "additionalProperties": false,
          "description": "carrier-detection counts of the last tick period per second",
          "properties": {
            "cck": {
              "type": [
                "number",
                "null"
              ]
            },
            "ofdm": {
              "type": [
                "number",
                "null"
              ]
            }
          },
          "required": [
            "cck",
            "ofdm"
          ],
          "type": [
            "object",
            "null"
          ]
        },
        "cfo": {
          "additionalProperties": false,
          "description": "the offset phydm itself averaged over its reports, in signed kHz (the sign names the side of the carrier), with the crystal cap that average produced and whether it took hold",
          "properties": {
            "adjusted": {
              "type": [
                "boolean",
                "null"
              ]
            },
            "crystal_cap": {
              "type": [
                "integer",
                "null"
              ]
            },
            "khz": {
              "type": [
                "number",
                "null"
              ]
            }
          },
          "required": [
            "khz",
            "crystal_cap",
            "adjusted"
          ],
          "type": [
            "object",
            "null"
          ]
        },
        "clm": {
          "additionalProperties": false,
          "description": "channel load: the percentage of the report's period the channel was busy, and the same time two other ways",
          "properties": {
            "busy_ms": {
              "type": [
                "number",
                "null"
              ]
            },
            "busy_pct": {
              "type": [
                "number",
                "null"
              ]
            },
            "period_ms": {
              "type": [
                "number",
                "null"
              ]
            }
          },
          "required": [
            "busy_pct",
            "busy_ms",
            "period_ms"
          ],
          "type": [
            "object",
            "null"
          ]
        },
        "crc": {
          "additionalProperties": false,
          "description": "per PHY type (all: every PHY type together), the CRC32 verdicts of the last tick period",
          "properties": {
            "all": {
              "$ref": "#/components/schemas/CrcShare"
            },
            "cck": {
              "$ref": "#/components/schemas/CrcShare"
            },
            "ht": {
              "$ref": "#/components/schemas/CrcShare"
            },
            "ofdm": {
              "$ref": "#/components/schemas/CrcShare"
            },
            "vht": {
              "$ref": "#/components/schemas/CrcShare"
            }
          },
          "required": [
            "cck",
            "ofdm",
            "ht",
            "vht",
            "all"
          ],
          "type": [
            "object",
            "null"
          ]
        },
        "edcca_on": {
          "description": "the baseband's own energy-detect threshold flag as a verdict",
          "type": [
            "boolean",
            "null"
          ]
        },
        "fa_per_s": {
          "additionalProperties": false,
          "description": "false-alarm counts of the last tick period per second",
          "properties": {
            "cck": {
              "type": [
                "number",
                "null"
              ]
            },
            "ofdm": {
              "type": [
                "number",
                "null"
              ]
            }
          },
          "required": [
            "cck",
            "ofdm"
          ],
          "type": [
            "object",
            "null"
          ]
        },
        "nhm": {
          "additionalProperties": false,
          "description": "the noise histogram: the share above the floor, each bin on a percent scale (255 is 100 %), the period, and the receive gain it was measured at",
          "properties": {
            "bins_pct": {
              "items": {
                "type": [
                  "number",
                  "null"
                ]
              },
              "type": [
                "array",
                "null"
              ]
            },
            "igi": {
              "type": [
                "integer",
                "null"
              ]
            },
            "noise_pct": {
              "type": [
                "number",
                "null"
              ]
            },
            "period_ms": {
              "type": [
                "number",
                "null"
              ]
            }
          },
          "required": [
            "noise_pct",
            "bins_pct",
            "period_ms",
            "igi"
          ],
          "type": [
            "object",
            "null"
          ]
        }
      },
      "required": [
        "fa_per_s",
        "cca_per_s",
        "crc",
        "clm",
        "nhm",
        "cfo",
        "edcca_on"
      ],
      "type": "object"
    },
    "epoch": {
      "$ref": "#/components/schemas/Epoch"
    },
    "in_force": {
      "additionalProperties": false,
      "description": "the state these values were computed in",
      "properties": {
        "adaptivity_en_requested": {
          "description": "the rtw_adaptivity_en module parameter as /sys shows it: what adaptivity was asked for (2 lets the driver decide), one value for every adapter, not the mode resolved to; null when unreadable",
          "type": [
            "integer",
            "null"
          ]
        },
        "associated": {
          "description": "whether the interface carries a link, as the kernel's station dump answers it (NL80211_CMD_GET_STATION: for a station interface the one entry IS its AP); null when the interface is no station or the dump did not answer. The netdev carrier this driver puts up at open says nothing here: it is on before and without any association, and operstate follows it",
          "type": [
            "boolean",
            "null"
          ]
        },
        "freq_mhz": {
          "description": "the channel in force when cfg80211 reports one",
          "type": [
            "integer",
            "null"
          ]
        },
        "iftype": {
          "type": "string"
        },
        "phydm_hold_requested": {
          "description": "the rtw_phydm_hold module parameter as /sys shows it: the word none, or NAME=value items separated by commas (the grammar of include/rtw_phydm_hold.h); one value for every adapter; null when unreadable",
          "type": [
            "string",
            "null"
          ]
        },
        "up": {
          "type": [
            "boolean",
            "null"
          ]
        },
        "width": {
          "description": "as iface.info names it; null with no channel in force",
          "type": [
            "string",
            "null"
          ],
          "x-live": "the channel width iface.info reports"
        }
      },
      "required": [
        "iftype",
        "up",
        "associated",
        "freq_mhz",
        "width",
        "adaptivity_en_requested",
        "phydm_hold_requested"
      ],
      "type": "object"
    },
    "labeled": {
      "description": "false when the module's table is not this SDK's manifest: every manifest-named row is then in unsupported, raw is empty, with a warning",
      "type": "boolean"
    },
    "period_ms": {
      "additionalProperties": false,
      "description": "the window the per-second rates divide by: the tick's own period as the module reports it (phydm_period_ms); when previous names the immediately preceding tick and nothing broke the tick's run between them, the measured span between the two ticks instead",
      "properties": {
        "nominal": {
          "description": "the period the module says the tick runs on (a module with the row carries it from the record's setup, before the first tick and across every phydm re-init); null when it reports none, and a 0 read is none",
          "minimum": 1,
          "type": [
            "integer",
            "null"
          ]
        },
        "observed": {
          "description": "ms between the two ticks when the reads name consecutive ticks AND nothing else moves: no phydm re-init between them (since.reset) and the span within half a period of the nominal one (a tick that paused leaves a span its counts do not cover); else null: the rates then divide by the nominal period and the envelope warning says which of these it was",
          "type": [
            "integer",
            "null"
          ]
        },
        "used": {
          "minimum": 1,
          "type": [
            "integer",
            "null"
          ]
        }
      },
      "required": [
        "nominal",
        "observed",
        "used"
      ],
      "type": "object"
    },
    "raw": {
      "additionalProperties": {
        "type": [
          "integer",
          "null"
        ]
      },
      "description": "every telemetry counter of this SDK's manifest that the module answered, named as ethtool -S names it, value as the row documents it (a row the manifest marks signed is decoded from ethtool's u64 back to its sign; nothing else is converted); between a phydm re-init and the tick after it the value rows answer null: the record then holds the re-init's zeroes, not some tick's numbers (phydm_ticked 0 says so, phydm_inits counts them); with phydm_fa_fresh 0 the fa_*, cca_* and crc_* rows and the edcca_on flag answer null too: the tick ran, but the false-alarm statistics it gates - and the dbg-port read behind the EDCCA flag, which runs only inside them - did not refresh them",
      "type": "object"
    },
    "read_from": {
      "description": "the interface the counters were read from: the adapter's own when the given interface is a virtual one",
      "type": "string"
    },
    "since": {
      "additionalProperties": false,
      "description": "what changed between previous and this read; null when previous was not given",
      "properties": {
        "comparable": {
          "type": "boolean"
        },
        "lowered": {
          "description": "raw rows whose value went down between the reads; the per-tick gauges are replaced, not summed, so a drop names a new period, not a wrap",
          "items": {
            "type": "string"
          },
          "type": [
            "array",
            "null"
          ]
        },
        "ms_delta": {
          "description": "ms between the two ticks' stamps (CLOCK_BOOTTIME)",
          "type": [
            "integer",
            "null"
          ]
        },
        "reason": {
          "description": "why not comparable (an epoch change: the module reloaded or the interface was recreated)",
          "type": [
            "string",
            "null"
          ]
        },
        "reset": {
          "description": "phydm was re-initialized between the reads: phydm_inits went up (phydm starts with the hardware, on the first open and on every open, IPS leave or resume that runs after the chip was powered down, not on an open that leaves the chip powered), or the tick went backwards, which only a module without the inits row can show",
          "type": [
            "boolean",
            "null"
          ]
        },
        "tick_delta": {
          "description": "ticks between the two reads; negative means the record restarted",
          "type": [
            "integer",
            "null"
          ]
        },
        "ticks_between": {
          "description": "ticks seen by neither read (tick_delta - 1)",
          "type": [
            "integer",
            "null"
          ]
        }
      },
      "required": [
        "comparable"
      ],
      "type": [
        "object",
        "null"
      ]
    },
    "tick": {
      "description": "the tick these values were copied on (phydm_tick); null when the module answers no phydm_tick",
      "type": [
        "integer",
        "null"
      ]
    },
    "tick_ns": {
      "description": "that tick's stamp, ns on CLOCK_BOOTTIME (phydm_tick_ns); null when the module answers no stamp",
      "type": [
        "integer",
        "null"
      ]
    },
    "unavailable": {
      "additionalProperties": {
        "type": "string"
      },
      "description": "a field group whose value means nothing in this state, keyed by group, the reason: cfo (the carrier frequency offset is tracked only while a station interface is associated), values (no_tick_since_init: a phydm re-init zeroed the values and the tick has not filled them again), counts (fa_counter_disabled: the false-alarm ability is masked in the module, so the tick copied the record without refreshing the fa_*, cca_* and crc_* counts and the edcca_on flag, whose dbg-port read runs only inside the masked function: phydm_fa_fresh 0 says so and those rows answer null while the rest stays current), rates (the record answers no period to divide a tick's counts by)",
      "type": "object"
    },
    "unsupported": {
      "description": "telemetry rows this SDK's manifest names that this module did not answer (a module older than the rows, or built without them); the derived parts that need them are null",
      "items": {
        "type": "string"
      },
      "type": "array"
    }
  },
  "required": [
    "read_from",
    "labeled",
    "tick",
    "tick_ns",
    "age",
    "period_ms",
    "raw",
    "derived",
    "unsupported",
    "unavailable",
    "since",
    "in_force",
    "epoch"
  ],
  "type": "object"
}
```

### TxPower

```json
{
  "additionalProperties": false,
  "properties": {
    "channel_max_mbm": {
      "description": "the maximum TX power the kernel's regulatory rules allow on the channel the interface is on, mBm (reg.get shows every channel's max_tx_power_mbm); always present, null when the interface is on no channel or the kernel reports no maximum for it. It is read before the request is sent; a request above it is sent with a warning.",
      "type": [
        "integer",
        "null"
      ]
    },
    "ifname": {
      "type": "string"
    },
    "interfaces": {
      "description": "the interfaces the request applies to",
      "items": {
        "type": "string"
      },
      "type": "array"
    },
    "mbm": {
      "description": "the power asked for (null for automatic)",
      "type": [
        "integer",
        "null"
      ]
    },
    "mode": {
      "$ref": "#/components/schemas/TxPowerModeResult"
    },
    "scope": {
      "description": "adapter: the wiphy has no per-interface TX power (no NL80211_FEATURE_VIF_TXPOWER), so the request applies to every interface of the adapter",
      "enum": [
        "adapter",
        "interface"
      ]
    },
    "tx_power_mbm": {
      "description": "the power in force read back after the request (GET_INTERFACE); null when the driver reports none (the chip is not up, or no base power is known)",
      "type": [
        "integer",
        "null"
      ]
    }
  },
  "required": [
    "ifname",
    "mode",
    "mbm",
    "scope",
    "interfaces",
    "tx_power_mbm",
    "channel_max_mbm"
  ],
  "type": "object"
}
```

### TxPowerMode

```json
{
  "description": "nl80211's TX power settings (iw's auto, limit, fixed)",
  "enum": [
    "automatic",
    "limited",
    "fixed"
  ],
  "x-uapi-enum": "nl80211_tx_power_setting"
}
```

### TxPowerModeResult

```json
{
  "anyOf": [
    {
      "$ref": "#/components/schemas/TxPowerMode"
    },
    {
      "pattern": "^unknown:[0-9]+$",
      "type": "string"
    }
  ],
  "description": "TxPowerMode as a result reports it: a value the vendored uAPI names do not have reads unknown:<the kernel's number>, with a warning"
}
```

### WiphyParams

```json
{
  "additionalProperties": false,
  "properties": {
    "coverage_class": {
      "description": "the 802.11 coverage class; null when the kernel reports none",
      "type": [
        "integer",
        "null"
      ]
    },
    "frag_threshold": {
      "description": "bytes; null is off (or none reported: raw tells which)",
      "type": [
        "integer",
        "null"
      ]
    },
    "phy": {
      "type": [
        "string",
        "null"
      ]
    },
    "raw": {
      "additionalProperties": false,
      "description": "the values as nl80211 carries them (u8 retry limits and coverage class, u32 thresholds, 4294967295 = off); null when absent from the dump",
      "properties": {
        "coverage_class": {
          "type": [
            "integer",
            "null"
          ]
        },
        "frag_threshold": {
          "type": [
            "integer",
            "null"
          ]
        },
        "retry_long": {
          "type": [
            "integer",
            "null"
          ]
        },
        "retry_short": {
          "type": [
            "integer",
            "null"
          ]
        },
        "rts_threshold": {
          "type": [
            "integer",
            "null"
          ]
        }
      },
      "required": [
        "retry_short",
        "retry_long",
        "rts_threshold",
        "frag_threshold",
        "coverage_class"
      ],
      "type": "object"
    },
    "retry_long": {
      "description": "transmissions of a frame over the RTS threshold, in force; null when the kernel reports none",
      "type": [
        "integer",
        "null"
      ]
    },
    "retry_short": {
      "description": "transmissions of a frame at or under the RTS threshold, in force; null when the kernel reports none",
      "type": [
        "integer",
        "null"
      ]
    },
    "rts_threshold": {
      "description": "bytes; null is off (or none reported: raw tells which)",
      "type": [
        "integer",
        "null"
      ]
    },
    "standing": {
      "description": "reported: the kernel's read-back of the values the driver programs (from rtw_api 1.5), not a measurement of the air",
      "enum": [
        "reported"
      ]
    },
    "wiphy": {
      "type": "integer"
    }
  },
  "required": [
    "wiphy",
    "phy",
    "retry_short",
    "retry_long",
    "rts_threshold",
    "frag_threshold",
    "coverage_class",
    "raw",
    "standing"
  ],
  "type": "object"
}
```

### WiphyThreshold

```json
{
  "anyOf": [
    {
      "maximum": 4294967294,
      "minimum": 0,
      "type": "integer",
      "x-policy": "what the nl80211 u32 carries, (u32)-1 being off; the driver's own range is its answer"
    },
    {
      "const": "off"
    }
  ],
  "description": "bytes, or off (sent as (u32)-1)"
}
```
