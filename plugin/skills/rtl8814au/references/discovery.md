<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
# Discovery

The first calls of a session, what each tells you, and how the module's `rtw_api` id decides what applies.

Parent skill: rtl8814au

Never decide from these docs alone what the adapter can do: the loaded module decides. Run these first, in
this order, and take every channel, width, interface type and monitor flag from the answers. The catalog gives
their shape only, and an op refuses a value this adapter does not offer before sending anything, with a hint
that lists what it does offer.

| Step | Op | What it tells you |
|:---|:---|:---|
| 1 | `driver.identity` | whether this driver's module is loaded (under the name its build gives it, api/params.json `module`), its version, srcversion and `rtw_api` (the id of the manifest it was built from), and how that id matches the SDK's (`exact`, `same_major`, `other_major`, `absent`, `not_loaded`) |
| 2 | `driver.doctor` | this process's capabilities, the module, and for each op whether this process may run it |
| 3 | `ops.list` | every op with its safety class, privilege, and `available` or the reason it is not |
| 4 | `adapter.list`, `iface.list` | the adapters bound to this driver and their interfaces; interfaces of other drivers are refused with `not_our_driver` |
| 5 | `adapter.capabilities`, `iface.info` | what the loaded module offers cfg80211 for one adapter: interface types, ciphers, and per band the frequencies, the widths, the disabled frequencies and the flagged ones (`no_ir`, `radar`), which is where a channel comes from; the state of one interface |
| 6 | `monitor.profile` | before any capture: which monitor flags the driver honors, which are active, and which radiotap fields this build always, sometimes and never delivers |
| 7 | `manifest.get` | the manifest the SDK carries (parameters, counters, nl80211 facts, radiotap fields, the catalog) |

`ops.list` says, for the module that is loaded and for this process, whether each op is available and, if not,
why. Each op's own reference is `op-<op>.md` (or the file of its namespace, `op-<namespace>.md`); `index.md`
lists them.

## How the module's `rtw_api` id is used

- equal to the SDK's: every op of the catalog applies as written;
- same MAJOR: each op checks the MINOR it needs (`x-since`);
- other MAJOR: reads work, writes are refused with `drift` (strict mode); `monitor.profile` reports every flag
  `unknown`, `radiotap_rx` and `radiotap_tx` null and `tx_status` and `tsft` `unknown`, and counters and
  parameters come back without the manifest's labels, with a warning;
- absent (the stock driver, or a build of this fork from before the id existed): only ops whose requirements
  the live module proves are available, `monitor.profile` reports its radiotap fields the same way (null and
  `unknown`, with a warning), and counters and parameters come back without the manifest's labels, with a
  warning.

Strict mode is on by default. Turning it off (CLI `--no-strict`, Python `strict=False`; MCP has no such option,
so its calls stay strict) lets writes run against a module of another API major.

Worked first calls: [examples-first-calls.md](examples-first-calls.md).
