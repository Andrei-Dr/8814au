<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->

# AGENTS.md: driving an RTL8814AU adapter from an LLM agent or a script

One API layer (the op catalog), three surfaces:

| Surface | Run |
|:-|:-|
| Python library | `import rtl8814au` |
| CLI | `python -m rtl8814au <op>` |
| MCP server | `python -m rtl8814au mcp`, local or over ssh |

This file is for an agent working with the full SDK (library and CLI) in or around this repository; its entry is
[skills/rtl8814au/SKILL.md](skills/rtl8814au/SKILL.md). An agent that controls the adapter from outside through
the MCP server's tools starts at the MCP entry, [skills/rtl8814au-mcp/SKILL.md](skills/rtl8814au-mcp/SKILL.md),
instead; both entries link the same shared references.

This repository holds a Linux driver (C, GPL-2.0; its module is `8814au` unless the build names it otherwise,
and the SDK reads the name from the build's manifest) and a Python client for it (package
`rtl8814au` in `python/`, MIT). The client is the supported way for a program to manage the adapter: it talks
nl80211, rtnetlink, ethtool, sysfs and AF_PACKET itself and returns JSON.

The contract an agent works by is the skill [skills/rtl8814au/SKILL.md](skills/rtl8814au/SKILL.md): a short
entry point, then one topic per reference, `skills/rtl8814au/references/<name>.md`, read when the topic comes
up. [The index](skills/rtl8814au/references/index.md) lists every reference both entries share, with one per
op (`op-<op>.md`) and per schema (`schema-<Name>.md`); the ones for the SDK alone (`install`, `cli`,
`object-api`, `llm-harness`, `mcp`) are named in SKILL.md only. The whole op reference on one page is [docs/API.md](docs/API.md). Both are
generated from the catalog `api/openrpc.json`.

## The rules in one screen

<!-- rules:begin -->
<!-- Generated from tools/api-manifest/entries.json (the rules as the SDK spells them) by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->

1. Discover first: `driver.identity`, `driver.doctor`, `ops.list`; take channels, widths, types, flags from the
   adapter (`adapter.capabilities`, `monitor.profile`), not docs.
2. Branch on `error.code`, never on text; the hint names the fix.
3. Writes are idempotent (`changed`, `previous`); dry-run first (`--dry-run`); off the adapter's Linux host every
   kernel-backed call, dry run included, answers `unavailable`; host-free: `python -m rtl8814au describe <op>`,
   `tools --format anthropic`, `manifest.get --part catalog`.
4. `disruptive`, `transmit`, `persistent` ops need `--allow CLASS`.
5. One controller per radio: if another program has it, only read.
6. `wrong_state`: run the op the hint names, retry. `unsupported`: the module cannot; stop.
7. Use the SDK, never shell out to `iw`, `ip`, `iwpriv`, `ethtool`, sysfs or `/proc/net/rtl8814au`.
8. Privilege: reads none (`monitor.sample`, `monitor.capture`: `CAP_NET_RAW`), transmits `CAP_NET_RAW`, writes
   `CAP_NET_ADMIN` (`params.set`: root); else `permission`, nothing sent.
<!-- rules:end -->

## Contributing

- **No driver C code in the SDK.** `python/` never includes, copies or compiles a driver header or source file,
  and never talks to the driver through a private interface (`/proc`, private ioctls, iwpriv). What the SDK
  knows about the driver comes from the generated files of `api/`. When the SDK needs the driver to say
  something new, that is a driver change first, through the driver's own build and test gates, then
  `tools/api-manifest/gen.py --write`, then the SDK.
- **The catalog is the contract.** A new op is an entry in `api/openrpc.json` with every `x-` field, an `@op`
  function with the same name and parameters, a conformance case, and regenerated docs
  (`tools/api-manifest/docs.py --write`). `make check` fails on any of them missing.
- **Regenerate, never hand-edit.** `api/*.json` facts, `include/rtw_api_id.h`, `docs/API.md`, the skill's
  `op-*.md`, `schema-*.md`, `index.md` and `manifest.json`, and the marked blocks of this file and of the
  skill's references are generated: `tools/api-manifest/gen.py --write`, then `tools/api-manifest/docs.py
  --write`. This file's rules block is SKILL.md's rules section: edit it there.
- **The skill's shape is checked.** SKILL.md stays within 2 KB; every reference is one topic of at most 200
  lines with its context header; SKILL.md names every hand-written reference; every link resolves; every op
  name is the catalog's (`make check`, rules C12 to C18).
- **Gates.** `make check` (the drift rules, standard-library Python only) and `make -C python check` (the
  SDK's tests in a venv; Python 3.11 or newer) must pass.
- **The core depends on the standard library and pyroute2 only.** Optional libraries (scapy, dpkt) live in
  `rtl8814au.ext` as adapters and are never imported by the core.
- **Public repository.** No real MAC addresses (fixtures use `02:00:00:xx:xx:xx`), SSIDs, IP addresses,
  hostnames or captured logs in code, fixtures, docs or commit messages. American English.
