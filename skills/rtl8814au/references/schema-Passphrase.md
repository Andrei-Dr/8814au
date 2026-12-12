<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# Passphrase

text with no control characters (the SDK's guard: 1 to 8192 characters, one control command's worth, any script); the bounds that bite are the daemon's, measured in bytes, which the op checks against the security: a WPA2 passphrase is 8 to 63 bytes of it, an SAE password 1 to 8192 bytes

Parent skill: rtl8814au

```json
{
  "description": "text with no control characters (the SDK's guard: 1 to 8192 characters, one control command's worth, any script); the bounds that bite are the daemon's, measured in bytes, which the op checks against the security: a WPA2 passphrase is 8 to 63 bytes of it, an SAE password 1 to 8192 bytes",
  "pattern": "^[^\\x00-\\x1f\\x7f]{1,8192}$",
  "type": "string"
}
```
