<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
# MCP server

`python -m rtl8814au mcp`: the Model Context Protocol server, its profiles, its tools and resources, over ssh.

Parent skill: rtl8814au

`python -m rtl8814au mcp [--profile core|full] [--timeout-ms N]` is a Model Context Protocol server on stdin and
stdout (JSON-RPC 2.0, one message per line, protocol version 2025-06-18), run on the host of the adapter.

## Profiles

- `core` (the default): the discovery ops (`driver.identity`, `driver.doctor`, `ops.list`, `iface.list`,
  `adapter.capabilities`) plus three tools that reach every op. `rtl8814au_find {q, limit}` ranks the ops for a
  task in words and answers each hit with its signature line and how to call it; `rtl8814au_describe {op}` gives
  one op's input schema and error codes, and with no `op` lists every op; `rtl8814au_do {op, args}` runs any op,
  with the call options inside `args` (`{"op": "iface.info", "args": {"ifname": "wlan0"}}`; `args` may also be
  that object as JSON text). This tool list is
  constant, byte for byte: a new op, the server's timeout and the host change nothing in it, so a client's
  prompt cache outlives releases that add ops.
- `full`: one tool per op, exactly `tools --format mcp` ([llm-harness.md](llm-harness.md)), then the same three
  tools.

## Calls

Every op call, an op's own tool or `rtl8814au_do`, goes through `export.dispatch`, so `allow`, `dry_run` and
`timeout_ms` work as on the command line ([cli.md](cli.md)) and the tool result is the envelope as JSON text
(`isError` when `ok` is false; [envelope.md](envelope.md)), the same bytes either way. A call without
`timeout_ms` takes the server's `--timeout-ms` (30000 by default), which the server's instructions state; no
tool text does.

## Resources

The MCP entry, not this skill: its `SKILL.md` (`skills/rtl8814au-mcp`: the rules in tool-call terms) as
`rtl8814au://skill`, and each reference both entries share as `rtl8814au://skill/references/<name>`, exactly the
files the entry's `manifest.json` lists, each with its version and date as `_meta`; never the SDK-only ones
(install, cli, object-api, llm-harness and this one). Then the op list, `rtl8814au://ops`. The server's
`instructions` are that `SKILL.md` (its frontmatter aside) and one line naming the profile and the default
`timeout_ms`.

## Over ssh

From another machine, run the same command over ssh, for example in a client's MCP configuration:

```json
{"mcpServers": {"rtl8814au": {"command": "ssh", "args": ["-T", "root@radio-host",
  "python3", "-m", "rtl8814au", "mcp"]}}}
```

The server answers one request at a time and ends when its stdin closes. Every profile reaches every op, the
guarded ones included: give it to an agent only for an adapter the agent owns ([ownership.md](ownership.md)).
