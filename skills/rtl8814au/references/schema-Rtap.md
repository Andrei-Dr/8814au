<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# Rtap

The radiotap fields of api/radiotap.json, parsed. A field the header did not carry is null, never 0. band and modulation come from the CHANNEL flags; rate_kbps only for CCK and OFDM rates; mcs and vht with bw (MHz) and sgi null when the header does not say. freq and band are the channel the adapter was on when the USB transfer that carried the frame completed, not the one it is on when the frame is delivered: a capture that hops channels labels each frame with the channel it was received on (a hop inside one transfer, a few milliseconds, can still mislabel a frame: the chip names no channel), and the counter rx_mon_ch_changed (counters.read) counts the frames a hop came between. A vendor namespace in the header is no error: every other key reads as without it. quality is the driver's own block (the OUI and sub-namespace of api/radiotap.json rx.vendor, which the module writes where it was loaded with rtw_mon_phy_quality=1 and an interface takes monitor frames), null when the header has none: valid is the mask of the values that were measured and every value whose bit is clear is null; snr_db is per receive path and evm_db per spatial stream, in dB, in steps of 0.5; sig_evm_db is the error vector magnitude of the signal field of a legacy OFDM frame; cfo_short_khz and cfo_tail_khz are the carrier frequency offset the receiver estimated on paths A and B, from the short training field and from the end of the frame, in kHz, in steps of 312.5 / 128. vendor lists every other vendor namespace block, null when there is none: oui as aa:bb:cc, sub_namespace, length in bytes, raw the first 64 bytes of the block as hex and truncated true when the block is longer.

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "description": "The radiotap fields of api/radiotap.json, parsed. A field the header did not carry is null, never 0. band and modulation come from the CHANNEL flags; rate_kbps only for CCK and OFDM rates; mcs and vht with bw (MHz) and sgi null when the header does not say. freq and band are the channel the adapter was on when the USB transfer that carried the frame completed, not the one it is on when the frame is delivered: a capture that hops channels labels each frame with the channel it was received on (a hop inside one transfer, a few milliseconds, can still mislabel a frame: the chip names no channel), and the counter rx_mon_ch_changed (counters.read) counts the frames a hop came between. A vendor namespace in the header is no error: every other key reads as without it. quality is the driver's own block (the OUI and sub-namespace of api/radiotap.json rx.vendor, which the module writes where it was loaded with rtw_mon_phy_quality=1 and an interface takes monitor frames), null when the header has none: valid is the mask of the values that were measured and every value whose bit is clear is null; snr_db is per receive path and evm_db per spatial stream, in dB, in steps of 0.5; sig_evm_db is the error vector magnitude of the signal field of a legacy OFDM frame; cfo_short_khz and cfo_tail_khz are the carrier frequency offset the receiver estimated on paths A and B, from the short training field and from the end of the frame, in kHz, in steps of 312.5 / 128. vendor lists every other vendor namespace block, null when there is none: oui as aa:bb:cc, sub_namespace, length in bytes, raw the first 64 bytes of the block as hex and truncated true when the block is longer.",
  "properties": {
    "ampdu_ref": {
      "type": [
        "integer",
        "null"
      ]
    },
    "antenna": {
      "type": [
        "integer",
        "null"
      ]
    },
    "band": {
      "enum": [
        "2ghz",
        "5ghz",
        "6ghz",
        null
      ]
    },
    "chains": {
      "anyOf": [
        {
          "type": "null"
        },
        {
          "items": {"additionalProperties": false, "properties": {"antenna": {"type": "integer"}, "signal_dbm": {"type": "integer"}}, "required": ["antenna", "signal_dbm"], "type": "object"},
          "type": "array"
        }
      ]
    },
    "fcs_included": {
      "type": [
        "boolean",
        "null"
      ]
    },
    "fcs_ok": {
      "type": [
        "boolean",
        "null"
      ]
    },
    "flags": {
      "type": [
        "integer",
        "null"
      ]
    },
    "frag": {
      "type": [
        "boolean",
        "null"
      ]
    },
    "freq": {
      "type": [
        "integer",
        "null"
      ]
    },
    "it_len": {
      "minimum": 8,
      "type": "integer"
    },
    "mcs": {
      "anyOf": [
        {
          "type": "null"
        },
        {
          "additionalProperties": false,
          "properties": {"bw": {"enum": [20, 40, null]}, "index": {"type": "integer"}, "sgi": {"type": ["boolean", "null"]}},
          "required": ["index", "bw", "sgi"],
          "type": "object"
        }
      ]
    },
    "modulation": {
      "enum": [
        "cck",
        "ofdm",
        "dyn",
        null
      ]
    },
    "quality": {
      "anyOf": [
        {
          "type": "null"
        },
        {
          "additionalProperties": false,
          "properties": {"cfo_short_khz": {"items": {"type": ["number", "null"]}, "minItems": 2, "type": "array"}, "cfo_tail_khz": {"items": {"type": ["number", "null"]}, "minItems": 2, "type": "array"}, "evm_db": {"items": {"type": ["number", "null"]}, "minItems": 4, "type": "array"}, "sig_evm_db": {"type": ["number", "null"]}, "snr_db": {"items": {"type": ["number", "null"]}, "minItems": 4, "type": "array"}, "valid": {"minimum": 0, "type": "integer"}},
          "required": ["valid", "snr_db", "evm_db", "sig_evm_db", "cfo_short_khz", "cfo_tail_khz"],
          "type": "object"
        }
      ]
    },
    "rate_kbps": {
      "type": [
        "integer",
        "null"
      ]
    },
    "rx_flags": {
      "type": [
        "integer",
        "null"
      ]
    },
    "signal_dbm": {
      "type": [
        "integer",
        "null"
      ]
    },
    "vendor": {
      "anyOf": [
        {
          "type": "null"
        },
        {
          "items": {"additionalProperties": false, "properties": {"length": {"minimum": 0, "type": "integer"}, "oui": {"pattern": "^[0-9a-f]{2}(:[0-9a-f]{2}){2}$", "type": "string"}, "raw": {"pattern": "^([0-9a-f]{2})*$", "type": "string"}, "sub_namespace": {"maximum": 255, "minimum": 0, "type": "integer"}, "truncated": {"type": "boolean"}}, "required": ["oui", "sub_namespace", "length", "raw", "truncated"], "type": "object"},
          "minItems": 1,
          "type": "array"
        }
      ]
    },
    "vht": {
      "anyOf": [
        {
          "type": "null"
        },
        {
          "additionalProperties": false,
          "properties": {"bw": {"enum": [20, 40, 80, 160, null]}, "mcs": {"type": "integer"}, "nss": {"type": "integer"}, "sgi": {"type": ["boolean", "null"]}},
          "required": ["mcs", "nss", "bw", "sgi"],
          "type": "object"
        }
      ]
    },
    "wep": {
      "type": [
        "boolean",
        "null"
      ]
    }
  },
  "required": [
    "it_len",
    "flags",
    "fcs_included",
    "fcs_ok",
    "wep",
    "frag",
    "freq",
    "band",
    "modulation",
    "rate_kbps",
    "mcs",
    "vht",
    "signal_dbm",
    "antenna",
    "chains",
    "ampdu_ref",
    "rx_flags",
    "vendor",
    "quality"
  ],
  "type": "object"
}
```
