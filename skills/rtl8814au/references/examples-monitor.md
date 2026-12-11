<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
# Examples: monitor mode

Putting an interface in monitor mode, choosing a channel from the adapter, sampling frames, and undoing it.

Parent skill: rtl8814au

Writes need `CAP_NET_ADMIN`, the sample needs `CAP_NET_RAW` ([privileges.md](privileges.md)). Make sure no
other program controls the adapter (NetworkManager, wpa_supplicant, Kismet): see [ownership.md](ownership.md).

The calls, in order:

- op `link.set_state`, args `{"ifname": "wlan1", "up": false}`, allow `disruptive`;
- op `iface.set_type`, args `{"ifname": "wlan1", "iftype": "monitor"}`, allow `disruptive`;
- op `link.set_state`, args `{"ifname": "wlan1", "up": true}`, allow `disruptive`;
- op `adapter.capabilities`, args `{"adapter": "phy0"}` (`phy0`: a phy `adapter.list` names).

CLI:

```sh
python -m rtl8814au link.set_state --allow disruptive --args '{"ifname": "wlan1", "up": false}'
python -m rtl8814au iface.set_type --allow disruptive --args '{"ifname": "wlan1", "iftype": "monitor"}'
python -m rtl8814au link.set_state --allow disruptive --args '{"ifname": "wlan1", "up": true}'
python -m rtl8814au adapter.capabilities --args '{"adapter": "phy0"}'   # phy0: a phy adapter.list names
```

Take the channel from that answer, never from a table: per band, `freqs` lists the frequencies this adapter
offers now, `disabled` the ones the regulatory domain in force turns off, `flags` the ones with a restriction
(`no_ir`, `radar`), and `widths` the widths it offers there. A frequency or a width it does not list is refused
before anything is sent, and the hint lists what it does offer. Without a `width` arg the channel is 20 MHz
wide; a wider one must be in that band's `widths`, and the SDK takes the standard block around the frequency (on
2.4 GHz a 40 MHz channel also needs `center_freq1`), refusing a block the adapter cannot use. With your choice
of a frequency in `FREQ`:

- op `iface.set_channel`, args `{"ifname": "wlan1", "freq": FREQ}`: first as a dry run (CLI `--dry-run`,
  Python `dry_run=True`, MCP `"dry_run": true`), then for real;
- op `monitor.profile`, args `{"ifname": "wlan1"}`;
- op `monitor.sample`, args `{"ifname": "wlan1", "max_frames": 20, "wait_ms": 2000}`.

CLI:

```sh
python -m rtl8814au iface.set_channel --dry-run --ifname wlan1 --freq "$FREQ"
python -m rtl8814au iface.set_channel --ifname wlan1 --freq "$FREQ"
python -m rtl8814au monitor.profile --args '{"ifname": "wlan1"}'
python -m rtl8814au monitor.sample --args '{"ifname": "wlan1", "max_frames": 20, "wait_ms": 2000}'
```

`monitor.profile` says which monitor flags this build reads; ask for one with `iface.set_monitor_flags` only
if it says `honored` (a flag it does not read is refused with `unsupported`, nothing sent;
[monitor-flags.md](monitor-flags.md)). In Python, the same choice made from the answer.

Python:

```python
caps = rtl8814au.call("adapter.capabilities", {"adapter": "phy0"})["result"]
free = [f for b in caps["bands"].values() for f in b["freqs"]
        if f not in b["disabled"] and str(f) not in b["flags"]]
freq = free[0]
r = rtl8814au.call("iface.set_channel", {"ifname": "wlan1", "freq": freq})
```

Every write returns `changed` and `previous`; running the same call twice returns `changed: false` the second
time. The dry run shows the request and the capability verdict and sends nothing. Taking a link down and
changing an interface's type are `disruptive`: they run only with allow `disruptive` (CLI `--allow disruptive`,
Python `allow=["disruptive"]`, MCP `"allow": ["disruptive"]`); without it the SDK returns `invalid_argument`
and sends nothing.

The same writes in Python, with `freq` taken from `adapter.capabilities` as above.

Python:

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

## A second monitor interface

`iface.add_monitor` adds a monitor vif beside the adapter's own interface (one more than the build takes is
`busy`; [ownership.md](ownership.md)). The new vif's `mac` reads `00:00:00:00:00:00`, in this answer and in
`iface.info`, as the kernel reports it (`iw dev NAME info` shows the same): identify the vif by its name or
`ifindex`, never by its MAC. `iface.del` removes it.

## Undo

Set the type back to `station` the same way, or keep `previous` from each write and set it back.

## When something fails

Read `error.code` and `error.hint`; every code and what to do about it is in
[error-codes.md](error-codes.md).
