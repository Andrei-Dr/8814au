<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
# Idempotency and dry runs

Why repeating a write is safe, what `changed` and `previous` say, and what a dry run checks and returns.

Parent skill: rtl8814au

Every write op is idempotent: calling it again with the same arguments leaves the state as it is and returns
`changed: false`. Deleting an interface that is not there returns `changed: false`. Every write reports
`previous`, the value it replaced, so a caller can always set it back. A retry after `timeout` is therefore
safe: read the state back (or simply call again).

An adapter's own interface (its lowest wdev) and its monitor vif are not interchangeable: `iface.del` takes only
the vif (the adapter's own interface is refused with `invalid_argument`, nothing sent), and `iface.set_type`
takes only the adapter's own interface (on the vif it is `invalid_argument`, hint `iface.del`).
`iface.set_power_save` too: on the vif it is `invalid_argument`, the hint names the adapter's own interface.

## Dry runs

A dry run (CLI `--dry-run`, Python `dry_run=True`, MCP `"dry_run": true`) runs the same checks as a real call
(arguments against their schema and the values this adapter takes now, the op's requirements against the loaded
module, the privilege) and returns the request it would send; nothing reaches the kernel. That privilege check
is a probe of this process's Linux capabilities, read at call time: off the adapter's Linux host a dry run of a
kernel-backed op answers `unavailable` at it (an argument that fails its schema is refused before the probe),
exactly as the real call would; only `describe`, `tools` and `manifest.get` work without that host. On that host,
without the op's capability the same probe answers `permission` before the dry-run envelope is produced: a dry
run needs the same capability (or root) as the real call ([privileges.md](privileges.md)). Its envelope adds
`"dry_run": true` and `would_send`, the list of requests the call would have made. A dry run needs no `allow`
([safety.md](safety.md)).

Op `iface.set_channel`, args `{"ifname": "wlan1", "freq": FREQ}` (`FREQ`: a frequency the adapter offers), as
a dry run.

CLI:

```sh
python -m rtl8814au iface.set_channel --dry-run --ifname wlan1 --freq "$FREQ"
```

Python:

```python
import rtl8814au

r = rtl8814au.Interface("wlan1").set_channel(freq, dry_run=True)
print(r.would_send)    # the request it would send; nothing was sent
```

Dry-run every write first, then run it for real; run the same write twice and the second answer says
`changed: false`.
