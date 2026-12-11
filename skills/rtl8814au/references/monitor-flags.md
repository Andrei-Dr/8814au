<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
# Monitor flags

Which monitor flags a build honors, accepts and ignores, refuses or cannot tell, and the fcsfail rules.

Parent skill: rtl8814au

cfg80211 lets a program set nl80211's monitor flags on a monitor interface ([schema-MonitorFlag.md](schema-MonitorFlag.md))
and does not ask the driver whether it reads them. A flag the driver does not read is accepted and ignored:
`iw` reports success and nothing changes. nl80211 also never reports the flags back, so a program cannot see
this happen. Which flags a build reads is a fact of that build (its manifest's `monitor_flags_read`, generated
from the driver source), so `monitor.profile` says, per flag:

- `honored`: this build reads it;
- `accepted_ignored`: cfg80211 takes it and this build does not read it (setting it does nothing);
- `refused`: the kernel rejects it on this wiphy (`active` without the feature bit that allows it);
- `unknown`: the module does not report `rtw_api`, so the SDK cannot tell which build it is.

Ask for a flag with `iface.set_monitor_flags` only if `monitor.profile` says `honored`.

## fcsfail

With `fcsfail` set, the interface also delivers frames that failed the FCS check, marked bad in the radiotap
flags (`fcs_ok: false` in a sampled frame). Without it, those frames are dropped before they reach the host.
The rules the driver follows, the same as mainline drivers:

- the flags given to `iface.set_monitor_flags` replace the old ones, and `[]` clears them;
- an interface that becomes a monitor interface starts without flags;
- the adapter's interface and its monitor vif each keep their own `fcsfail`: setting it on one does not change
  what the other delivers.

The case to know: **`fcsfail` on a module that does not read it.** The kernel passes the flag down, the module
ignores it, `iw` reports success, and no frame with a bad FCS is ever delivered. The SDK does not let this
happen silently. `iface.set_monitor_flags` with `fcsfail` is refused with `unsupported` and nothing is sent, in
two cases, and `monitor.profile` says which one holds:

- the module reports an `rtw_api` whose manifest says the driver does not read `fcsfail`: the flag is
  `accepted_ignored` (a request would be accepted and change nothing);
- the module reports no `rtw_api` (the stock driver, or a build of this fork from before the id existed): the
  flag is `unknown`, because nothing the kernel offers tells whether this build reads it.

Clearing the flags (`"flags": []`) is never refused.

## Which flags are active

nl80211 never reports monitor flags back, so `monitor.profile`'s `active` reads them from the driver's own state
gauges: `mon_fcsfail_if` for the adapter's interface and `mon_fcsfail_vif` for its monitor vif, both in the
adapter interface's ethtool statistics (the vif has none of its own). It says per interface whether each asked
for an honored flag, and `unknown` where the module has no such gauge, never a guess.

Op `monitor.profile`, args `{"ifname": "wlan1"}`; then op `iface.set_monitor_flags`, args
`{"ifname": "wlan1", "flags": ["fcsfail"]}` (only if the profile says `fcsfail` is `honored`), and args
`{"ifname": "wlan1", "flags": []}` to clear them.

CLI:

```sh
python -m rtl8814au monitor.profile --args '{"ifname": "wlan1"}'
python -m rtl8814au iface.set_monitor_flags --args '{"ifname": "wlan1", "flags": ["fcsfail"]}'
python -m rtl8814au iface.set_monitor_flags --args '{"ifname": "wlan1", "flags": []}'
```

The other fields of `monitor.profile` (radiotap fields, `tx_status`, `tsft`, `capture_engine`) are in
[capturing-frames.md](capturing-frames.md) and [capture-engine.md](capture-engine.md).
