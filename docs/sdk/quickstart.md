<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->

# Quickstart: the rtl8814au Python client

The package `rtl8814au` manages an adapter driven by this repository's driver module without `iw`, `ethtool`
or any other program: every call is one op of the catalog, and every op returns one JSON envelope. The op
reference is [docs/API.md](../API.md); the agent contract is [AGENTS.md](../../AGENTS.md).

## Install

Python 3.11 or newer, in a virtual environment. The only dependency is pyroute2.

```sh
python3 -m venv ~/.venvs/rtl8814au
~/.venvs/rtl8814au/bin/pip install "git+https://github.com/Andrei-Dr/8814au.git"
```

- Pin a release by its tag: `pip install "git+https://github.com/Andrei-Dr/8814au.git@v<version>"`.
- From a checkout of this repository: `pip install -e .` at its root.
- An install from source always works in pure Python. The optional compiled parser is built only when a C
  compiler is there; without one it is skipped, never an install failure (see [monitor.md](monitor.md), "Which
  parser served").
- Prebuilt wheels (with the compiled parser for x86_64, aarch64, armv7 and armv6) are attached to GitHub
  Releases: `pip install rtl8814au --find-links https://github.com/Andrei-Dr/8814au/releases/expanded_assets/v<version>`
  picks the wheel for your architecture, else the pure-Python one. This form is verified at the first release.
- PyPI: not yet published; when it is, `pip install rtl8814au`.

On a distribution whose system Python is older than 3.11 (Raspberry Pi OS bullseye ships 3.9), install a newer
Python beside it and make the venv from that one; leave the system Python alone.

## First calls

Each line prints one envelope; `ok` says whether it worked.

```sh
python -m rtl8814au driver.identity       # is 8814au loaded, which build, does its rtw_api match the SDK
python -m rtl8814au driver.doctor         # what this process may do here
python -m rtl8814au ops --available       # the ops available now, and why the others are not
python -m rtl8814au iface.list            # this driver's interfaces
python -m rtl8814au monitor.profile --args '{"ifname": "wlan1"}'
```

The same from Python, with objects. Each method returns the op's result, and a refusal raises the error class
of its code; "Python: the object API" in AGENTS.md gives the rule that names the methods.

```python
import rtl8814au

print(rtl8814au.client().driver.identity())
print(rtl8814au.client().ops.list(available_only=True))
for iface in rtl8814au.interfaces():
    print(iface.info())
    print(iface.monitor.profile())
```

Or with envelopes, which never raise:

```python
import rtl8814au

r = rtl8814au.call("iface.info", {"ifname": "wlan1"})
if r["ok"]:
    print(r["result"])
else:
    print(r["error"]["code"], r["error"]["hint"])
```

## Put an interface in monitor mode and look at a few frames

Writes need `CAP_NET_ADMIN`, the sample needs `CAP_NET_RAW` ([privileges.md](privileges.md)). Make sure no
other program controls the adapter (NetworkManager, wpa_supplicant, Kismet): see "Who owns the radio" in
AGENTS.md.

```sh
python -m rtl8814au link.set_state --allow disruptive --args '{"ifname": "wlan1", "up": false}'
python -m rtl8814au iface.set_type --allow disruptive --args '{"ifname": "wlan1", "iftype": "monitor"}'
python -m rtl8814au link.set_state --allow disruptive --args '{"ifname": "wlan1", "up": true}'
python -m rtl8814au adapter.capabilities --args '{"adapter": "phy0"}'   # phy0: a phy adapter.list names
```

Take the channel from that answer, never from a table: per band, `freqs` lists the frequencies this adapter
offers now, `disabled` the ones the regulatory domain in force turns off, `flags` the ones with a restriction
(`no_ir`, `radar`), and `widths` the widths it offers there. A frequency or a width it does not list is refused
before anything is sent, and the hint lists what it does offer. Without `--width` the channel is 20 MHz wide;
a wider one must be in that band's `widths`, and the SDK takes the standard block around the frequency (on
2.4 GHz a 40 MHz channel also needs `--center-freq1`), refusing a block the adapter cannot use. With your choice
of a frequency in `FREQ`:

```sh
python -m rtl8814au iface.set_channel --dry-run --ifname wlan1 --freq "$FREQ"
python -m rtl8814au iface.set_channel --ifname wlan1 --freq "$FREQ"
python -m rtl8814au monitor.profile --args '{"ifname": "wlan1"}'
python -m rtl8814au monitor.sample --args '{"ifname": "wlan1", "max_frames": 20, "wait_ms": 2000}'
```

`monitor.profile` says which monitor flags this build reads; ask for one with `iface.set_monitor_flags` only
if it says `honored` (a flag it does not read is refused with `unsupported`, nothing sent). In Python, the same
choice made from the answer:

```python
caps = rtl8814au.call("adapter.capabilities", {"adapter": "phy0"})["result"]
free = [f for b in caps["bands"].values() for f in b["freqs"]
        if f not in b["disabled"] and str(f) not in b["flags"]]
freq = free[0]
r = rtl8814au.call("iface.set_channel", {"ifname": "wlan1", "freq": freq})
```

Every write returns `changed` and `previous`; running the same line twice returns `changed: false` the second
time. The `--dry-run` line shows the request and the capability verdict and sends nothing. Taking a link down
and changing an interface's type are `disruptive`: they run only with `--allow disruptive` (Python:
`allow=["disruptive"]`); without it the SDK returns `invalid_argument` and sends nothing.

The same writes in Python, with `freq` taken from `adapter.capabilities` as above:

```python
import rtl8814au

wlan1 = rtl8814au.Interface("wlan1")
wlan1.link.set_state(False, allow="disruptive")
wlan1.set_type("monitor", allow="disruptive")
wlan1.link.set_state(True, allow="disruptive")
print(wlan1.set_channel(freq, dry_run=True).would_send)
r = wlan1.set_channel(freq)
print(r.changed, r.previous)
try:
    wlan1.set_monitor_flags(["fcsfail"])
except rtl8814au.Unsupported as e:  # a module that does not read fcsfail refuses it; nothing is sent
    print(e.message)
```

To undo: set the type back to `station` the same way, or keep `previous` from each write and set it back.

## When something fails

Read `error.code` and `error.hint`. The codes and what to do about each are in AGENTS.md ("Error codes"). The
common ones at the start:

- `permission`: the process lacks the capability the error names; run it with that capability.
- `not_our_driver`: the interface belongs to another driver, or is not a wireless interface.
- `wrong_state`: the interface is not in the state the op needs (for example `iface.set_channel` on a station
  interface); nothing was sent, and the hint names the op that fixes it (`iface.set_type`).
- `unsupported`: the loaded module does not offer what the op needs (the error names the requirement); nothing
  was sent. `ops.list` shows the same reason before you call.
- `unavailable`: this SDK build or this host cannot run the op (the host is not Linux, or the op is not built
  in this SDK); it says nothing about the driver, and nothing was sent.
