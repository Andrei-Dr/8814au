---
name: rtl8814au
description: Drive an RTL8814AU Wi-Fi adapter on Linux with the rtl8814au Python SDK or CLI: discover it, monitor mode, channel, TX power, counters, frames.
---

# rtl8814au

One API layer (the op catalog), three surfaces:

| Surface | Run |
|:-|:-|
| Python library | `import rtl8814au` |
| CLI | `python -m rtl8814au <op>` |
| MCP server | `python -m rtl8814au mcp`, local or over ssh: external control |

An op call (CLI or `rtl8814au.call`) answers one JSON envelope.

## Rules

1. Discover first: `driver.identity`, `driver.doctor`, `ops.list`; take channels, widths, types, flags from the
   adapter (`adapter.capabilities`, `monitor.profile`), not docs.
2. Branch on `error.code`, never on text; the hint names the fix.
3. Writes are idempotent (`changed`, `previous`); dry-run first (`--dry-run`).
4. `disruptive`, `transmit`, `persistent` ops need `--allow CLASS`.
5. One controller per radio: if another program has it, only read.
6. `wrong_state`: run the op the hint names, retry. `unsupported`: the module cannot; stop. `unavailable`: this
   build or host cannot; nothing sent.
7. Use the SDK, never shell out to `iw`, `ip`, `iwpriv`, `ethtool`, sysfs or `/proc/net/rtl8814au`.
8. Privilege: reads none (`monitor.sample`: `CAP_NET_RAW`), writes `CAP_NET_ADMIN` (`params.set`: root); else
   `permission`, nothing sent.

## References

Read `references/<name>.md` when its topic comes up:
- `index`: shared; `op-<op>`, `schema-<Name>`
- `install`: venv, pip
- `discovery`: first calls, rtw_api
- `envelope`: answer fields
- `error-codes`: codes, what to do
- `safety`: classes, --allow
- `idempotency`: changed, dry runs
- `ownership`: one controller
- `privileges`: capabilities
- `operations`: every op
- `monitor-flags`: fcsfail
- `capturing-frames`: monitor.sample
- `capture-engine`: C or Python
- `cli`: command line
- `object-api`: Python objects
- `llm-harness`: tool export, dispatch
- `mcp`: MCP server, profiles
- `examples-first-calls`
- `examples-monitor`
- `examples-radio`
- `limits`: not in v1
