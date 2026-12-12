<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# Passphrase

printable ASCII (the SDK's limit: 1 to 128 characters); a WPA2 passphrase is 8 to 63, which the op checks against the security

Parent skill: rtl8814au

```json
{
  "description": "printable ASCII (the SDK's limit: 1 to 128 characters); a WPA2 passphrase is 8 to 63, which the op checks against the security",
  "pattern": "^[ -~]{1,128}$",
  "type": "string"
}
```
