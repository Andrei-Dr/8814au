<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# StaSecurity

open: key_mgmt NONE; wpa2-psk: WPA-PSK, PMF optional; sae: SAE (WPA3-Personal), PMF required; wpa2-psk+sae: both (WPA3 transition), PMF optional

Parent skill: rtl8814au

```json
{
  "description": "open: key_mgmt NONE; wpa2-psk: WPA-PSK, PMF optional; sae: SAE (WPA3-Personal), PMF required; wpa2-psk+sae: both (WPA3 transition), PMF optional",
  "enum": [
    "open",
    "wpa2-psk",
    "sae",
    "wpa2-psk+sae"
  ],
  "x-policy": "the security setups sta.connect builds a wpa_supplicant network for"
}
```
