---
name: rtl8814au-mcp
description: Control an RTL8814AU Wi-Fi adapter with the rtl8814au MCP tools: discover it, set monitor mode, channel or TX power, read counters, sample frames.
---

# rtl8814au over MCP

One API (the op catalog), three surfaces:

| Surface | Run |
|:-|:-|
| Python library | `import rtl8814au` |
| CLI | `python -m rtl8814au <op>` |
| MCP (you) | `python -m rtl8814au mcp`, local or over ssh |

Each `rtl8814au_*` tool runs one op and answers its JSON envelope.

## Rules

1. Discover first: `driver.identity`, `driver.doctor`, `ops.list`. Take channels, widths, types and flags
   from the adapter (`adapter.capabilities`, `monitor.profile`), never from docs.
2. `rtl8814au_find` `{"q": "<intent>"}` ranks ops; `rtl8814au_describe` `{"op": "<op>"}` gives its args and
   errors; `rtl8814au_do` `{"op": "<op>", "args": {...}}` runs any op. Profiles: `core` (default: discovery
   ops + these), `full` (+ a tool per op).
3. Call options are arguments (for `rtl8814au_do`, inside `args`): `"dry_run": true`, `"timeout_ms": <n>`,
   `"allow": ["<class>"]`, which `disruptive`, `transmit`, `persistent` ops need.
4. Branch on `error.code`, never on text; the hint names the fix.
5. Writes are idempotent (`changed`, `previous`); dry-run first.
6. One controller per radio: another program controls it, you only read.
7. `wrong_state`: run the op the hint names, then repeat. `unsupported`: the module cannot; stop.
   `unavailable`: this SDK build or host cannot; nothing was sent.

## References

`rtl8814au://skill/references/<name>`, when its topic comes up:
- `index`: all; `op-<op>`, `schema-<Name>`
- `discovery`: first calls, rtw_api
- `envelope`: answer fields
- `error-codes`: codes, what to do
- `safety`: classes, allow
- `idempotency`: changed, dry runs
- `ownership`: one controller
- `privileges`: capabilities
- `operations`: every op
- `monitor-flags`: fcsfail
- `capturing-frames`: monitor.sample
- `capture-engine`: C or Python
- `examples-first-calls`
- `examples-monitor`
- `limits`: not in v1
