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
The flag takes effect in monitor mode only: a monitor vif kept beside a station keeps its `fcsfail` flag and
reports it as asked, but no frame with a bad FCS is delivered there, because a station's receive filter never
takes one (see A monitor vif beside a station, below).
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

## A monitor vif beside a station

A monitor vif (`iface.add_monitor`) has no receiver of its own. What it receives goes by the mode of the
adapter's interface it was added to:

| The adapter's interface is | The vif receives |
|---|---|
| in monitor mode | every frame that interface receives; frames with a bad FCS by the vif's own `fcsfail` |
| a station, linked or not | the frames with a good FCS on the station's channel, but almost none of the station's own unicast data (see below) |
| an AP, ad hoc or mesh | nothing: the vif only transmits |

Beside a station the driver opens the adapter's receive filter while the vif is up, and the vif gets a copy of
each frame that arrives: frames to and from other stations, control frames (ACK, RTS, CTS, block ack),
management frames, and the data of other networks on the channel. The station keeps working as before: the
driver applies the station's own filter to each frame in software, so a frame the station would not have
received without the vif goes to the vif only, and the station answers nothing it would not have answered.

What the vif does **not** get beside a station:

- **The station's own unicast data (measured, cause not yet traced).** On a Raspberry Pi with a linked
  station downloading about 8,000 frames per second (5 GHz channel 52, 80 MHz), the vif received 9 of the
  station's own unicast data frames in 30 s, with no capture drops; its block acks, its group-addressed data
  and the data of other stations did arrive. Do not rely on the vif to capture the station's own downlink:
  put the adapter's interface in monitor mode for that.
- **Frames with a bad FCS, and the FCS itself.** A station's receive filter takes no frame with an FCS or ICV
  error and keeps no FCS behind the frame. The vif keeps its `fcsfail` flag (`mon_fcsfail_vif` still reports
  it), but the flag delivers nothing until the adapter's interface is in monitor mode.
- **Beacons and probe responses of other networks while the station is linked or linking.** The station's
  timing follows the beacons of its own network, so the adapter keeps filtering them by BSSID. While the
  station is not linked the vif gets every network's beacons.
- **Another channel.** The vif is on the station's channel and follows it (a scan moves both).

The kernel log says which of the three holds when the vif is brought up beside an interface that is not in
monitor mode and whenever a change of that interface's mode changes it (`receives every frame`, `receives
beside the station`, `transmits only`).

**Cost.** Without a vif the station's adapter passes up only the station's frames. With a vif up beside it,
every frame on the channel crosses USB and is copied once for the vif, and the driver works out the PHY status
of every PPDU, the station's own included, so the vif's frames carry their signal fields the way a monitor
interface's do (the first MPDU of an A-MPDU; the later ones only with `rtw_mon_ampdu_reuse=1`). Without a vif
the station works out the PHY status of only part of its own busy data. On a busy channel that is CPU time the
station does not spend otherwise, noticeable on a small host such as a Raspberry Pi, and it shares the USB
link with the station's own traffic. Bring the vif down (or delete it) when the capture is done: the filter is
the station's again and the cost is gone. The station also stays out of power save while the vif is up.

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
