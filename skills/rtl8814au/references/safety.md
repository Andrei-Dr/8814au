<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
# Safety classes and allow

The five safety classes of an op, and the `allow` a disruptive, transmit or persistent op needs to run.

Parent skill: rtl8814au

Every op has one safety class (`x-safety` in the catalog; the table in [operations.md](operations.md) and
each `op-*.md` say it):

- `read`: changes nothing.
- `reversible`: changes state you can set back (the write's `previous` holds the old value).
- `disruptive`: takes an interface down, changes its type or its MAC address, or deletes it: connections and captures on it end.
- `persistent`: changes system-wide state that outlives the call and the process until it is changed again or
  the host reboots (`reg.set`, the regulatory domain of every adapter).
- `transmit`: changes what the radio puts on air: `scan.run` (an active scan sends probe requests, and any scan leaves the operating channel).

A `disruptive`, `transmit` or `persistent` op runs only when the caller says so, with the call option `allow`
naming the op's class:

- CLI: `--allow disruptive` (or `--allow persistent`, `--allow transmit`; the flag repeats);
- Python: `allow=["disruptive"]` (one class as text works too, `allow="disruptive"`);
- MCP: `"allow": ["disruptive"]` among the call's arguments; a tool's `allow` property has the op's one class
  as its only value.

Without it the SDK returns `invalid_argument` and sends nothing. A dry run needs no `allow`: it sends nothing
either way ([idempotency.md](idempotency.md)).

Op `iface.set_type`, args `{"ifname": "wlan1", "iftype": "monitor"}`: first as a dry run (CLI `--dry-run`,
Python `dry_run=True`, MCP `"dry_run": true`), then for real with allow `disruptive`.

CLI:

```sh
python -m rtl8814au iface.set_type --dry-run --args '{"ifname": "wlan1", "iftype": "monitor"}'
python -m rtl8814au iface.set_type --allow disruptive --args '{"ifname": "wlan1", "iftype": "monitor"}'
```

Give an agent the `read` tools first, and the write tools only for an adapter it owns
([ownership.md](ownership.md)).
