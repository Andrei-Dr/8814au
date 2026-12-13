---
name: rtl8814au-mcp
description: Control an RTL8814AU Wi-Fi adapter through the rtl8814au MCP tools: discover it, monitor mode, channel, TX power, counters, frames.
---

# rtl8814au over MCP

One API layer (the op catalog), three surfaces:

| Surface | Run |
|:-|:-|
| Python library | `import rtl8814au` |
| CLI | `python -m rtl8814au <op>` |
| MCP server | `python -m rtl8814au mcp`, local or over ssh: external control |

`rtl8814au_find` `{"q": "<intent>"}` ranks ops, `rtl8814au_describe` `{"op": "<op>"}` shows one,
`rtl8814au_do` `{"op": "<op>", "args": {...}}` runs one. Profiles: `core` (default: discovery ops + these),
`full` (+ a tool per op). Call options (`dry_run`, `allow` below, `"timeout_ms": <n>`) are arguments; for
`rtl8814au_do`, in `args`.

## Rules

1. Discover first: `driver.identity`, `driver.doctor`, `ops.list`; take channels, widths, types, flags from the
   adapter (`adapter.capabilities`, `monitor.profile`), not docs.
2. Branch on `error.code`, never on text; the hint names the fix.
3. Writes are idempotent (`changed`, `previous`); dry-run first (`"dry_run": true`).
4. `disruptive`, `transmit`, `persistent` ops need `"allow": ["CLASS"]`.
5. One controller per radio: if another program has it, only read.
6. `wrong_state`: run the op the hint names, retry. `unsupported`: the module cannot; stop. `unavailable`: this
   build or host cannot; nothing sent.
7. Use the tools, never shell out to `iw`, `ip`, `iwpriv`, `ethtool`, sysfs or `/proc/net/rtl8814au`.
8. Privilege on the radio host: reads none (`monitor.sample`: `CAP_NET_RAW`), writes `CAP_NET_ADMIN` (`params.set`:
   root); else `permission`, nothing sent.

## References

`rtl8814au://skill/references/<name>`:
- `index`: all; `op-<op>`, `schema-<Name>`
- `discovery`: first calls
- `envelope`: answer fields
- `error-codes`
- `safety`
- `idempotency`
- `ownership`
- `privileges`
- `operations`
- `monitor-flags`
- `capturing-frames`
- `capture-engine`
- `examples-first-calls`
- `examples-monitor`
- `examples-radio`
- `limits`: not in v1

`rtl8814au://skill/search?q=<intent>`: the resource form of `rtl8814au_find` — the same hits, for a client that
reads resources instead of calling tools.
