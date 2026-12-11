<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# Alpha2

An ISO 3166-1 alpha-2 country code in capitals, or 00 for the world domain.

Parent skill: rtl8814au

```json
{
  "description": "An ISO 3166-1 alpha-2 country code in capitals, or 00 for the world domain.",
  "pattern": "^([A-Z]{2}|00)$",
  "type": "string",
  "x-policy": "the SDK takes a country in capitals, the regulatory database's own form (the kernel's check also lets lowercase letters through)"
}
```
