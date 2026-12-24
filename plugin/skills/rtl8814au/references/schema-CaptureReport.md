<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# CaptureReport

What the capture did (declared == delivered). kernel_stored = frames that passed the kernel filter and got a place in the ring, kernel_dropped = those that found it full (PACKET_STATISTICS, summed); accounting is exact when kernel_stored == frames_returned + frames_unread held at close, else inexact with the numbers as measured. ended: timeout ends a monitor.sample, duration and max_bytes end a monitor.capture, the rest either. snaplen: radiotap (cut behind the radiotap header), full, or the bytes stored per frame. netdev_rx_dropped_delta = frames the interface itself dropped while the capture ran (its backlog was full), which no capture socket sees: its rx_dropped counter at the end minus at the start, not a count since boot; null when the counter could not be read or went back. no_signal = returned frames whose radiotap header names no signal field (no dBm antenna signal, no per-chain one), read from its presence words alone, ampdu + unknown == frames: ampdu = those carrying an A-MPDU status (a first MPDU whose PHY status gave no bandwidth, and with rtw_mon_ampdu_reuse=1 the MPDUs matched to one), unknown = the rest. At rtw_mon_ampdu_reuse=0 unknown is mostly the later MPDUs of A-MPDUs: the hardware gives a PHY status to the first MPDU only, and the driver does not guess which A-MPDU a later one belongs to; rtw_mon_ampdu_reuse=1 is the opt-in that groups them with their first MPDU (transmitter, rate, scrambler seed) and gives them its signal. The rest of unknown came without a PHY status or decoded no signal; the header does not say which. Frames whose header is not all stored or cannot be followed are in none. Null in a stream's report, which looks at no frame.

Parent skill: rtl8814au

```json
{
  "additionalProperties": false,
  "description": "What the capture did (declared == delivered). kernel_stored = frames that passed the kernel filter and got a place in the ring, kernel_dropped = those that found it full (PACKET_STATISTICS, summed); accounting is exact when kernel_stored == frames_returned + frames_unread held at close, else inexact with the numbers as measured. ended: timeout ends a monitor.sample, duration and max_bytes end a monitor.capture, the rest either. snaplen: radiotap (cut behind the radiotap header), full, or the bytes stored per frame. netdev_rx_dropped_delta = frames the interface itself dropped while the capture ran (its backlog was full), which no capture socket sees: its rx_dropped counter at the end minus at the start, not a count since boot; null when the counter could not be read or went back. no_signal = returned frames whose radiotap header names no signal field (no dBm antenna signal, no per-chain one), read from its presence words alone, ampdu + unknown == frames: ampdu = those carrying an A-MPDU status (a first MPDU whose PHY status gave no bandwidth, and with rtw_mon_ampdu_reuse=1 the MPDUs matched to one), unknown = the rest. At rtw_mon_ampdu_reuse=0 unknown is mostly the later MPDUs of A-MPDUs: the hardware gives a PHY status to the first MPDU only, and the driver does not guess which A-MPDU a later one belongs to; rtw_mon_ampdu_reuse=1 is the opt-in that groups them with their first MPDU (transmitter, rate, scrambler seed) and gives them its signal. The rest of unknown came without a PHY status or decoded no signal; the header does not say which. Frames whose header is not all stored or cannot be followed are in none. Null in a stream's report, which looks at no frame.",
  "properties": {
    "accounting": {
      "enum": [
        "exact",
        "inexact"
      ]
    },
    "completeness": {
      "description": "kernel_stored / mac_received: the frames the capture stored over the frames the MAC received intact in the same window, a ratio (1: every intact frame reached the ring). It is computed afresh for each capture from its own window, so nothing carries over between captures; the driver's totals carry on across a hardware init and start over only when the adapter is probed again, which reads `went_back`. As measured, never clamped and never 0 for want of data: above 1 when the ring stored frames the MAC did not count as intact (frames with a failed FCS, asked for with the monitor flag fcsfail) or from the window's ends. Below 1, the loss is split by stage in mac_fifo_dropped (the chip's FIFO), netdev_rx_dropped_delta (the interface's backlog) and kernel_dropped (the ring). Null, with the reason in completeness_unavailable, when it cannot be had. mac_received is a lower bound in a normal build: the frames of a period no read covered (a failed read, power save) are in no MAC total, so the figure can exceed 1 for that reason too; mac_reads tells how many periods were read. In MP mode or a DBG_RX_COUNTER_DUMP build, whose dumps reset the counters, the totals gain about a lap of the counter at each reset and the figure means nothing. While rtw_mac_rx_counters=1 the driver reads the counters with 19 control transfers on the command thread every watchdog period, and a command queued behind them (a channel hop sent with wait-for-ack) waits for them. Its standing is mac_received's: not confirmed on hardware until the rig case passes.",
      "minimum": 0,
      "type": [
        "number",
        "null"
      ]
    },
    "completeness_unavailable": {
      "additionalProperties": false,
      "description": "Why completeness is null; null when it is there. code: `no_ethtool` (no interface of the adapter answers ethtool -S; the reason names each one and its error), `no_rows` (the module has no mac_rx_* rows: it is older than these counters), `not_read` (mac_rx_reads did not move: rtw_mac_rx_counters is 0, or the capture ended within one watchdog period; set it to 1 and capture for longer), `went_back` (a total went back: the adapter was probed again during the capture), `filtered` (a capture filter kept only part of the frames; the mac_* counts are still given), `none_received` (the MAC counted no intact frame; the mac_* counts are 0, not null), `open` (a running stream's stats: the counts are read at its close). reason: the same, as a sentence.",
      "properties": {
        "code": {"enum": ["no_ethtool", "no_rows", "not_read", "went_back", "filtered", "none_received", "open"]},
        "reason": {"type": "string"}
      },
      "required": [
        "code",
        "reason"
      ],
      "type": [
        "object",
        "null"
      ]
    },
    "cut": {
      "minimum": 0,
      "type": "integer"
    },
    "duration_ms": {
      "minimum": 0,
      "type": "integer"
    },
    "ended": {
      "enum": [
        "max_frames",
        "timeout",
        "duration",
        "max_bytes",
        "iface_down",
        "interrupted"
      ]
    },
    "engine": {
      "$ref": "#/components/schemas/CaptureEngine"
    },
    "filter": {
      "type": [
        "string",
        "null"
      ]
    },
    "frames_returned": {
      "minimum": 0,
      "type": "integer"
    },
    "frames_unread": {
      "minimum": 0,
      "type": "integer"
    },
    "kernel_dropped": {
      "minimum": 0,
      "type": "integer"
    },
    "kernel_stored": {
      "minimum": 0,
      "type": "integer"
    },
    "mac_fifo_dropped": {
      "description": "Frames the MAC dropped with its receive FIFO full while the capture ran (MPDUs): mac_rx_fifo_drop at the close minus at the open, the loss before the USB transfer that no host counter sees. Null when mac_received is.",
      "minimum": 0,
      "type": [
        "integer",
        "null"
      ]
    },
    "mac_reads": {
      "description": "The driver's reads of the MAC counters inside the window (events): mac_rx_reads at the close minus at the open, at least 1 when the counts are there; with few reads the window's ends weigh more. A watchdog period whose read failed (a failed USB transfer) is no read, and the periods power save skips are not read either: their frames are in no MAC total, so mac_reads against the capture's duration over 2 s tells how many periods were missed. Null when mac_received is.",
      "minimum": 0,
      "type": [
        "integer",
        "null"
      ]
    },
    "mac_received": {
      "description": "Frames the MAC received with a good FCS while the capture ran (MPDUs): the sum of the ethtool -S rows mac_rx_ok_cck, mac_rx_ok_ofdm, mac_rx_ok_ht and mac_rx_ok_vht at the close minus at the open, read from the capture interface or, when it has no ethtool -S (a monitor vif), another interface of the same wiphy. The driver keeps these totals only while the module parameter rtw_mac_rx_counters=1 (default 0, settable at run time) and folds the MAC's counts into them once a watchdog period (2 s), so the window is exact to one watchdog period at each end. The parameter must stay 1 for the whole capture: frames received while it was 0 are in no total. Null when completeness_unavailable has the code `no_ethtool`, `no_rows`, `not_read`, `went_back` or `open`. Which selector of the MAC's counter register holds which count on this chip, and the counters' width, are not confirmed on hardware yet: the number is provisional until the rig case passes.",
      "minimum": 0,
      "type": [
        "integer",
        "null"
      ]
    },
    "malformed": {
      "minimum": 0,
      "type": "integer"
    },
    "netdev_rx_dropped_delta": {
      "minimum": 0,
      "type": [
        "integer",
        "null"
      ]
    },
    "no_signal": {
      "additionalProperties": false,
      "properties": {
        "ampdu": {"minimum": 0, "type": "integer"},
        "frames": {"minimum": 0, "type": "integer"},
        "unknown": {"minimum": 0, "type": "integer"}
      },
      "required": [
        "frames",
        "ampdu",
        "unknown"
      ],
      "type": [
        "object",
        "null"
      ]
    },
    "ring": {
      "additionalProperties": false,
      "properties": {
        "block_bytes": {"type": "integer"},
        "blocks": {"type": "integer"},
        "retire_ms": {"type": "integer"}
      },
      "required": [
        "block_bytes",
        "blocks",
        "retire_ms"
      ],
      "type": "object"
    },
    "ring_freezes": {
      "minimum": 0,
      "type": "integer"
    },
    "snaplen": {
      "anyOf": [
        {"enum": ["radiotap", "full"]},
        {"minimum": 1, "type": "integer"}
      ]
    }
  },
  "required": [
    "ended",
    "duration_ms",
    "frames_returned",
    "frames_unread",
    "kernel_stored",
    "kernel_dropped",
    "ring_freezes",
    "cut",
    "malformed",
    "accounting",
    "filter",
    "snaplen",
    "ring",
    "engine",
    "netdev_rx_dropped_delta",
    "no_signal",
    "mac_received",
    "mac_fifo_dropped",
    "mac_reads",
    "completeness",
    "completeness_unavailable"
  ],
  "type": "object"
}
```
