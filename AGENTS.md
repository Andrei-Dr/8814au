<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->

# AGENTS.md: driving an RTL8814AU adapter from an LLM agent or a script

This repository holds a Linux driver (C, GPL-2.0; its module is `8814au` unless the build names it otherwise,
and the SDK reads the name from the build's manifest) and a Python client for it (package
`rtl8814au` in `python/`, MIT). The client is the supported way for a program to manage the adapter: it talks
nl80211, rtnetlink, ethtool, sysfs and AF_PACKET itself and returns JSON. This file is the contract an agent
works by. The full reference of every op is [docs/API.md](docs/API.md), generated from the catalog
`api/openrpc.json`; the guides are in [docs/sdk/](docs/sdk/).

## The rules in one screen

1. **Discover first, then act.** Run `driver.identity`, `driver.doctor` and `ops.list` before anything else.
   `ops.list` says, for the module that is loaded and for this process, whether each op is available and, if
   not, why. Never decide from these docs alone what the adapter can do: the loaded module decides. Take every
   channel, width, interface type and monitor flag from the adapter itself (`adapter.capabilities`,
   `monitor.profile`): the catalog gives their shape only, and an op refuses a value this adapter does not offer
   before sending anything, with a hint that lists what it does offer.
2. **Branch on `error.code`, never on text.** Every call returns one JSON envelope; `ok` says which half you
   have. Messages and hints are for people and may change; codes do not.
3. **Writes are idempotent; try them dry first.** Every write op reports `changed` and `previous`. Repeating a
   write that already holds returns `changed: false` and does nothing. `--dry-run` (Python `dry_run=True`)
   returns the request it would send and the capability verdict, and sends nothing.
4. **Mind the safety class.** `read` ops change nothing. `reversible` ops change state you can set back.
   `disruptive` ops take an interface down, change its type or delete it: connections and captures on it end,
   so they run only when the caller says so with `--allow disruptive` (Python `allow=["disruptive"]`). Without
   it the SDK returns `invalid_argument` and sends nothing; a dry run needs no flag. `persistent` ops change
   system-wide state that outlives the call and the process until it is changed again or the host reboots
   (`reg.set`, the regulatory domain of every adapter), and `transmit` ops change what the radio puts on air:
   both run only with `--allow` the same way (no v1 op transmits). The op table says each op's class.
5. **One controller per radio.** If another program (Kismet, airodump-ng, NetworkManager, wpa_supplicant,
   hostapd) controls the adapter, the SDK observes: read ops only. Write only when the SDK owns the radio.
6. **Never shell out.** Do not run or parse `iw`, `iwconfig`, `iwpriv` or `ethtool`, and do not read
   `/proc/net/rtl8814au`. The SDK covers what they did, with types; `/proc` and the private ioctls are debug
   surfaces that the default build does not even compile.
7. **Ask for the privilege the op names.** Reads need none, except `monitor.sample` (`CAP_NET_RAW`); writes need `CAP_NET_ADMIN`, and `params.set` (a sysfs write) root. `driver.doctor` says what this process has. See [docs/sdk/privileges.md](docs/sdk/privileges.md).
8. **No op works on the side.** An op does what its name says and never changes another state to make itself
   possible. When the interface is not in the state an op needs (its `x-preconditions`, for example a monitor
   interface for `iface.set_channel`, `iface.set_monitor_flags` and `monitor.sample`), the op is refused with
   `wrong_state`, nothing is sent, and the hint names the op that fixes it (`iface.set_type`). Run that op
   yourself, then repeat the call. A parameter the module reads only at load is refused the same way by
   `params.set` (`wrong_state`, the hint says how to set it at load). `unsupported` is different: the loaded
   module lacks what the op needs (a requirement, `x-requires`, does not hold). `unavailable` is different again:
   this SDK build or this host cannot run the op (the host is not Linux, or the op is not built in this SDK); it
   says nothing about the driver. Nothing is sent in any of these cases.

## Discovery

| Step | Op | What it tells you |
|:---|:---|:---|
| 1 | `driver.identity` | whether this driver's module is loaded (under the name its build gives it, api/params.json `module`), its version, srcversion and `rtw_api` (the id of the manifest it was built from), and how that id matches the SDK's (`exact`, `same_major`, `other_major`, `absent`, `not_loaded`) |
| 2 | `driver.doctor` | this process's capabilities, the module, and for each op whether this process may run it |
| 3 | `ops.list` | every op with its safety class, privilege, and `available` or the reason it is not |
| 4 | `adapter.list`, `iface.list` | the adapters bound to this driver and their interfaces; interfaces of other drivers are refused with `not_our_driver` |
| 5 | `adapter.capabilities`, `iface.info` | what the loaded module offers cfg80211 for one adapter: interface types, ciphers, and per band the frequencies, the widths, the disabled frequencies and the flagged ones (`no_ir`, `radar`), which is where a channel comes from; the state of one interface |
| 6 | `monitor.profile` | before any capture: which monitor flags the driver honors, which are active, and which radiotap fields this build always, sometimes and never delivers |
| 7 | `manifest.get` | the manifest the SDK carries (parameters, counters, nl80211 facts, radiotap fields, the catalog) |

How the module's `rtw_api` id is used:
- equal to the SDK's: every op of the catalog applies as written;
- same MAJOR: each op checks the MINOR it needs (`x-since`);
- other MAJOR: reads work, writes are refused with `drift` (strict mode); `monitor.profile` reports every flag
  `unknown`, `radiotap_rx` and `radiotap_tx` null and `tx_status` and `tsft` `unknown`, and counters and
  parameters come back without the manifest's labels, with a warning;
- absent (the stock driver, or a build of this fork from before the id existed): only ops whose requirements
  the live module proves are available, `monitor.profile` reports its radiotap fields the same way (null and
  `unknown`, with a warning), and counters and parameters come back without the manifest's labels, with a
  warning.

## The envelope

```json
{"ok": true, "op": "iface.set_channel", "api": {"sdk": "...", "driver": "..."},
 "result": {}, "changed": true, "previous": {}, "warnings": []}
```

```json
{"ok": false, "op": "iface.set_channel", "api": {"sdk": "...", "driver": "..."},
 "error": {"code": "busy", "errno": 16, "errno_name": "EBUSY", "extack": null,
           "message": "...", "hint": "...", "retryable": false, "transport": {}}}
```

`changed` and `previous` are present on write ops. `previous` is the value the write replaced, so a caller can
always set it back. `warnings` is a list of strings; an empty list means none. `extack` is the kernel's own
error text when it sends one, else `null`.

## Error codes

Every code the SDK returns, what it means and what to do about it. An op's own list is in docs/API.md.
Whether repeating the same call can succeed depends on the cause, so each error says it in `error.retryable`.

<!-- errors:begin -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->

| Code | Meaning | What to do | Usually retryable |
|:---|:---|:---|:---|
| `not_found` | the interface, adapter or name does not exist | Run iface.list or adapter.list and use a name they return; names change when an adapter is replugged. | no |
| `not_our_driver` | the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet) | Use an interface of this driver (iface.list lists only those); the SDK does not manage other drivers' adapters. | no |
| `permission` | the process lacks the capability the error names | Run with the capability the error names (the op's x-privilege; driver.doctor shows what this process has). | no |
| `unsupported` | a requirement of the op (x-requires) does not hold for the loaded module: the driver cannot do this; nothing was sent | Do not retry unchanged. The message names the requirement that does not hold; ops.list and monitor.profile show what the loaded module offers. | no |
| `invalid_argument` | an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached) | Fix the argument the message, the hint or extack names (the op's parameter schemas are in docs/API.md). Do not retry unchanged. | no |
| `busy` | the kernel answered EBUSY, or the SDK saw beforehand that it would (one monitor vif more than the build takes per adapter: api/nl80211.json monitor_vif) | The adapter is in a state that refuses this (it has every monitor vif the build takes, or another program holds it); change that state (iface.del for a vif), then call again. | no |
| `no_device` | the device went away (ENODEV) | The adapter or interface went away (unplugged, module reloaded). Run adapter.list again before any other call. | no |
| `timeout` | the op did not finish within its timeout | Read the state back before retrying; writes are idempotent, so repeating the call is safe. | yes |
| `drift` | strict mode: the module's API MAJOR differs from the SDK's, writes refused | The module was built from another API major than this SDK. Use the SDK from the module's source tree; reads still work. | no |
| `kernel` | any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which | An errno the SDK does not classify; errno, errno_name and extack say which. Report it with the output of driver.identity. | no |
| `wrong_state` | a live state refuses the op: the interface's (the op's x-preconditions) or the loaded module's (a parameter it reads only at load); nothing was sent; the hint names the op, or the module reload, that fixes it | Nothing was sent. Do what this error's own hint names (the op of the x-preconditions' fixed_by, such as iface.set_type, or a module reload with the parameter), then repeat the call. | no |
| `unavailable` | this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent | Do not retry here. Off Linux, run on the adapter's Linux host; ops.list shows which ops this build runs. | no |
<!-- errors:end -->

## Monitor flags: honored, accepted and ignored, refused, unknown

cfg80211 lets a program set nl80211's monitor flags on a monitor interface (`MonitorFlag` in
[docs/API.md](docs/API.md)) and does not ask the driver whether it reads them. A flag the driver does not read
is accepted and ignored: `iw` reports success and nothing changes. nl80211 also never reports the flags back,
so a program cannot see this happen. Which flags a build reads is a fact of that build (its manifest's
`monitor_flags_read`, generated from the driver source), so `monitor.profile` says, per flag:

- `honored`: this build reads it;
- `accepted_ignored`: cfg80211 takes it and this build does not read it;
- `refused`: the kernel rejects it on this wiphy (`active` without the feature bit that allows it);
- `unknown`: the module does not report `rtw_api`, so the SDK cannot tell which build it is.

The case to know: **`fcsfail` on a module that does not read it.** The kernel passes the flag down, the module
ignores it, `iw` reports success, and no frame with a bad FCS is ever delivered. The SDK does not let this
happen silently. `iface.set_monitor_flags` with `fcsfail` is refused with `unsupported` and nothing is sent, in
two cases, and `monitor.profile` says which one holds:

- the module reports an `rtw_api` whose manifest says the driver does not read `fcsfail`: the flag is
  `accepted_ignored` (a request would be accepted and change nothing);
- the module reports no `rtw_api` (the stock driver, or a build of this fork from before the id existed): the
  flag is `unknown`, because nothing the kernel offers tells whether this build reads it.

Clearing the flags (`"flags": []`) is never refused. On a build that reads `fcsfail`, `monitor.profile` reports
in `active` whether the interface and its monitor vif each asked for it (read back from the driver's own
counters, since nl80211 cannot), and `unknown` where the module cannot say. See
[docs/sdk/monitor.md](docs/sdk/monitor.md).

## The capture engine: `capture_engine`, `c_extension` and `parser`

The SDK reads radiotap with one rule, written for exactly the headers this driver builds. The first 8 bytes of
a header name its layout; the rule runs once per layout and is remembered, so each frame costs a lookup and one
unpack, and a field is decoded only when read. An optional compiled helper (built for the CPython stable ABI, used
when its wheel or a compiler was available at install time) reads the capture ring, writes files, and applies the
offsets the rule computed; it has no radiotap rule of its own. `driver.identity` and `monitor.profile` carry
`capture_engine`, and the capture report of `monitor.sample` carries the same object as `capture.engine`:

- `c_extension`: `present`, `absent`, or `present-but-disabled` (installed, and turned off with
  `RTL8814AU_FORCE_PY=1`); `c_extension_version` is the helper's version, `null` without one;
- `parser`: `c` or `python`, the code that applied the radiotap rule's offsets;
- `harvest` and `writer`: `c` or `python`, the code that read the capture ring and the code that wrote output.

When it matters to you:
- **Never for correctness.** Both paths return the same fields for the same bytes; the SDK's own tests hold
  them to it on the driver's reference headers and a shared fuzz corpus. Do not branch on `parser` to decide
  how to read a frame.
- **For cost.** The compiled helper is the fast path for high frame rates on slow hosts. With `c_extension:
  absent` the SDK still works and reads every frame, at a higher CPU cost per frame. If a capture reports
  kernel drops, say which code served when you report them.
- **In bug reports.** Include the whole `capture_engine` object with any report about captured data.

The fallback is always the SDK's own Python code. Third-party libraries (scapy, dpkt) are never the fallback
and never sit inside the core. Adapters for them are planned as optional extras; until then, sample with
`payload: true` and hand them the raw bytes yourself, or capture to a file with another tool next to the SDK
(see "Next to other capture tools" in [docs/sdk/monitor.md](docs/sdk/monitor.md)).

## Capturing frames

One op reads frames in this release: `monitor.sample`, in the calling process (no tcpdump, tshark or Kismet
behind it). It needs `CAP_NET_RAW` and a monitor interface that is up (`wrong_state` otherwise, naming
`iface.set_type` or `link.set_state`), and returns a few frames in the result, to look at fields, bounded by
`max_frames` and `wait_ms`.

`monitor.capture` (frames written to a new pcap or pcapng file) is in the catalog as pending: this release has
no method or tool for it, and a call answers `unavailable` with nothing opened. Its catalog entry is the contract
it will keep. The SDK has no public API that streams frames to a program.

Every capture report says how the capture ended and whether its frame accounting is exact, including frames the
kernel dropped because the ring was full. Read `capture.kernel_dropped` before trusting a frame count.

Reading capture files with `tcpdump` or `tshark` on Debian 11 or Raspberry Pi OS 11 (libpcap 1.10.0): that libpcap
cannot compile a filter of the form `type T subtype NAME`. `tcpdump 'type mgt subtype beacon'` stops with
"unknown 802.11 type" and exit status 1 before it reads a frame; libpcap 1.10.1 fixed it. Write `subtype beacon`
(or `type mgt and subtype beacon`), and check a tool's exit status and stderr before trusting a count from it, or
the failed filter reads as zero frames. The SDK's own captures build their kernel filter themselves and never go
through libpcap.

## Who owns the radio

A phy takes one controller for its channel, type and flags. Two programs writing them race, and the loser's
capture silently covers the wrong channel.

- **Another tool owns it, the SDK observes.** Kismet, for this driver, makes no monitor vif: it switches the
  interface itself to monitor mode, sets its own flags (its `fcsfail` source option) and hops channels. Let it.
  Use `driver.identity`, `monitor.profile` (did its fcsfail request take effect), `counters.read` in a loop and
  `iface.info` (the channel it is on right now). Do not call write ops on that adapter.
- **The SDK owns it.** Stop the other tool's control first (Kismet: lock its source to one channel and turn
  hopping off; NetworkManager: mark the interface unmanaged), then use the write ops. Another program may still
  capture from the interface: capturing does not control the radio.
- How many monitor vifs an adapter takes is a fact of the build (`monitor_vif` in its manifest's
  api/nl80211.json, generated from the driver source): `iface.add_monitor` returns `busy`, nothing sent, for
  one more.

## Idempotency and dry runs

Every write op is idempotent: calling it again with the same arguments leaves the state as it is and returns
`changed: false`. Deleting an interface that is not there returns `changed: false`. An adapter's own interface
(its lowest wdev) and its monitor vif are not interchangeable: `iface.del` takes only the vif (the adapter's own
interface is refused with `invalid_argument`, nothing sent), and `iface.set_type` takes only the adapter's own
interface (on the vif it is `invalid_argument`, hint `iface.del`). A retry after `timeout` is
therefore safe: read the state back (or simply call again). `--dry-run` runs the same checks as a real call
(arguments against their schema, the op's requirements against the loaded module, the privilege) and returns the
request it would send; nothing reaches the kernel. Its envelope adds `"dry_run": true` and `would_send`, the list
of requests the call would have made.

## Operations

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
| `params.read` | `client().params.read` | read | none | yes | 1.0 | The module parameters of the loaded module as /sys/module/MODULE/parameters shows them, with type, perm, live, read_after_load, default and text from the manifest. |
| `monitor.profile` | `Monitor.profile` | read | none | yes | 1.0 | The capture profile of an interface: which monitor flags the driver honors, which are active, and which radiotap fields this build always, sometimes and never delivers on receive, and honors on injection. |
| `monitor.sample` | `Monitor.sample` | read | CAP_NET_RAW | yes | 1.0 | Read a bounded number of frames from a monitor interface and return each one's radiotap fields as parsed against the manifest, with the kernel's receive timestamp; the raw header and 802.11 bytes on request; a capture report says how the capture ended, what the kernel stored and dropped, and which engine ran. |
| `monitor.capture` | pending | read | CAP_NET_RAW | no | 1.0 | Capture frames from a monitor interface into a new pcap or pcapng file until a bound is reached (a duration, a frame count or a file size; at least one is required), and return what was written with the capture report. The frames go from the kernel's ring to the file unparsed; a pcapng file names the module that captured it (rtw_api, srcversion, capture profile) in its interface block. |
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
<!-- ops:end -->

## Worked examples

Each is a command line and what the op returns: the `result` of the envelope, or the error of a refusal. They
are the catalog's own examples, and each one is a run of the op through this SDK over the fake transport of its
tests (python/tests/catalog_examples.py): kernel answers replayed from one adapter's recordings, and the answers
not recorded yet modeled by the fake, which each example names (python/tests/owed.json). The frequencies,
widths, types and flags in them are that adapter's, and yours reports its own. The SDK's own check
(`make -C python check`) fails when an example differs from its run, and `make check` fails one whose
description is not the generator's. Interface names, indexes and MAC addresses (`02:00:00:...`, locally
administered) are the recording's, scrubbed, or the fake's where an example names the answer as modeled.

<!-- examples:begin -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->

**`driver.identity`**: the module, loaded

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
    "rtw_api": "1.0+8cc6b078b9a6",
    "srcversion": "0123456789ABCDEF0123456",
    "version": "v5.8.5.1_35583.20191029"
  }
}
```

**`ops.list`**: the read ops, for a process without privileges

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
    },
    {
      "available": true,
      "name": "reg.get",
      "privilege": "none",
      "reason": null,
      "safety": "read",
      "summary": "The regulatory domain in force, as iw reg get: the kernel's global domain (alpha2, DFS region, rules), and per adapter of this driver the domain the wiphy holds of its own (this driver registers a custom domain) and its channels as the kernel has them now (disabled, no_ir, radar, the limit flags, max TX power, DFS state), with the driver's channel plan in force (plan) when the module reports it."
    }
  ]
}
```

**`iface.info`**: a monitor interface

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, link_state (python/tests/owed.json). One adapter's answer: yours reports its own.

```sh
python -m rtl8814au iface.info --args '{"ifname": "wlan0"}'
```

Its `result`:

```json
{
  "center_freq1": 2437,
  "freq": 2437,
  "ifindex": 319,
  "ifname": "wlan0",
  "iftype": "monitor",
  "mac": "02:00:00:00:00:01",
  "tx_power_mbm": null,
  "up": true,
  "width": "20_noht",
  "wiphy": 207
}
```

**`counters.read`**: the counters of an interface

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: ethtool_values, files (python/tests/owed.json). One adapter's answer: yours reports its own.

```sh
python -m rtl8814au counters.read --args '{"ifname": "wlan0"}'
```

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
    "rtw_api": "1.0+8cc6b078b9a6",
    "srcversion": "0123456789ABCDEF0123456",
    "usb_devnum": 3
  },
  "labeled": true,
  "read_from": "wlan0"
}
```

**`monitor.profile`**: the module of this tree

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: ethtool_values, fcsfail_gauges, files (python/tests/owed.json). One adapter's answer: yours reports its own.

```sh
python -m rtl8814au monitor.profile --args '{"ifname": "wlan0"}'
```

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

**`monitor.profile`**: a module that reports no rtw_api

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
  "radiotap_rx": null,
  "radiotap_tx": null,
  "tsft": "unknown",
  "tx_status": "unknown"
}
```

**`iface.set_type`**: make a station interface a monitor (its link down first)

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, get_interface_channel, write_ack_set_interface (python/tests/owed.json). One adapter's answer: yours reports its own.

```sh
python -m rtl8814au iface.set_type --allow disruptive --args '{"ifname": "wlan0", "iftype": "monitor"}'
```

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

**`iface.set_channel`**: the widest width the adapter offers on a free channel

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, get_interface_channel, link_state, write_ack_set_channel (python/tests/owed.json). One adapter's answer: yours reports its own.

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

**`iface.set_channel`**: a frequency the adapter does not list

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, link_state (python/tests/owed.json). One adapter's answer: yours reports its own.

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

**`iface.set_channel`**: a width wider than the band offers

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, link_state (python/tests/owed.json). One adapter's answer: yours reports its own.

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

**`iface.set_channel`**: on a station interface

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, get_interface_channel (python/tests/owed.json). One adapter's answer: yours reports its own.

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

**`iface.set_channel`**: a monitor interface whose link is down

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, link_state (python/tests/owed.json). One adapter's answer: yours reports its own.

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

**`iface.set_monitor_flags`**: ask for frames with a bad FCS

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: ethtool_values, fcsfail_gauges, files, write_ack_set_interface (python/tests/owed.json). One adapter's answer: yours reports its own.

```sh
python -m rtl8814au iface.set_monitor_flags --args '{"flags": ["fcsfail"], "ifname": "wlan0"}'
```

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

**`iface.set_monitor_flags`**: clear the flags of a station interface

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, get_interface_channel (python/tests/owed.json). One adapter's answer: yours reports its own.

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

**`monitor.sample`**: on a station interface

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, get_interface_channel (python/tests/owed.json). One adapter's answer: yours reports its own.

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

**`monitor.sample`**: a monitor interface whose link is down

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, link_state (python/tests/owed.json). One adapter's answer: yours reports its own.

```sh
python -m rtl8814au monitor.sample --args '{"ifname": "wlan0"}'
```

Refused, nothing sent; the error envelope (abridged):

```json
{
  "error": {
    "code": "wrong_state",
    "hint": "bring it up first with link.set_state {\"ifname\": \"wlan0\", \"up\": true}, which is disruptive: allow=['disruptive'] (--allow disruptive)"
  },
  "ok": false,
  "op": "monitor.sample"
}
```

**`iface.del`**: delete the monitor vif

Generated by python/tests/catalog_examples.py from the recordings get_interface.json, get_wiphy_split.json (python/tests/fixtures/nl80211); modeled, not yet recorded: files, write_ack_del_interface (python/tests/owed.json). One adapter's answer: yours reports its own.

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

**`iface.del`**: it is already gone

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
<!-- examples:end -->

## The command line

```
python -m rtl8814au <op> [--args JSON | --<param> VALUE ...] [--dry-run] [--timeout-ms N] [--no-strict] [--allow CLASS ...]
python -m rtl8814au ops [--available] [--safety CLASS] [--timeout-ms N]
python -m rtl8814au describe <op>
python -m rtl8814au tools --format anthropic|openai|mcp [--safety read]
python -m rtl8814au mcp [--profile core|full] [--timeout-ms N]
python -m rtl8814au --version
```

Output is always JSON on stdout with sorted keys, with no prompts and no color. Exit codes: 0 the op succeeded,
1 the op returned an error envelope, 2 a usage error (printed as an error envelope with code
`invalid_argument`). `describe <op>` prints the op's catalog entry, and
`--version` prints `{"package", "rtw_api", "url"}`.
`--no-strict` lets writes run against a module of another API major (strict mode is on by default). The Python
form of an op is `rtl8814au.call(op, args=None, *, dry_run=False, strict=True, timeout_ms=30000, allow=())`.

## Python: the object API

A Python program can work with objects instead of envelopes. The package carries one typed method per op this
build implements, generated from the catalog by `tools/api-manifest/objgen.py` (rule C11 of `make check` keeps
the two equal). Every method runs `rtl8814au.call`, so its checks, refusals and dry runs are exactly the
command line's.

```python
import rtl8814au

for iface in rtl8814au.interfaces():           # iface.list, as Interface objects
    print(iface, iface.info()["iftype"])

wlan1 = rtl8814au.Interface("wlan1")
wlan1.link.set_state(False, allow="disruptive")  # a disruptive op runs only with allow
wlan1.set_type("monitor", allow="disruptive")
wlan1.link.set_state(True, allow="disruptive")
caps = rtl8814au.Adapter("phy0").capabilities()  # what this adapter offers now
free = [f for b in caps["bands"].values() for f in b["freqs"]
        if f not in b["disabled"] and str(f) not in b["flags"]]
freq = free[0]                                   # a frequency taken from the answer (20 MHz by default)
r = wlan1.set_channel(freq, dry_run=True)
print(r.would_send)                              # the request it would send; nothing was sent
r = wlan1.set_channel(freq)
print(r["freq"], r.changed, r.previous)
print(wlan1.counters.read()["counters"])
print(caps["iftypes"])
```

Which method runs which op follows one rule, with no exceptions:

- An op that takes `ifname` is a method of `Interface(ifname)`. A `monitor.*` op that takes `ifname` is a
  method of `Monitor(ifname)`, also reached as `Interface(ifname).monitor`. An op that takes `adapter` is a
  method of `Adapter(ref)`, where `ref` is a phy name or the name of one of the adapter's interfaces.
- An op of the object's own group is a method named by its verb (`iface.set_channel` is
  `Interface.set_channel`). An op of another group sits under its group's name (`counters.read` is
  `Interface.counters.read`, `link.set_state` is `Interface.link.set_state`, `iface.add_monitor` is
  `Adapter.iface.add_monitor`). A verb that is a Python keyword gets a trailing underscore (`iface.del` is
  `Interface.del_`).
- Every op is also on the client, under its group, with every parameter explicit:
  `rtl8814au.client().iface.set_channel("wlan1", freq)`. The ops that take no interface or adapter
  (`driver.identity`, `ops.list`, `params.read`, ...) are only there: `rtl8814au.client().driver.identity()`.
- The Python column of the op table above, and docs/API.md, name the method of every op. An op the table marks
  `pending` has no method yet (nor a tool): the catalog lists it ahead of this build's code.

Arguments: required parameters are positional, in catalog order; optional ones are keyword-only. An optional
parameter with a catalog default takes that default; one without a default that you leave out (or pass as
`None`) is left out of the request. Every method also takes `timeout_ms`, the deadline of that one call (the
client's when omitted: 30000 ms by default); a long op needs a longer one. A write op takes `dry_run=True`. A
`disruptive`, `transmit` or `persistent` op runs only with `allow` set to its class, for example
`allow="disruptive"` (a list of classes works too); a dry run needs none.

Results: a method returns a `Reply`, which is the envelope's `result` as a dict, with the rest of the envelope
as attributes: `changed`, `previous`, `warnings`, `api`, `dry_run`, `would_send`, and `envelope` itself.

Errors: an error envelope raises an exception. Each code of the error table has its own class, named by the code
in CamelCase (`wrong_state` raises `rtl8814au.WrongState`, `not_found` raises `rtl8814au.NotFound`), and every
class is a subclass of `rtl8814au.Rtl8814auError`. The exception carries the error's fields (`code`, `message`,
`errno`, `extack`, `hint`, `retryable`, `transport`) and the whole `envelope`. Branch on the class or on `code`,
as rule 2 says.

```python
try:
    rtl8814au.Interface("wlan1").set_channel(freq)
except rtl8814au.WrongState as e:  # wlan1 is not a monitor interface; nothing was sent
    print(e.hint)                  # names iface.set_type
```

A `rtl8814au.Client` sets the timeout (`timeout_ms`) and strict mode (`strict`) of every op it runs; objects
take it as `client=`, and its `call(op, args)` returns the envelope. Each method's docstring
(`help(rtl8814au.Interface.set_channel)`) holds the op's summary, parameters, safety class, preconditions, the
errors it can raise and the catalog's examples.

## Using it from an LLM harness

The catalog exports as tool definitions, one per op, named `rtl8814au_<op with dots as underscores>`:

```sh
python -m rtl8814au tools --format anthropic --safety read   # read-only tools, the safe start
python -m rtl8814au tools --format openai
python -m rtl8814au tools --format mcp
```

Each tool's description carries the op's summary, safety class, privilege and idempotency. Its input schema is
the op's parameters plus the call options, with `additionalProperties: false`: `timeout_ms` on every tool,
`dry_run` on write tools, and `allow` (with the op's one safety class as its only value) on disruptive, transmit
and persistent tools. Only ops this SDK build implements are exported. The `mcp` format starts each description
with the op's signature line (the catalog's `x-signature`, at most 12 words), states no default in `timeout_ms`
(the MCP server's instructions do), and adds each tool's MCP annotations from its safety class: `readOnlyHint`
for a read, `destructiveHint` for the classes that need `allow`, `idempotentHint` as the catalog says, and
`openWorldHint` for a transmit op.

The harness loop: export the tools, hand them to the model, and run each tool call the model makes with
`rtl8814au.export.dispatch(tool_name, tool_input, rtl8814au.default_caller())`. It looks the tool up in the catalog, takes the call
options out of the input, and returns the envelope above as the tool result. Give an agent the read-only set
first; add write tools only for an adapter the agent owns (see "Who owns the radio").

The package's tests run an agent that knows only this file and these tools, in all three formats, against
recorded kernel answers: it discovers, dry runs each write first, recovers from `wrong_state` with the op the
hint names, passes `allow` after the refusal that asks for it, and stops at `unsupported`
(python/tests/test_llm_smoke.py).

### The MCP server

`python -m rtl8814au mcp [--profile core|full]` is a Model Context Protocol server on stdin and stdout (JSON-RPC
2.0, one message per line, protocol version 2025-06-18), run on the host of the adapter. Its tools, by profile:

- `core` (the default): the discovery ops (`driver.identity`, `driver.doctor`, `ops.list`, `iface.list`,
  `adapter.capabilities`) plus three tools that reach every op. `rtl8814au_find {q, limit}` ranks the ops for a
  task in words and answers each hit with its signature line and how to call it; `rtl8814au_describe {op}` gives
  one op's input schema and error codes, and with no `op` lists every op; `rtl8814au_do {op, args}` runs any op,
  with the call options inside `args` (`{"op": "iface.info", "args": {"ifname": "wlan0"}}`). This tool list is
  constant, byte for byte: a new op, the server's timeout and the host change nothing in it, so a client's
  prompt cache outlives releases that add ops.
- `full`: one tool per op, exactly `tools --format mcp`, then the same three tools.

Every op call, an op's own tool or `rtl8814au_do`, goes through `export.dispatch`, so `allow`, `dry_run` and
`timeout_ms` work as above and the tool result is the envelope as JSON text (`isError` when `ok` is false), the
same bytes either way. A call without `timeout_ms` takes the server's `--timeout-ms` (30000 by default), which
the server's instructions state; no tool text does. Its resources are this file (`rtl8814au://docs/AGENTS`), the
guides in docs/sdk (`rtl8814au://docs/<name>`) and the op list (`rtl8814au://ops`). From another machine, run the
same command over ssh, for example in a client's MCP configuration:

```json
{"mcpServers": {"rtl8814au": {"command": "ssh", "args": ["-T", "root@radio-host",
  "python3", "-m", "rtl8814au", "mcp"]}}}
```

The server answers one request at a time and ends when its stdin closes. Every profile reaches every op, the
guarded ones included: give it to an agent only for an adapter the agent owns (see "Who owns the radio").

## What the SDK does not do (v1)

- Associate, authenticate, run an access point, handle keys or EAPOL: that is wpa_supplicant's and hostapd's job.
- Scan, list stations or set power save (planned).
- Transmit or inject frames (planned).
- Load or unload the module, or write modprobe configuration.
- Serve HTTP, or support adapters of other drivers (`not_our_driver`).

## Contributing

- **No driver C code in the SDK.** `python/` never includes, copies or compiles a driver header or source file,
  and never talks to the driver through a private interface (`/proc`, private ioctls, iwpriv). What the SDK
  knows about the driver comes from the generated files of `api/`. When the SDK needs the driver to say
  something new, that is a driver change first, through the driver's own build and test gates, then
  `tools/api-manifest/gen.py --write`, then the SDK.
- **The catalog is the contract.** A new op is an entry in `api/openrpc.json` with every `x-` field, an `@op`
  function with the same name and parameters, a conformance case, and regenerated docs
  (`tools/api-manifest/docs.py --write`). `make check` fails on any of them missing.
- **Regenerate, never hand-edit.** `api/*.json` facts, `include/rtw_api_id.h`, `docs/API.md` and the marked
  blocks of this file are generated: `tools/api-manifest/gen.py --write`, then `tools/api-manifest/docs.py
  --write`.
- **Gates.** `make check` (the drift rules, standard-library Python only) and `make -C python check` (the
  SDK's tests in a venv; Python 3.11 or newer) must pass.
- **The core depends on the standard library and pyroute2 only.** Optional libraries (scapy, dpkt) live in
  `rtl8814au.ext` as adapters and are never imported by the core.
- **Public repository.** No real MAC addresses (fixtures use `02:00:00:xx:xx:xx`), SSIDs, IP addresses,
  hostnames or captured logs in code, fixtures, docs or commit messages. American English.
