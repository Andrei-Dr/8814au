---
name: rtl8814au
description: Drive an RTL8814AU Wi-Fi adapter on Linux with the rtl8814au Python SDK or its CLI. Use to discover it, set monitor mode, channel or TX power, read counters, sample frames.
---

# rtl8814au

One API (the op catalog), three surfaces:

| Surface | Run |
|:-|:-|
| Python library | `import rtl8814au` |
| CLI | `python -m rtl8814au <op>` |
| MCP | `python -m rtl8814au mcp`, local or over ssh: external control |

The CLI (or `rtl8814au.call`) runs one op of the driver's catalog and prints one JSON envelope.

## Rules

1. Discover first: `driver.identity`, `driver.doctor`, `ops.list`. Take channels, widths, types and flags from
   the adapter (`adapter.capabilities`, `monitor.profile`), never from docs.
2. Branch on `error.code`, never on text; the hint names the fix.
3. Writes are idempotent (`changed`, `previous`); dry-run first (`--dry-run`).
4. `disruptive`, `transmit`, `persistent` ops need `--allow CLASS`.
5. One controller per radio: another program controls it, you only read.
6. `wrong_state`: run the op the hint names, then repeat. `unsupported`: the module cannot; stop.
   `unavailable`: this SDK build or host cannot; nothing was sent.
7. Never shell out to `iw`, `iwpriv`, `ethtool` or read `/proc/net/rtl8814au`.
8. Reads need no privilege (`monitor.sample`: `CAP_NET_RAW`), writes `CAP_NET_ADMIN`.

## References

A reference is `references/<name>.md`; read it when its topic comes up.
- `index`: all; `op-<op>`, `schema-<Name>`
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
- `limits`: not in v1
