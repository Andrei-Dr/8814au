<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
# Error codes

Every `error.code` the SDK returns, what it means, what to do about it, and whether a retry can succeed.

Parent skill: rtl8814au

Branch on `error.code`, never on text: messages and hints are for people and may change; codes do not. An op's
own list of codes is in its `op-*.md`. Whether repeating the same call can succeed depends on the cause, so each
error says it in `error.retryable`.

<!-- errors:begin -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->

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
<!-- errors:end -->

## The ones you meet first

- `permission`: the process lacks the capability the error names; run it with that capability
  ([privileges.md](privileges.md)).
- `not_our_driver`: the interface belongs to another driver, or is not a wireless interface.
- `wrong_state`: the interface is not in the state the op needs (for example `iface.set_channel` on a station
  interface); nothing was sent, and the hint names the op that fixes it (`iface.set_type`).
- `unsupported`: the loaded module does not offer what the op needs (the error names the requirement); nothing
  was sent. `ops.list` shows the same reason before you call.
- `unavailable`: this SDK build or this host cannot run the op (the host is not Linux, or the op is not built
  in this SDK); it says nothing about the driver, and nothing was sent.

## No op works on the side

An op does what its name says and never changes another state to make itself possible. When the interface is
not in the state an op needs (its `x-preconditions`, for example a monitor interface for `iface.set_channel`,
`iface.set_monitor_flags` and `monitor.sample`), the op is refused with `wrong_state`, nothing is sent, and the
hint names the op that fixes it (`iface.set_type`). Run that op yourself, then repeat the call. A parameter the
module reads only at load is refused the same way by `params.set` (`wrong_state`, the hint says how to set it
at load). `unsupported` is different: the loaded module lacks what the op needs (a requirement, `x-requires`,
does not hold); do not retry it unchanged. `unavailable` is different again: this SDK build or this host cannot
run the op; it says nothing about the driver. Nothing is sent in any of these cases.

A write that needs `allow` and does not have it is refused with `invalid_argument`, nothing sent; repeat it
with the class the message names ([safety.md](safety.md); for a `disruptive` op: CLI `--allow disruptive`,
Python `allow=["disruptive"]`, MCP `"allow": ["disruptive"]`).
