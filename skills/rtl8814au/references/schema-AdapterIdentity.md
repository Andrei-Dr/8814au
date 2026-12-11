<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# AdapterIdentity

An adapter of this driver: its wiphy, its USB device (null when sysfs does not show it), and firmware and chip_cut, null in this version: the driver reports neither through drvinfo or the wiphy

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "description": "An adapter of this driver: its wiphy, its USB device (null when sysfs does not show it), and firmware and chip_cut, null in this version: the driver reports neither through drvinfo or the wiphy",
  "properties": {
    "chip_cut": {
      "type": "null"
    },
    "firmware": {
      "type": "null"
    },
    "phy": {
      "type": "string"
    },
    "usb": {
      "anyOf": [
        {
          "type": "null"
        },
        {
          "additionalProperties": false,
          "properties": {
            "bcd_device": {
              "type": "string"
            },
            "busnum": {
              "type": "integer"
            },
            "devnum": {
              "type": "integer"
            },
            "id_product": {
              "type": "string"
            },
            "id_vendor": {
              "type": "string"
            },
            "speed_mbps": {
              "type": "integer"
            }
          },
          "required": [
            "id_vendor",
            "id_product",
            "bcd_device",
            "speed_mbps",
            "busnum",
            "devnum"
          ],
          "type": "object"
        }
      ]
    },
    "wiphy": {
      "type": "integer"
    }
  },
  "required": [
    "phy",
    "wiphy",
    "usb",
    "firmware",
    "chip_cut"
  ],
  "type": "object"
}
```
