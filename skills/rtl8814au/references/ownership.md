<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
# Who owns the radio

One controller per radio: when the SDK only observes, when it may write, and how many monitor vifs fit.

Parent skill: rtl8814au

A phy takes one controller for its channel, type and flags. Two programs writing them race, and the loser's
capture silently covers the wrong channel. If another program (Kismet, airodump-ng, NetworkManager,
wpa_supplicant, hostapd) controls the adapter, the SDK observes: read ops only. Write only when the SDK owns the
radio.

- **Another tool owns it, the SDK observes.** Kismet, for this driver, makes no monitor vif: it switches the
  interface itself to monitor mode, sets its own flags (its `fcsfail` source option) and hops channels. Let it.
  Use `driver.identity`, `monitor.profile` (did its fcsfail request take effect), `counters.read` in a loop and
  `iface.info` (the channel it is on right now). Do not call write ops on that adapter.
- **The SDK owns it.** Stop the other tool's control first (Kismet: lock its source to one channel and turn
  hopping off; NetworkManager: mark the interface unmanaged), then use the write ops. Another program may still
  capture from the interface: capturing does not control the radio.
- Both with Kismet, worked: the [Kismet examples](https://github.com/Andrei-Dr/8814au/tree/main/docs/examples/kismet)
  (Kismet owns the interface and the SDK only reads; the example script `kismet_owns_radio.py`, told to lock
  Kismet, locks Kismet's source over Kismet's REST API, then the SDK owns the radio; not told to, the script
  stops while Kismet hops).
- How many monitor vifs an adapter takes is a fact of the build (`monitor_vif` in its manifest's
  api/nl80211.json, generated from the driver source): `iface.add_monitor` returns `busy`, nothing sent, for
  one more.

`counters.read` in a loop is the cheap way to watch an adapter that another tool is capturing on: each counter
carries its kind, scope, unit and domain from `api/counters.json`, and `domain` reads the counters of one domain
(the file's `vocabulary.domain` lists them) at a time, for example the drops of one layer.

Never shell out to take control either: do not run or parse `iw`, `iwconfig`, `iwpriv` or `ethtool`, and do not
read `/proc/net/rtl8814au`. The SDK covers what they did, with types; `/proc` and the private ioctls are debug
surfaces that the default build does not even compile.

The session prime (the command line's `prime`, the MCP prompt `start-session`) names each interface's controller
from the control sockets wpa_supplicant and hostapd keep in their default directories, `/run/wpa_supplicant` and
`/run/hostapd` (the ones the `sta.*` and `ap.status` ops use when no `ctrl_dir` is given). Nothing remembers
another `ctrl_dir`: a daemon started with its own control directory reads as unknown, and so does every
controller without such a socket (Kismet, a network manager that runs no supplicant). Unknown never means free:
check before any write.

An agent gets write tools only for an adapter it owns ([safety.md](safety.md)).
