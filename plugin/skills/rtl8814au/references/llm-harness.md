<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
# LLM harness

Exporting the ops as tool definitions, dispatching a model's tool calls, and the MCP server.

Parent skill: rtl8814au

The catalog exports as tool definitions, one per op, named `rtl8814au_<op with dots as underscores>`
(`iface.set_channel` is `rtl8814au_iface_set_channel`):

```sh
python -m rtl8814au tools --format anthropic --safety read   # read-only tools, the safe start
python -m rtl8814au tools --format openai
python -m rtl8814au tools --format mcp
```

Each tool's description carries the op's summary, safety class, privilege and idempotency. Its input schema is
the op's parameters plus the call options, with `additionalProperties: false`: `timeout_ms` on every tool,
`dry_run` on write tools, and `allow` (with the op's one safety class as its only value) on disruptive, transmit
and persistent tools ([safety.md](safety.md)). Only ops this SDK build implements are exported. The `mcp` format
starts each description with the op's signature line (the catalog's `x-signature`, at most 12 words), states no
default in `timeout_ms` (the MCP server's instructions do), and adds each tool's MCP annotations from its safety
class: `readOnlyHint` for a read, `destructiveHint` for the classes that need `allow`, `idempotentHint` as the
catalog says, and `openWorldHint` for a transmit op.

## The harness loop

Export the tools, hand them to the model, and run each tool call the model makes with
`rtl8814au.export.dispatch(tool_name, tool_input, rtl8814au.default_caller())`. It looks the tool up in the
catalog, takes the call options out of the input, and returns the envelope ([envelope.md](envelope.md)) as the
tool result. Give an agent the read-only set first; add write tools only for an adapter the agent owns
([ownership.md](ownership.md)).

What a well-behaved agent does with them: it discovers first ([discovery.md](discovery.md)), dry runs each write
before running it, recovers from `wrong_state` by running the op the hint names, passes `allow` after the
refusal that asks for it, and stops at `unsupported` ([error-codes.md](error-codes.md)). The package's tests run
such an agent in all three formats against recorded kernel answers, knowing only this skill and the tools
(python/tests/test_llm_smoke.py).

## MCP server

`python -m rtl8814au mcp` serves these tools, and its own entry (`skills/rtl8814au-mcp`) with the references
both entries share as resources, over the Model Context Protocol on the host of the adapter: [mcp.md](mcp.md).
