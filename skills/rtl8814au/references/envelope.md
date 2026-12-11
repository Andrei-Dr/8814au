<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
# Envelope

The one JSON answer every op gives, success or error, and what each of its fields means.

Parent skill: rtl8814au

Every call returns one envelope; `ok` says which half you have.

```json
{"ok": true, "op": "iface.set_channel", "api": {"sdk": "...", "driver": "..."},
 "result": {}, "changed": true, "previous": {}, "warnings": []}
```

```json
{"ok": false, "op": "iface.set_channel", "api": {"sdk": "...", "driver": "..."},
 "error": {"code": "busy", "errno": 16, "errno_name": "EBUSY", "extack": null,
           "message": "...", "hint": "...", "retryable": false, "transport": {}}}
```

- `result`: the op's answer; its shape is the op's result schema (see the op's `op-*.md` and the `schema-*.md`
  it links).
- `changed` and `previous`: present on write ops. `previous` is the value the write replaced, so a caller can
  always set it back. See [idempotency.md](idempotency.md).
- `warnings`: a list of strings; an empty list means none.
- `api`: the SDK's and the loaded driver's API ids (see [discovery.md](discovery.md)).
- `error.code`: what to branch on; never branch on `message` or `hint`, which are for people and may change.
  Every code and what to do about it: [error-codes.md](error-codes.md).
- `error.extack`: the kernel's own error text when it sends one, else `null`.
- `error.retryable`: whether repeating the same call can succeed; it depends on the cause, so each error says
  it.
- A dry run adds `"dry_run": true` and `would_send`, the list of requests the call would have made.

The CLI prints the envelope as JSON on stdout; Python's `rtl8814au.call` returns it as a dict, and the object
API turns it into a `Reply` or an exception; an MCP tool call returns it as JSON text (`isError` when `ok` is
false).
