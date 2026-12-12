<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
# Examples: radio recipes

Five radio recipes on a monitor interface: replay a capture, probe and hear the answers, survey the band, log signal per frame, and listen where the domain in force says don't.

Parent skill: rtl8814au

Each recipe starts from a monitor interface `mon0` that is up on a tuned channel: how to make one and take
the channel from the adapter is [examples-monitor.md](examples-monitor.md). `monitor.inject` and
`monitor.exchange` are `transmit` ops and need `CAP_NET_RAW`; `monitor.capture` is a `read` and needs
`CAP_NET_RAW` ([privileges.md](privileges.md)); `reg.set` is `persistent` ([safety.md](safety.md)). An
injected frame goes out through the same channel access (CSMA/CA) as every other frame and carrier sense is
never disabled, so an injected ACK lands whenever the medium allows, never at SIFS.

## Replay frames from a capture

- op `monitor.inject`, args `{"ifname": "mon0", "pcap": PATH, "count": 3, "interval_ms": 100, "tx": {"no_ack": true}}`, allow `transmit`;

CLI:

```sh
python -m rtl8814au monitor.inject --allow transmit --args '{"ifname": "mon0", "pcap": "/var/tmp/replay.pcap", "count": 3, "interval_ms": 100, "tx": {"no_ack": true}}'
```

The file is a pcap or pcapng whose link type is 127 (radiotap) or 105 (802.11); any other the op refuses,
naming what the file holds. In a radiotap file each frame's captured header is stepped over by its own length
and dropped (and its FCS removed where the flags announce one): every frame goes out behind a fresh radiotap
header built from `tx`, so the TX vector recorded in the file does not ride along. `count` sends the whole
plan three times, `interval_ms` paces the frames; the answer counts what the kernel accepted. The frames wait
for the medium like every other frame: a tool that needs precise air timing runs its own exchange
(op `monitor.exchange`), it does not pace `interval_ms` toward SIFS.

## A probe request and the answers to it

- op `monitor.exchange`, args `{"ifname": "mon0", "frames": ["40003c00ffffffffffff02000000000102000000000100000000"], "window_ms": 500, "match": {"type": 0, "subtype": 5}}`, allow `transmit`;

CLI:

```sh
python -m rtl8814au monitor.exchange --allow transmit --args '{"ifname": "mon0", "frames": ["40003c00ffffffffffff02000000000102000000000100000000"], "window_ms": 500, "match": {"type": 0, "subtype": 5}}'
```

The frame is a probe request as hex 802.11 bytes, no FCS (the hardware appends its own). The interface's own
capture is open before the send, so what answers comes back: each with its kernel receive time and the delta
from the send. `match` decides which received frames count as answers; its keys are ANDed and every one is
optional: `addr1`, `addr2` and `addr3` (MACs), `type` (0 management, 1 control, 2 data) and `subtype` as the
frame control field numbers them, `seq` (the 12-bit sequence number) and `dialog_token` (the byte an action
frame carries). Here: management subtype 5, probe responses. Without `match` the rule is the handshake's own:
frames whose `addr1` equals the sent frames' `addr2`, where a station points the answer to a probe it heard.
`self_rx` says whether the radio heard its own frames; whether an adapter does that at all is a property of
the radio, so the conformance case records it on your adapter rather than being promised here.

## A survey of the band

- op `adapter.capabilities`, args `{"adapter": "phy0"}` (`phy0`: a phy `adapter.list` names);
- op `iface.set_channel`, args `{"ifname": "mon0", "freq": FREQ}`;
- op `monitor.capture`, args `{"ifname": "mon0", "path": PATH, "duration_ms": 1500}`;

CLI:

```sh
python -m rtl8814au adapter.capabilities --args '{"adapter": "phy0"}'
python -m rtl8814au iface.set_channel --ifname mon0 --freq "$FREQ"
python -m rtl8814au monitor.capture --ifname mon0 --path /var/tmp/survey.pcap --duration-ms 1500
```

The loop over the SDK, one capture per channel the adapter offers:

```python
import rtl8814au

caps = rtl8814au.call("adapter.capabilities", {"adapter": "phy0"})["result"]
files = []
for band in caps["bands"].values():
    for freq in band["freqs"]:
        if freq in band["disabled"]:
            continue                       # the domain in force; see the last recipe
        rtl8814au.call("iface.set_channel", {"ifname": "mon0", "freq": freq})
        path = "/var/tmp/survey-%d.pcap" % freq
        rtl8814au.call("monitor.capture", {"ifname": "mon0", "path": path, "duration_ms": 1500})
        files.append((freq, path))
```

From each file: the radiotap header of every frame carries the signal (`signal_dbm`, per chain where the
frame has it: the next recipe), and the distinct BSSIDs of the beacon frames (management subtype 8) are the
BSS count; read the files with any pcap reader (`tcpdump -r`, tshark, your own). A survey transmits nothing,
so it keeps the `no_ir` and `radar` channels the flags list marks: those bars are on transmitting, and an
inject on such a channel runs with a warning, never a refusal.

## Signal per frame, logged to a file

- op `monitor.capture`, args `{"ifname": "mon0", "path": PATH, "format": "pcap", "duration_ms": 60000}`;

CLI:

```sh
python -m rtl8814au monitor.capture --ifname mon0 --path /var/tmp/signal.pcap --format pcap --duration-ms 60000
```

The frames go from the kernel's ring to the file unparsed, each behind its radiotap header: the signal the
PHY stamped on receive is in that header, and nothing parses it inside the SDK. `monitor.profile`'s
`radiotap_rx` says which of those fields this build fills always and which only under a condition, so a
frame without a signal value reads as `null` in any parser, never as 0
([capturing-frames.md](capturing-frames.md)). `path` must be a new file (an existing one is refused), so
choose a fresh `PATH` per run. `format` is `pcap` (link type 127, radiotap before every frame) or the
default `pcapng`, whose interface block names the module that captured it. `duration_ms` is one bound:
`max_frames` and `max_bytes` end a capture too.

## Listening where the domain in force says don't

cfg80211 refuses to tune a channel the regulatory domain in force disables, and `iface.set_channel` answers
that before anything is sent. To listen on such a channel:

- op `reg.get`, args `{}` — note `global.alpha2`, and read the adapter's `channels` and their flags;
- op `reg.set`, args `{"alpha2": ALPHA2}`, allow `persistent` — a domain that enables `FREQ`; check with
  `adapter.capabilities`, `FREQ` is out of `disabled` now;
- op `iface.set_channel`, args `{"ifname": "mon0", "freq": FREQ}`;
- op `monitor.capture`, args `{"ifname": "mon0", "path": PATH, "duration_ms": 10000}`;
- op `reg.set`, args `{"alpha2": ORIG}`, allow `persistent` — back to the noted `global.alpha2`.

CLI:

```sh
python -m rtl8814au reg.get --args '{}'
python -m rtl8814au reg.set --allow persistent --args '{"alpha2": "00"}'
python -m rtl8814au iface.set_channel --ifname mon0 --freq "$FREQ"
python -m rtl8814au monitor.capture --ifname mon0 --path /var/tmp/listen.pcap --duration-ms 10000
python -m rtl8814au reg.set --allow persistent --args '{"alpha2": "US"}'
```

Listening is receive-only: nothing was put on air. The CLI spells take `00` and `US` as examples; the recipe's
`ALPHA2` and `ORIG` are codes you took from `reg.get`. Injection is different: it uses the domain in force, its
channels and its power limits, exactly as it stands. Changing the domain (`reg.set`, `persistent`) or the TX
power (`iface.set_txpower`, `reversible`) is a separate, explicit op under its own allow class, and staying
legal where you transmit is the operator's responsibility. A monitor injection on a DFS or no-IR channel is
never blocked: the SDK warns that the channel is radar or no-IR here and sends the frames.

## When something fails

Read `error.code` and `error.hint`; every code and what to do about it is in
[error-codes.md](error-codes.md).
