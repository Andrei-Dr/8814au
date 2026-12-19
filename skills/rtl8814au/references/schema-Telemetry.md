<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# Telemetry

The `Telemetry` schema of the catalog.

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "properties": {
    "derived": {
      "additionalProperties": false,
      "description": "what the SDK computes from raw and period_ms with no other input; each part null when its rows are missing (an older module) rather than guessed",
      "properties": {
        "cca_per_s": {"additionalProperties": false, "description": "carrier-detection counts of the last tick period per second", "properties": {"cck": {"type": ["number", "null"]}, "ofdm": {"type": ["number", "null"]}}, "required": ["cck", "ofdm"], "type": ["object", "null"]},
        "cfo": {"additionalProperties": false, "description": "each path's tracked offset averaged over its reports, in kHz: tail times 2.5 kHz over the report count, the driver's own arithmetic; a path with no report is null", "properties": {"khz": {"description": "one entry per RF path, path A first", "items": {"type": ["number", "null"]}, "type": "array"}}, "required": ["khz"], "type": ["object", "null"]},
        "clm": {"additionalProperties": false, "description": "channel load: the percentage of the report's period the channel was busy, and the same time two other ways", "properties": {"busy_ms": {"type": ["number", "null"]}, "busy_pct": {"type": ["number", "null"]}, "period_ms": {"type": ["number", "null"]}}, "required": ["busy_pct", "busy_ms", "period_ms"], "type": ["object", "null"]},
        "crc": {"additionalProperties": false, "description": "per PHY type (all: every PHY type together), the CRC32 verdicts of the last tick period", "properties": {"all": {"$ref": "#/components/schemas/CrcShare"}, "cck": {"$ref": "#/components/schemas/CrcShare"}, "ht": {"$ref": "#/components/schemas/CrcShare"}, "ht_agg": {"$ref": "#/components/schemas/CrcShare"}, "ofdm": {"$ref": "#/components/schemas/CrcShare"}, "vht": {"$ref": "#/components/schemas/CrcShare"}}, "required": ["cck", "ofdm", "ht", "ht_agg", "vht", "all"], "type": ["object", "null"]},
        "edcca_on": {"description": "the baseband's own energy-detect threshold flag as a verdict", "type": ["boolean", "null"]},
        "fa_per_s": {"additionalProperties": false, "description": "false-alarm counts of the last tick period per second", "properties": {"cck": {"type": ["number", "null"]}, "ofdm": {"type": ["number", "null"]}}, "required": ["cck", "ofdm"], "type": ["object", "null"]},
        "nhm": {"additionalProperties": false, "description": "the noise histogram: the share above the floor, each bin on a percent scale (255 is 100 %), the period, and the receive gain it was measured at", "properties": {"bins_pct": {"items": {"type": ["number", "null"]}, "type": ["array", "null"]}, "igi": {"type": ["integer", "null"]}, "noise_pct": {"type": ["number", "null"]}, "period_ms": {"type": ["number", "null"]}}, "required": ["noise_pct", "bins_pct", "period_ms", "igi"], "type": ["object", "null"]}
      },
      "required": [
        "fa_per_s",
        "cca_per_s",
        "crc",
        "clm",
        "nhm",
        "cfo",
        "edcca_on"
      ],
      "type": "object"
    },
    "epoch": {
      "$ref": "#/components/schemas/Epoch"
    },
    "in_force": {
      "additionalProperties": false,
      "description": "the state these values were computed in",
      "properties": {
        "adaptivity_en": {"description": "the rtw_adaptivity_en parameter as /sys shows it; null when unreadable", "type": ["integer", "null"]},
        "freq_mhz": {"description": "the channel in force when cfg80211 reports one", "type": ["integer", "null"]},
        "iftype": {"type": "string"},
        "phydm_hold": {"description": "the rtw_phydm_hold parameter as /sys shows it; null when unreadable", "type": ["integer", "null"]},
        "up": {"type": ["boolean", "null"]},
        "width": {"description": "as iface.info names it; null with no channel in force", "type": ["string", "null"], "x-live": "the channel width iface.info reports"}
      },
      "required": [
        "iftype",
        "up",
        "freq_mhz",
        "width",
        "adaptivity_en",
        "phydm_hold"
      ],
      "type": "object"
    },
    "labeled": {
      "description": "false when the module's table is not this SDK's manifest: every manifest-named row is then in unsupported, raw is empty, with a warning",
      "type": "boolean"
    },
    "period_ms": {
      "additionalProperties": false,
      "description": "the window the per-second rates divide by: the tick's period, measured between two consecutive ticks when previous names one, else the nominal the tick is built for",
      "properties": {
        "nominal": {"minimum": 1, "type": "integer"},
        "observed": {"type": ["integer", "null"]},
        "used": {"minimum": 1, "type": "integer"}
      },
      "required": [
        "nominal",
        "observed",
        "used"
      ],
      "type": "object"
    },
    "raw": {
      "additionalProperties": {
        "type": "integer"
      },
      "description": "every telemetry counter of this SDK's manifest that the module answered, named as ethtool -S names it, value as the module reports it, unit as its row documents it (nothing converted)",
      "type": "object"
    },
    "read_from": {
      "description": "the interface the counters were read from: the adapter's own when the given interface is a virtual one",
      "type": "string"
    },
    "since": {
      "additionalProperties": false,
      "description": "what changed between previous and this read; null when previous was not given",
      "properties": {
        "comparable": {"type": "boolean"},
        "lowered": {"description": "raw rows whose value went down between the reads; the per-tick gauges are replaced, not summed, so a drop names a new period, not a wrap", "items": {"type": "string"}, "type": ["array", "null"]},
        "ms_delta": {"description": "ms between the two ticks", "type": ["integer", "null"]},
        "reason": {"description": "why not comparable (an epoch change: the module reloaded or the interface was recreated)", "type": ["string", "null"]},
        "reset": {"description": "the tick went backwards: the analysis restarted (module reload or phydm re-init)", "type": ["boolean", "null"]},
        "tick_delta": {"description": "ticks between the two reads; negative means the record restarted", "type": ["integer", "null"]},
        "ticks_between": {"description": "ticks seen by neither read (tick_delta - 1)", "type": ["integer", "null"]}
      },
      "required": [
        "comparable"
      ],
      "type": [
        "object",
        "null"
      ]
    },
    "tick": {
      "description": "the tick these values were copied on (phydm_tick); null when the module answers no phydm_tick",
      "type": [
        "integer",
        "null"
      ]
    },
    "tick_ms": {
      "description": "that tick's stamp in ms (phydm_tick_ms)",
      "type": [
        "integer",
        "null"
      ]
    },
    "unavailable": {
      "additionalProperties": {
        "type": "string"
      },
      "description": "a field group whose value means nothing in this state, keyed by group (cfo), the reason: carrier frequency offset is tracked only while a station interface is linked",
      "type": "object"
    },
    "unsupported": {
      "description": "telemetry rows this SDK's manifest names that this module did not answer (a module older than the rows, or built without them); the derived parts that need them are null",
      "items": {
        "type": "string"
      },
      "type": "array"
    }
  },
  "required": [
    "read_from",
    "labeled",
    "tick",
    "tick_ms",
    "period_ms",
    "raw",
    "derived",
    "unsupported",
    "unavailable",
    "since",
    "in_force",
    "epoch"
  ],
  "type": "object"
}
```
