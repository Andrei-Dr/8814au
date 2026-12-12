<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
# Command line

`python -m rtl8814au`: running an op, its call options, the helper subcommands, output and exit codes.

Parent skill: rtl8814au

```
python -m rtl8814au <op> [--args JSON | --<param> VALUE ...] [--dry-run] [--timeout-ms N] [--no-strict] [--allow CLASS ...]
python -m rtl8814au ops [--available] [--safety CLASS] [--timeout-ms N]
python -m rtl8814au describe <op>
python -m rtl8814au tools --format anthropic|openai|mcp [--safety read]
python -m rtl8814au mcp [--profile core|full] [--timeout-ms N]
python -m rtl8814au prime
python -m rtl8814au skill --path | --install DIR
python -m rtl8814au --version
```

- An op's parameters go either as one JSON object (`--args '{"ifname": "wlan1"}'`) or as one flag each, the
  parameter's name with dashes (`--ifname wlan1 --center-freq1 2422`), never both in one call.
- A secret parameter (`x-secret` in the catalog, a passphrase) is never taken on the command line, where every
  process of the host can read it: `--<param>-env NAME` reads it from the environment variable NAME, beside either
  form. No answer, error or dry run shows its value (`"<redacted>"` stands for it).
- `--dry-run` checks everything and sends nothing ([idempotency.md](idempotency.md)); `--allow CLASS` lets a
  `disruptive`, `transmit` or `persistent` op run ([safety.md](safety.md)); `--timeout-ms N` is the deadline of
  the call (30000 ms by default; a long op needs a longer one); `--no-strict` lets writes run against a module of
  another API major (strict mode is on by default; [discovery.md](discovery.md)).
- `ops` lists every op with its safety class, privilege and availability (`--available`: only the ones
  available now; `--safety CLASS`: only that class). `describe <op>` prints the op's catalog entry. `tools`
  exports the ops as tool definitions ([llm-harness.md](llm-harness.md)). `mcp` serves them over the Model
  Context Protocol ([mcp.md](mcp.md)). `--version` prints `{"package", "rtw_api", "url"}`.
- `prime` prints the session prime, the one subcommand whose output is plain text: what `driver.identity`,
  `driver.doctor`, `ops.list`, `adapter.list`, `iface.list` and `iface.info` answer now, in one block of at most
  6000 bytes (1500 tokens at 4 UTF-8 bytes each) with no clock or process id in it, so the same machine prints the
  same bytes. It names the module, the SDK and catalog versions, this process's capabilities and the doctor's
  problems, the ops by safety class (and, per reason, the ones that may not run), the adapters, and up to 16
  interfaces with their link state and who controls each ([ownership.md](ownership.md)). A discovery call that
  answers an error is named in its place, and the exit code is still 0. Run it at the start of a session, for
  example from an agent host's session-start hook, and again after a context compaction.
- `skill --path` prints `{"path"}`, the directory of this skill as the install carries it. `skill --install DIR`
  copies it, for an agent host without MCP, into `DIR/rtl8814au`: exactly the files its `manifest.json` lists, and
  that manifest. It prints `{"installed", "files", "changed"}`; run again over an identical copy, it writes nothing
  (`changed` false) and leaves other files there alone. It never overwrites: a listed file that differs or is
  missing, a symbolic link where it would write, or a `DIR` that is not a directory refuses the whole install
  (exit 2, the message names the path) before anything is written.

Output is otherwise always JSON on stdout with sorted keys, with no prompts and no color: the envelope of the op
([envelope.md](envelope.md)). Exit codes: 0 the op succeeded, 1 the op returned an error envelope, 2 a usage
error (printed as an error envelope with code `invalid_argument`).

```sh
python -m rtl8814au driver.identity
python -m rtl8814au iface.info --ifname wlan1
python -m rtl8814au iface.set_channel --dry-run --ifname wlan1 --freq "$FREQ"
python -m rtl8814au link.set_state --allow disruptive --args '{"ifname": "wlan1", "up": false}'
```

The Python form of an op is `rtl8814au.call(op, args=None, *, dry_run=False, strict=True, timeout_ms=30000,
allow=())`; it returns the same envelope as a dict and never raises. The typed alternative is
[object-api.md](object-api.md).
