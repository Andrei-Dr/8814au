<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
# Operations

Every op of the catalog in one table: its Python method, safety class, privilege, idempotency and summary.

Parent skill: rtl8814au

Each op's parameters, result, errors and examples are in its own reference, `op-<op>.md` (or its namespace's,
`op-<namespace>.md`); [index.md](index.md) lists them. An op marked `pending` is in the catalog ahead of this
build's code: no method, no tool, and a call answers `unavailable`.

The examples (`op-<op>-examples.md`, or the op's own reference): each is the op, its args and the `allow` its
class needs, if any (then the same call as a CLI line), and what the op returns: the `result` of the envelope, or the
error of a refusal. They are the catalog's own examples, and each one is a
run of the op through this SDK over the fake transport of its tests (python/tests/catalog_examples.py): kernel
answers replayed from one adapter's recordings, and the answers not recorded yet modeled by the fake, which each
example names (python/tests/owed.json). The frequencies, widths, types and flags in them are that adapter's, and
yours reports its own. The SDK's own check (`make -C python check`) fails when an example differs from its run,
and `make check` fails one whose description is not the generator's. Interface names, indexes and MAC addresses
(`02:00:00:...`, locally administered) are the recording's, scrubbed, or the fake's where an example names the
answer as modeled.

<!-- ops:begin -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->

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
| `station.list` | `Interface.station.list` | read | none | yes | 1.0 | The stations an interface knows (the GET_STATION dump): a station's AP, an AP's clients; per peer signal, rates, packet and byte counts, retries, inactive and connected time and flags, each null when the driver did not report it. |
| `scan.results` | `Interface.scan.results` | read | none | yes | 1.0 | The BSSes an interface's wiphy has seen (the GET_SCAN dump; nothing is scanned): frequency, signal, beacon fields, status, SSID, the information elements raw and as elements with their declared lengths, and whether each entry is fresh. |
| `params.read` | `client().params.read` | read | none | yes | 1.0 | The module parameters of the loaded module as /sys/module/MODULE/parameters shows them, with type, perm, live, read_after_load, default and text from the manifest. |
| `monitor.profile` | `Monitor.profile` | read | none | yes | 1.0 | The capture profile of an interface: which monitor flags the driver honors, which are active, and which radiotap fields this build always, sometimes and never delivers on receive, and honors on injection. |
| `monitor.sample` | `Monitor.sample` | read | CAP_NET_RAW | yes | 1.0 | Read a bounded number of frames from a monitor interface and return each one's radiotap fields as parsed against the manifest, with the kernel's receive timestamp; the raw header and 802.11 bytes on request; a capture report says how the capture ended, what the kernel stored and dropped, and which engine ran. |
| `monitor.inject` | `Monitor.inject` | transmit | CAP_NET_RAW | no | 1.0 | Send frames out of a monitor interface: every one behind a radiotap header carrying the transmit vector this driver honors (a legacy rate, an HT MCS or a VHT vector, no-ACK, a retry count), a plan of frames sent once or count times, paced or flat out, from a list of frames or a capture file; the answer counts what the kernel accepted. |
| `monitor.capture` | `Monitor.capture` | read | CAP_NET_RAW | no | 1.0 | Capture frames from a monitor interface into a new pcap or pcapng file until a bound is reached (a duration, a frame count or a file size; at least one is required), and return what was written with the capture report. The frames go from the kernel's ring to the file unparsed; a pcapng file names the module that captured it (rtw_api, srcversion, capture profile) in its interface block. |
| `monitor.exchange` | `Monitor.exchange` | transmit | CAP_NET_RAW | no | 1.0 | Send frames out of a monitor interface and collect what answers them: the capture of the same interface is open before the send, and every frame the match rule takes within the window after the last send comes back with its kernel receive time and its delta from the send, with whether the radio heard its own frames come back. |
| `link.set_state` | `Interface.link.set_state` | disruptive | CAP_NET_ADMIN | yes | 1.0 | Bring an interface up or down (rtnetlink, as ip link set up/down). |
| `iface.set_type` | `Interface.set_type` | disruptive | CAP_NET_ADMIN | yes | 1.0 | Change an interface's type (station, monitor, ap, adhoc), as iw dev IF set type. A type change to monitor starts with no monitor flags. |
| `iface.set_monitor_flags` | `Interface.set_monitor_flags` | reversible | CAP_NET_ADMIN | yes | 1.0 | Set the monitor flags of a monitor interface, as iw dev IF set monitor FLAGS: the flags given replace the old ones ([] clears them). v1 offers fcsfail only, the one flag this driver reads; it is refused (nothing sent) on a module that does not read it, and so is any request on the monitor vif of such a module (its driver would apply it to the adapter's interface). On a module that reads no flag, [] is already in force: nothing is sent (the driver would re-open the interface for it). |
| `iface.set_channel` | `Interface.set_channel` | reversible | CAP_NET_ADMIN | yes | 1.0 | Tune a monitor interface: frequency in MHz, width in MHz and, where the frequency alone does not say it, the center frequency; the frequencies and widths this adapter offers now are in adapter.capabilities, and any other is refused before sending with invalid_argument (a channel the regulatory domain disables too, as the kernel would answer EINVAL). The result is the channel read back from the driver. |
| `iface.add_monitor` | `Adapter.iface.add_monitor` | reversible | CAP_NET_ADMIN | yes | 1.0 | Add a monitor vif on an adapter, as iw dev IF interface add NAME type monitor [flags]. One more vif than the driver takes per adapter (api/nl80211.json monitor_vif) is busy: refused before sending on a module this manifest describes, by the kernel on any other. |
| `iface.del` | `Interface.del_` | disruptive | CAP_NET_ADMIN | yes | 1.0 | Delete a virtual interface (a monitor vif), as iw dev IF del. Deleting one that is not there reports changed false. |
| `iface.set_txpower` | `Interface.set_txpower` | reversible | CAP_NET_ADMIN | yes | 1.0 | Set the TX power, as iw dev IF set txpower auto \| limit MBM \| fixed MBM, in nl80211's words: automatic = the power the calibration, the power-by-rate table and the driver's default offset give each rate; limited = the same, no rate above mbm; fixed = every rate at mbm. The power is per transmit path, in mBm (1/100 dBm). This driver keeps one power per adapter (scope adapter): every interface of the adapter changes. The result reads back the power in force (tx_power_mbm, as iface.info shows it), never echoes the request. |
| `reg.get` | `Adapter.reg.get` | read | none | yes | 1.0 | The regulatory domain in force, as iw reg get: the kernel's global domain (alpha2, DFS region, rules), and per adapter of this driver the domain the wiphy holds of its own (this driver registers a custom domain) and its channels as the kernel has them now (disabled, no_ir, radar, the limit flags, max TX power, DFS state), with the driver's channel plan in force (plan) when the module reports it. |
| `reg.set` | `client().reg.set` | persistent | CAP_NET_ADMIN | yes | 1.0 | Tell the kernel the country to use, as iw reg set ALPHA2 (00 = world): a user regulatory hint, system-wide, for every wireless adapter of the machine. The kernel applies a hint asynchronously and may drop it (a code its regulatory database lacks, a hint that comes while an earlier one is not yet applied); the op sends it, waits for the global domain to change and for each adapter that reports its channel plan to take the country, then reads the domain back with the adapters' channels. The result says what the kernel has in force, not what was asked. |
| `params.set` | `client().params.set` | reversible | root | yes | 1.0 | Write a module parameter the driver reads after load (params.read shows it as live: true) through /sys/module/MODULE/parameters, and read it back. A parameter read only at load, or read-only, is refused with nothing written (wrong_state: the module is loaded); its hint says how to set it at load. In force until the module is reloaded. |
| `iface.set_power_save` | `Interface.set_power_save` | reversible | CAP_NET_ADMIN | yes | 1.0 | Turn power save on or off, as iw dev IF set power_save on \| off: the state cfg80211 keeps for the interface (GET_POWER_SAVE reads it back), which this driver applies while the interface is a station linked to an AP. |
| `iface.set_mac` | `Interface.set_mac` | disruptive | CAP_NET_ADMIN | yes | 1.0 | Set an interface's MAC address, as ip link set IF address MAC: the driver takes it only while the interface is down, and the address is read back from GET_INTERFACE. |
| `scan.run` | `Interface.scan.run` | transmit | CAP_NET_ADMIN | yes | 1.0 | Scan for BSSes, as iw dev IF scan: an active scan probes for the SSIDs given (by default any), a passive one listens; the op waits for the scan to end within the call's timeout and answers the scan results, each entry marked fresh when it was seen since the trigger. |
<!-- ops:end -->
