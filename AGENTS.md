<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->

# AGENTS.md: driving an RTL8814AU adapter from an LLM agent or a script

This repository holds a Linux driver (module `8814au`, C, GPL-2.0) and a Python client for it (package
`rtl8814au` in `python/`, MIT). The client is the supported way for a program to manage the adapter: it talks
nl80211, rtnetlink, ethtool, sysfs and AF_PACKET itself and returns JSON. This file is the contract an agent
works by. The full reference of every op is [docs/API.md](docs/API.md), generated from the catalog
`api/openrpc.json`; the guides are in [docs/sdk/](docs/sdk/).

## The rules in one screen

1. **Discover first, then act.** Run `driver.identity`, `driver.doctor` and `ops.list` before anything else.
   `ops.list` says, for the module that is loaded and for this process, whether each op is available and, if
   not, why. Never decide from these docs alone what the adapter can do: the loaded module decides.
2. **Branch on `error.code`, never on text.** Every call returns one JSON envelope; `ok` says which half you
   have. Messages and hints are for people and may change; codes do not.
3. **Writes are idempotent; try them dry first.** Every write op reports `changed` and `previous`. Repeating a
   write that already holds returns `changed: false` and does nothing. `--dry-run` (Python `dry_run=True`)
   returns the request it would send and the capability verdict, and sends nothing.
4. **Mind the safety class.** `read` ops change nothing. `reversible` ops change state you can set back.
   `disruptive` ops take an interface down, change its type or delete it: connections and captures on it end.
   Nothing in v1 transmits or persists across a reboot.
5. **One controller per radio.** If another program (Kismet, airodump-ng, NetworkManager, wpa_supplicant,
   hostapd) controls the adapter, the SDK observes: read ops only. Write only when the SDK owns the radio.
6. **Never shell out.** Do not run or parse `iw`, `iwconfig`, `iwpriv` or `ethtool`, and do not read
   `/proc/net/rtl8814au`. The SDK covers what they did, with types; `/proc` and the private ioctls are debug
   surfaces that the default build does not even compile.
7. **Ask for the privilege the op names.** Reads need none; `monitor.sample` needs `CAP_NET_RAW`; writes need
   `CAP_NET_ADMIN`. `driver.doctor` says what this process has. See [docs/sdk/privileges.md](docs/sdk/privileges.md).

## Discovery

| Step | Op | What it tells you |
|:---|:---|:---|
| 1 | `driver.identity` | whether module `8814au` is loaded, its version, srcversion and `rtw_api` (the id of the manifest it was built from), and how that id matches the SDK's (`exact`, `same_major`, `other_major`, `absent`, `not_loaded`) |
| 2 | `driver.doctor` | this process's capabilities, the module, and for each op whether this process may run it |
| 3 | `ops.list` | every op with its safety class, privilege, and `available` or the reason it is not |
| 4 | `adapter.list`, `iface.list` | the adapters bound to this driver and their interfaces; interfaces of other drivers are refused with `not_our_driver` |
| 5 | `adapter.capabilities`, `iface.info` | what the loaded module offers cfg80211 for one adapter; the state of one interface |
| 6 | `monitor.profile` | before any capture: which monitor flags the driver honors, which are active, and which radiotap fields this build always, sometimes and never delivers |
| 7 | `manifest.get` | the manifest the SDK carries (parameters, counters, nl80211 facts, radiotap fields, the catalog) |

How the module's `rtw_api` id is used:
- equal to the SDK's: every op of the catalog applies as written;
- same MAJOR: each op checks the MINOR it needs (`x-since`);
- other MAJOR: reads work, writes are refused with `drift` (strict mode);
- absent (the stock driver, or a build of this fork from before the id existed): only ops whose requirements
  the live module proves are available, and counters and parameters come back without the manifest's labels,
  with a warning.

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
always set it back. `warnings` is a list of strings; an empty list means none.

## Error codes

Every code the SDK returns, what it means and what to do about it. An op's own list is in docs/API.md.
Whether repeating the same call can succeed depends on the cause, so each error says it in `error.retryable`.

<!-- errors:begin -->
<!-- errors:end -->

## Monitor flags: honored, accepted and ignored, refused

cfg80211 lets a program set six monitor flags on a monitor interface (`fcsfail`, `plcpfail`, `control`,
`otherbss`, `cook`, `active`) and does not ask the driver whether it reads them. A flag the driver does not
read is accepted and ignored: `iw` reports success and nothing changes. nl80211 also never reports the flags
back, so a program cannot see this happen. `monitor.profile` says, per flag:

- `honored`: the driver reads it (in v1, `fcsfail` on a build that has it);
- `accepted_ignored`: cfg80211 takes it and this driver does not read it (`control`, `otherbss`, `plcpfail`,
  `cook`);
- `refused`: the kernel rejects it (`active`, which needs a feature bit this driver does not set).

The case to know: **`fcsfail` on a module without fcsfail support** (the stock driver, or a build of this fork
from before fcsfail support was added). The kernel passes the flag down, the module ignores it, `iw` reports
success, and no frame with a bad FCS is ever delivered. The SDK does not let this happen silently:
`iface.set_monitor_flags` with `fcsfail` is refused with `unsupported` and nothing is sent, and `monitor.profile`
shows `fcsfail` as `accepted_ignored`. On a build with fcsfail support, `monitor.profile` reports in `active`
whether the interface and its monitor vif each asked for it (read back from the driver's own counters, since
nl80211 cannot), and `unknown` where the module cannot say. See [docs/sdk/monitor.md](docs/sdk/monitor.md).

## The capture engine: `c_extension` and `parser`

Frames are parsed by the SDK's own radiotap parser, written for exactly the fields this driver writes. It
exists twice: in pure Python (always there) and as an optional compiled helper (built for the CPython stable
ABI, used when its wheel or a compiler was available at install time). Results that touch captured frames say
which one served: `c_extension` is `present` or `absent`, and `parser` names the parser that ran.

When it matters to you:
- **Never for correctness.** Both parsers return the same fields for the same bytes; the SDK's own tests hold
  them to it on the driver's reference headers and a shared fuzz corpus. Do not branch on `parser` to decide
  how to read a frame.
- **For cost.** The compiled helper is the fast path for high frame rates on slow hosts. With `c_extension:
  absent` the SDK still works and parses every frame, at a higher CPU cost per frame. If a capture reports
  kernel drops, say which parser served when you report them.
- **In bug reports.** Include `c_extension` and `parser` with any report about captured data.

The fallback is always the SDK's pure-Python parser. Third-party libraries (scapy, dpkt) are never the
fallback and never sit inside the core. Adapters for them are planned as optional extras; until then, sample
with `payload: true` and hand them the raw bytes yourself.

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
- The driver allows one monitor vif per adapter: `iface.add_monitor` returns `busy` when one exists.

## Idempotency and dry runs

Every write op is idempotent: calling it again with the same arguments leaves the state as it is and returns
`changed: false`. Deleting an interface that is not there returns `changed: false`. A retry after `timeout` is
therefore safe: read the state back (or simply call again). `--dry-run` runs the same checks as a real call
(arguments against their schema, the op's requirements against the loaded module, the privilege) and returns the
request it would send; nothing reaches the kernel. Its envelope adds `"dry_run": true` and `would_send`, the list
of requests the call would have made.

## Operations

<!-- ops:begin -->
<!-- ops:end -->

## Using it from an LLM harness

The catalog exports as tool definitions, one per op, named `rtl8814au_<op with dots as underscores>`:

```sh
python -m rtl8814au tools --format anthropic --safety read   # read-only tools, the safe start
python -m rtl8814au tools --format openai
python -m rtl8814au tools --format mcp
```

Each tool's description carries the op's summary, safety class, privilege and idempotency; its input schema is
the op's parameters with `additionalProperties: false`. The tool result is the envelope above. Give an agent the
read-only set first; add write tools only for an adapter the agent owns (see "Who owns the radio").

## What the SDK does not do (v1)

- Associate, authenticate, run an access point, handle keys or EAPOL: that is wpa_supplicant's and hostapd's job.
- Scan, list stations, set TX power, set regulatory, set power save, write module parameters (planned).
- Transmit or inject frames, stream captures, write pcap files (planned).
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
