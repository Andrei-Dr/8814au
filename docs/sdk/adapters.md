<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
# Adapters: scapy and dpkt

The SDK's core reads radiotap and the 802.11 frame-control word itself and imports nothing beyond the Python
standard library and pyroute2. To decode or build frame bodies with a packet library, install an optional extra.
The adapters live in `rtl8814au.ext` and are the only modules that import a third-party library; a missing library
raises an `ImportError` that names the extra. The core never imports them.

Adapters are not operations. They are absent from the catalog (`api/openrpc.json`), from the tool export and from
`docs/API.md`, and `rtw_api` says nothing about them.

## Install

```sh
pip install "rtl8814au[scapy] @ git+https://github.com/Andrei-Dr/8814au.git"
pip install "rtl8814au[dpkt] @ git+https://github.com/Andrei-Dr/8814au.git"
```

The extras ask for `scapy>=2.5` and `dpkt>=1.9`. Their tests ran against:

| Library | Version | Python | License of the library |
|:---|:---|:---|:---|
| scapy | 2.8.0 | 3.11.15, 3.12.13 | GPL-2.0-only |
| dpkt | 1.9.8 | 3.11.15, 3.12.13 | BSD |

Only these versions are tested. A version outside them may work; nothing here says it does.

## What an adapter takes

Both adapters accept the same sources, in capture order: a `monitor.sample` result, its dict form, a single frame,
the frame dicts of a capture made with `payload=True` (they carry `rtap_raw` and `dot11`), or a list of those. A
frame whose bytes are absent (no `payload=True`) is `invalid_argument`, and the message says how to get them.
`frame.rtap`, the core's parsed radiotap fields, stays the source of radio metadata: neither library decodes the
driver's per-chain signals. That was observed when the adapters were designed, on headers this driver builds, with
scapy 2.8.0 (the per-chain words stay in the radiotap layer's undecoded bytes) and dpkt 1.9.8 (its radiotap parser
reads the common fields only); this page's tests do not assert it.

### scapy (`rtl8814au.ext.scapy`)

- `to_scapy(source)`: one `RadioTap` packet per frame. `packet.time` is the capture clock, exact to the nanosecond.
  scapy decodes the 802.11 layers itself, as `Dot11FCS` when the radiotap flags say the frame carries its FCS.
- `to_inject(packets)`: the hex 802.11 frames `monitor.inject` takes for one scapy packet or a list: the radiotap
  header and the FCS are removed (the hardware appends its own). A `RadioTap`, `Dot11` or `Dot11FCS` packet is
  accepted; anything else is `invalid_argument`.

scapy writes back what it reads, so a packet you edit or build is the frame you inject. The adapter does not
translate a scapy `RadioTap` layer into transmit parameters: the radiotap header of an injected packet is stripped,
and the core's own builder decides the transmit fields (`monitor.inject` arguments), and refuses any field the
driver does not honor.

### dpkt (`rtl8814au.ext.dpkt`)

- `to_dpkt(source, with_ts=False)`: one `dpkt.radiotap.Radiotap` per frame. With `with_ts=True`, `(ts_ns, packet)`
  pairs (dpkt has no clock on a packet). A frame dpkt cannot unpack is `invalid_argument` and names its index.
- `to_inject(packets)`: the same hex frames as the scapy adapter.

dpkt cannot serialize a frame faithfully: `bytes(packet)` drops the radiotap fields and the 802.11 bodies it does
not model. So `to_dpkt` keeps the captured bytes on each packet as `.raw` (and on `packet.data` as the 802.11 frame
without its FCS), and `to_inject` sends those. A packet without `.raw` is refused, and editing a dpkt field does not
change what is injected: to alter a frame, edit its bytes, or use scapy.

## Licenses

The SDK is MIT. scapy is GPL-2.0-only: an installation that imports the scapy extra loads a GPL-2.0 library into the
same process as the SDK, and that is a licensing question for whoever distributes such a combination. This page
does not answer it and is not legal advice. dpkt is BSD. The core imports neither, and the SDK installs and runs
without both.

## Tests

`python/tests/test_ext_scapy.py`, `test_ext_dpkt.py` and `test_ext_gate.py` (the gate that keeps third-party imports
out of the core). Each adapter's tests need its library: without it they skip, and with
`RTL8814AU_REQUIRE_EXT=1` (the gate sets it) they fail instead, so a gate never passes on a skip. They are not part of the core's minimum-Python
claim.

## Kismet

Kismet is not an adapter and is not imported: see `docs/examples/kismet/` for it running beside the SDK.
