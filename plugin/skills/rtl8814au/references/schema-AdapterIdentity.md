<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# AdapterIdentity

An adapter of this driver: its wiphy, its USB device (null when sysfs does not show it), the version of the firmware its chip runs as the driver reports it (ethtool's driver information, fw_version; null when it reports none: the chip runs none because the adapter is down or the driver keeps it powered off while idle, the module was built before it reported the firmware, or no interface of the adapter answers ethtool), and chip_cut, null in this version: the driver does not report the chip's cut

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "description": "An adapter of this driver: its wiphy, its USB device (null when sysfs does not show it), the version of the firmware its chip runs as the driver reports it (ethtool's driver information, fw_version; null when it reports none: the chip runs none because the adapter is down or the driver keeps it powered off while idle, the module was built before it reported the firmware, or no interface of the adapter answers ethtool), and chip_cut, null in this version: the driver does not report the chip's cut",
  "properties": {
    "chip_cut": {
      "type": "null"
    },
    "firmware": {
      "type": [
        "string",
        "null"
      ]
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
