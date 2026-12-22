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
    "age": {
      "additionalProperties": false,
      "description": "how long ago the tick that filled these values ran: the stamp is CLOCK_BOOTTIME and /proc/uptime counts in the same clock; null when the stamp or the clock is unavailable",
      "properties": {
        "ms": {"minimum": 0, "type": "integer"},
        "stale": {"description": "more than three nominal periods ago: the tick stopped and these are the values it left behind; null when this module reports no nominal period", "type": ["boolean", "null"]}
      },
      "required": [
        "ms",
        "stale"
      ],
      "type": [
        "object",
        "null"
      ]
    },
    "derived": {
      "additionalProperties": false,
      "description": "what the SDK computes from raw and period_ms with no other input; each part null when its rows are missing (an older module) rather than guessed",
      "properties": {
        "cca_per_s": {"additionalProperties": false, "description": "carrier-detection counts of the last tick period per second", "properties": {"cck": {"type": ["number", "null"]}, "ofdm": {"type": ["number", "null"]}}, "required": ["cck", "ofdm"], "type": ["object", "null"]},
        "cfo": {"additionalProperties": false, "description": "the offset phydm itself averaged over its reports, in signed kHz (the sign names the side of the carrier), with the crystal cap that average produced and whether it took hold", "properties": {"adjusted": {"type": ["boolean", "null"]}, "crystal_cap": {"type": ["integer", "null"]}, "khz": {"type": ["number", "null"]}}, "required": ["khz", "crystal_cap", "adjusted"], "type": ["object", "null"]},
        "clm": {"additionalProperties": false, "description": "channel load: the percentage of the report's period the channel was busy, and the same time two other ways", "properties": {"busy_ms": {"type": ["number", "null"]}, "busy_pct": {"type": ["number", "null"]}, "period_ms": {"type": ["number", "null"]}}, "required": ["busy_pct", "busy_ms", "period_ms"], "type": ["object", "null"]},
        "crc": {"additionalProperties": false, "description": "per PHY type (all: every PHY type together), the CRC32 verdicts of the last tick period", "properties": {"all": {"$ref": "#/components/schemas/CrcShare"}, "cck": {"$ref": "#/components/schemas/CrcShare"}, "ht": {"$ref": "#/components/schemas/CrcShare"}, "ofdm": {"$ref": "#/components/schemas/CrcShare"}, "vht": {"$ref": "#/components/schemas/CrcShare"}}, "required": ["cck", "ofdm", "ht", "vht", "all"], "type": ["object", "null"]},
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
        "adaptivity_en_requested": {"description": "the rtw_adaptivity_en module parameter as /sys shows it: what adaptivity was asked for (2 lets the driver decide), one value for every adapter, not the mode resolved to; null when unreadable", "type": ["integer", "null"]},
        "associated": {"description": "whether the interface carries a link, as the kernel's station dump answers it (NL80211_CMD_GET_STATION: for a station interface the one entry IS its AP); null when the interface is no station or the dump did not answer. The netdev carrier this driver puts up at open says nothing here: it is on before and without any association, and operstate follows it", "type": ["boolean", "null"]},
        "freq_mhz": {"description": "the channel in force when cfg80211 reports one", "type": ["integer", "null"]},
        "iftype": {"type": "string"},
        "phydm_hold_requested": {"description": "the rtw_phydm_hold module parameter as /sys shows it: the word none, or NAME=value items separated by commas (the grammar of include/rtw_phydm_hold.h); one value for every adapter; null when unreadable", "type": ["string", "null"]},
        "up": {"type": ["boolean", "null"]},
        "width": {"description": "as iface.info names it; null with no channel in force", "type": ["string", "null"], "x-live": "the channel width iface.info reports"}
      },
      "required": [
        "iftype",
        "up",
        "associated",
        "freq_mhz",
        "width",
        "adaptivity_en_requested",
        "phydm_hold_requested"
      ],
      "type": "object"
    },
    "labeled": {
      "description": "false when the module's table is not this SDK's manifest: every manifest-named row is then in unsupported, raw is empty, with a warning",
      "type": "boolean"
    },
    "period_ms": {
      "additionalProperties": false,
      "description": "the window the per-second rates divide by: the tick's own period as the module reports it (phydm_period_ms); when previous names the immediately preceding tick and nothing broke the tick's run between them, the measured span between the two ticks instead",
      "properties": {
        "nominal": {"description": "the period the module says the tick runs on (a module with the row carries it from the record's setup, before the first tick and across every phydm re-init); null when it reports none, and a 0 read is none", "minimum": 1, "type": ["integer", "null"]},
        "observed": {"description": "ms between the two ticks when the reads name consecutive ticks AND nothing else moves: no phydm re-init between them (since.reset) and the span within half a period of the nominal one (a tick that paused leaves a span its counts do not cover); else null: the rates then divide by the nominal period and the envelope warning says which of these it was", "type": ["integer", "null"]},
        "used": {"minimum": 1, "type": ["integer", "null"]}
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
        "type": ["integer", "null"]
      },
      "description": "every telemetry counter of this SDK's manifest that the module answered, named as ethtool -S names it, value as the row documents it (a row the manifest marks signed is decoded from ethtool's u64 back to its sign; nothing else is converted); between a phydm re-init and the tick after it the value rows answer null: the record then holds the re-init's zeroes, not some tick's numbers (phydm_ticked 0 says so, phydm_inits counts them); with phydm_fa_fresh 0 the fa_*, cca_* and crc_* rows and the edcca_on flag answer null too: the tick ran, but the false-alarm statistics it gates - and the dbg-port read behind the EDCCA flag, which runs only inside them - did not refresh them",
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
        "ms_delta": {"description": "ms between the two ticks' stamps (CLOCK_BOOTTIME)", "type": ["integer", "null"]},
        "reason": {"description": "why not comparable (an epoch change: the module reloaded or the interface was recreated)", "type": ["string", "null"]},
        "reset": {"description": "phydm was re-initialized between the reads: phydm_inits went up (phydm starts with the hardware, on the first open and on every open, IPS leave or resume that runs after the chip was powered down, not on an open that leaves the chip powered), or the tick went backwards, which only a module without the inits row can show", "type": ["boolean", "null"]},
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
    "tick_ns": {
      "description": "that tick's stamp, ns on CLOCK_BOOTTIME (phydm_tick_ns); null when the module answers no stamp",
      "type": [
        "integer",
        "null"
      ]
    },
    "unavailable": {
      "additionalProperties": {
        "type": "string"
      },
      "description": "a field group whose value means nothing in this state, keyed by group, the reason: cfo (the carrier frequency offset is tracked only while a station interface is associated), values (no_tick_since_init: a phydm re-init zeroed the values and the tick has not filled them again), counts (fa_counter_disabled: the false-alarm ability is masked in the module, so the tick copied the record without refreshing the fa_*, cca_* and crc_* counts and the edcca_on flag, whose dbg-port read runs only inside the masked function: phydm_fa_fresh 0 says so and those rows answer null while the rest stays current), rates (the record answers no period to divide a tick's counts by)",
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
    "tick_ns",
    "age",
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
