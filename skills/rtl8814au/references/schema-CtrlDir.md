<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# CtrlDir

An absolute directory of a daemon's control sockets (its ctrl_interface), printable ASCII without spaces; the socket path stays inside the 104 bytes a unix socket address holds

Parent skill: rtl8814au

```json
{
  "description": "An absolute directory of a daemon's control sockets (its ctrl_interface), printable ASCII without spaces; the socket path stays inside the 104 bytes a unix socket address holds",
  "pattern": "^/[!-~]{0,80}$",
  "type": "string"
}
```
