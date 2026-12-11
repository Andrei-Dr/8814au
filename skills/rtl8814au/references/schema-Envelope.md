<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# Envelope

what every call returns (call(), the CLI, a tool call): ok with the result, or an error; nothing else

Parent skill: rtl8814au

```json
{
  "anyOf": [
    {
      "$ref": "#/components/schemas/OkEnvelope"
    },
    {
      "$ref": "#/components/schemas/ErrorEnvelope"
    }
  ],
  "description": "what every call returns (call(), the CLI, a tool call): ok with the result, or an error; nothing else"
}
```
