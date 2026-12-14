<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
# Privileges

The Linux capability each op needs, how to check it, and how to grant it narrowly.

Parent skill: rtl8814au

Each op of the catalog names the one Linux capability it needs (`x-privilege`, the privilege column of
[operations.md](operations.md)). The SDK checks it before sending anything and returns `permission`, naming the
capability, when the process lacks it.

| Privilege | What it allows | Ops in v1 |
|:---|:---|:---|
| none | nl80211 gets and dumps, sysfs reads, ethtool driver info, string sets and statistics, link reads | every `read` op except `monitor.sample` |
| `CAP_NET_RAW` | opening an AF_PACKET socket on an interface | `monitor.sample` |
| `CAP_NET_ADMIN` | nl80211 set, new and delete commands (`reg.set`'s hint included); link up and down | every write op except `params.set` |
| root | sysfs parameter writes | `params.set` |

`driver.doctor` reads the process's effective capabilities (`CapEff` in `/proc/self/status`) and lists, for each
op, whether this process may run it. `ops.list` folds the same answer into `available`. Check `driver.doctor` at
the start of a session rather than learning the privileges from failed calls.

## Giving a process the capability it needs

Give the narrowest capability for the narrowest scope.

- **A service.** A systemd unit grants exactly the capabilities, to that service only:

  ```ini
  [Service]
  User=wifi
  AmbientCapabilities=CAP_NET_ADMIN CAP_NET_RAW
  CapabilityBoundingSet=CAP_NET_ADMIN CAP_NET_RAW
  ExecStart=/opt/wifi/venv/bin/python -m myapp
  ```

  Leave out `CAP_NET_RAW` if the service never samples frames.
- **Interactive use.** Run the one command with `sudo`, pointing at the venv's interpreter
  (CLI: `sudo ~/.venvs/rtl8814au/bin/python -m rtl8814au iface.set_channel --ifname wlan1 --freq "$FREQ"`).
- **A container.** A container's capabilities are set when it is created (CLI:
  `docker run --cap-add NET_ADMIN --cap-add NET_RAW`, podman takes the same flags). Host grants do not reach a
  process inside it: `setcap` on the host, a systemd unit's `AmbientCapabilities` and `sudo` outside the
  container all stop at its boundary. The container sees the adapter's interfaces only in the host's network
  namespace (CLI: `--network host`).
- **Not recommended:** `setcap` on a Python interpreter. File capabilities on the interpreter apply to every
  script it runs, and a venv's `python` is usually a link to the system interpreter, so the grant reaches far
  beyond this SDK.

## For agents

An agent should run with read privileges by default and get write capabilities only for an adapter it owns.
Export only the read-only tools (the ops of safety class `read`; [safety.md](safety.md)) to an agent that
observes.
