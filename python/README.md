<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->

# rtl8814au: the Python client of the rtl8814au driver

A low-level client for USB WiFi adapters driven by the driver module of
[github.com/Andrei-Dr/8814au](https://github.com/Andrei-Dr/8814au). It talks nl80211, rtnetlink, ethtool, sysfs and
AF_PACKET itself (no `iw`, `ethtool` or `ip` behind it), says what the loaded build supports before anything is
sent, and returns one JSON envelope per call. Every operation is an entry of the catalog `api/openrpc.json`,
which the package carries.

## Install

Linux, Python 3.11 or newer, pyroute2 0.9.

```sh
pip install "git+https://github.com/Andrei-Dr/8814au.git"
```

Pin a release with `@v<version>`; from a checkout, `pip install -e .` at the repository root. A source install
works in pure Python everywhere; the optional compiled capture helper is built only when a C compiler is
present. Release wheels and the other install forms are in the repository's
`skills/rtl8814au/references/install.md`.

## Use

```python
import rtl8814au

wlan1 = rtl8814au.Interface("wlan1")   # one typed method per op, generated from the catalog
print(wlan1.info())                    # the result; a refusal raises its class (rtl8814au.WrongState, ...)
print(wlan1.set_type("monitor", dry_run=True).would_send)

r = rtl8814au.call("iface.info", {"ifname": "wlan1"})  # or the envelope, which never raises
print(r["result"] if r["ok"] else r["error"]["code"])
```

```sh
python -m rtl8814au driver.identity
python -m rtl8814au ops --available
python -m rtl8814au adapter.capabilities --args '{"adapter": "phy0"}'   # its bands: freqs, widths, disabled
python -m rtl8814au iface.set_channel --dry-run --ifname wlan1 --freq "$FREQ"
```

Start with `driver.identity`, `driver.doctor` and `ops.list`; branch on `error.code`; writes are idempotent and
report `changed` and `previous`; disruptive ops need `--allow disruptive` (`allow=["disruptive"]`; on an object method `allow="disruptive"`). The
repository's skill, `skills/rtl8814au/SKILL.md` and its references, is the full contract for scripts and LLM
agents (`AGENTS.md` points coding agents at it), and `docs/API.md` the reference of every op on one page.

## MCP, here or through a relay

`python -m rtl8814au mcp` is an MCP server on stdin and stdout, run on the machine the adapter is plugged into.
When that machine is small (a single-board computer whose CPU you also want to measure), run the server on a
faster machine instead and let it reach the adapter's machine over ssh:

```sh
python -m rtl8814au mcp --remote user@radio-host [--remote-python /path/to/venv/bin/python]
```

The relay runs the MCP server on the machine you start it on. It keeps one ssh session open to
`python -m rtl8814au serve` on the radio host, a small endpoint that runs only the ops on the kernel there and
reads the captured frames off the capture ring. Everything else is done on the relay's machine: the tool list,
the skill resources and their search, the prompts and the session prime, and all work on captured frames. The
radio host sends each frame over once, as it came off the ring, and the relay's machine decodes the frames of
`monitor.sample`, tells the echo from the answers in the window of `monitor.exchange`, and writes the file of
`monitor.capture`. A client cannot tell the two modes apart: every answer is the same, byte for byte.

- Install the same rtl8814au version on both machines. The relay checks this at every session start and refuses
  a radio host with another SDK version or driver API identity, naming both.
- An op that names a file works on the relay's machine: `monitor.capture` writes its `path` there, and
  `monitor.inject` and `monitor.exchange` read their `pcap` there. The radio host never opens the file; the
  same checks as in direct mode run in the same order, so a missing directory or an existing file answers the
  same error.
- If the ssh session drops while an op runs, that op answers an `unavailable` error. For a write the outcome is
  unknown and the relay does not send it again: read the state before you retry. A read is retried once on a new
  session, unless it names a file (a resent capture would meet the file the first one made). The retry waits
  until the first run's own `timeout_ms` has passed since the drop, so two runs never overlap, and is sent only
  if its `timeout_ms` still fits in the call after that: only a read whose `timeout_ms` is well under 5 seconds
  is retried. An op with no answer within its `timeout_ms` plus 5 seconds answers `unavailable` and is never
  sent again, read or write: it may still be running on the radio host. That bound covers the whole call, a new
  session's start and the retry included. A capture cut off this way keeps the records written until then. The
  next op opens a new session; a new session whose start the call's bound cut short is kept instead, and the
  next op reads its hello (within 30 seconds of its start).
- The relay takes lines of at most 24 MiB from the radio host (the longest real one, a `monitor.sample` of
  1000 whole frames, is about 16 MB), and does not decode a line of more than 262144 objects and arrays. Such a
  line ends the session and the op answers `unavailable`, never sent again.
- The relay trusts the radio host with the op only, not with its own files: it answers a file step of an op
  only for the `path` or `pcap` the caller gave that op. Any other step is refused without being run, and the
  op answers a `permission` error.

## Using scapy or dpkt

The core reads radiotap and 802.11 headers itself and imports nothing beyond the standard library and pyroute2.
To decode or build frame bodies with a packet library, install the matching extra; only `rtl8814au.ext` imports
the library, and a missing one raises an `ImportError` naming the extra.

```sh
pip install "rtl8814au[scapy] @ git+https://github.com/Andrei-Dr/8814au.git"   # or [dpkt]
```

```python
import rtl8814au
from rtl8814au.ext.scapy import to_scapy, to_inject

wlan1 = rtl8814au.Interface("wlan1")
sample = wlan1.monitor.sample(max_frames=50, payload=True)   # payload=True: the frames carry their bytes
packets = to_scapy(sample)             # scapy RadioTap packets, .time from the kernel receive clock
beacons = [p for p in packets if p.haslayer("Dot11Beacon")]
hexes = to_inject(packets[:1])         # radiotap and FCS removed: what monitor.inject takes as frames
```

`rtl8814au.ext.dpkt` has the same two functions, `to_dpkt` and `to_inject`. Both take a sample, a frame, the
`payload=true` frame dicts, or a list of those. scapy writes back what it reads, so a packet you edit is the frame
you inject. dpkt cannot serialize a frame faithfully (it drops radiotap fields and 802.11 bodies it does not
model), so `to_dpkt` keeps the captured bytes as `.raw` and `to_inject` sends those: editing a dpkt field does not
change what is injected; use scapy to build or alter frames.
The [adapter guide](https://github.com/Andrei-Dr/8814au/blob/main/docs/sdk/adapters.md) shows both
adapters end to end.

### Kismet and Wireshark

`monitor.capture` writes a radiotap pcap or pcapng file that Wireshark opens directly. Kismet reads it as a
`pcapfile` data source: `kismet -c capture.pcapng`. A running Kismet
capturing from the same interface takes the channel, so let one controller own the radio
(`skills/rtl8814au/references/ownership.md`).
The [Kismet examples](https://github.com/Andrei-Dr/8814au/tree/main/docs/examples/kismet) run Kismet beside
the SDK on one adapter.

## License

MIT, Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors: this package and the `api/`
manifest it carries, except the nl80211 names under `api/vendor/`, which keep the ISC license of the kernel
header they come from. The package's license expression is `MIT AND ISC`. The driver itself is GPL-2.0.
