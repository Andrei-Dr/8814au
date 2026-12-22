<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
# Kismet beside the SDK

Kismet is not a dependency of the SDK and nothing here wraps it. These are examples of the two programs side by
side on one adapter: Kismet captures, the SDK reads or sets what the driver exposes (channel, monitor flags, the
capture profile, the counters), and a short REST client written with the standard library talks to Kismet. The
SDK's own capture (`monitor.sample`, `monitor.capture`) needs no Kismet; this directory is for a user who already
runs it.

Everything below was checked against Kismet release tag `kismet-2026-10-R1`
(`datasourcetracker.cc`, `kis_net_beast_httpd.cc`, `capture_linux_wifi/capture_linux_wifi.c`). Another release can
differ: look at its source before trusting a path or a field name here.

## Who owns the radio

One program writes the channel, type and flags of a phy. Kismet hops channels by default and sets its monitor flags
itself, so the SDK's write ops and Kismet's hopping race: the loser's capture silently covers the wrong channel.
Each example says which side owns the radio:

| Example | Owns the radio | The other side |
|:---|:---|:---|
| `kismet_observe.py` | Kismet (channel, type, flags) | the SDK only calls read ops |
| `kismet_owns_radio.py` | the SDK (channel, flags), after Kismet's hopping is stopped over REST | Kismet keeps capturing |
| `kismet_rest_tour.py` | Kismet | no SDK call at all |

For this driver's name (`rtl8814au`, and the other 88XXau names) Kismet makes no monitor vif: it puts the interface
itself into monitor mode and applies its `fcsfail` source option to that interface. The driver takes one monitor vif
per adapter, and `iface.add_monitor` answers `busy` when one exists, so none of these examples adds one. A Kismet
request for FCS-error frames shows in `monitor.profile` as `active.fcsfail_if` (the driver's `mon_fcsfail_if`
gauge); the driver honors the flag only on a build that has it.

## Setup

Python 3.11 or newer and the SDK (`pip install` from the repository root, see `python/README.md`). The REST client
(`kismet_rest.py`) uses only the standard library; the scripts import it from their own directory, so run them from
here or put this directory on `PYTHONPATH`.

The login comes from the environment, never from a file:

```sh
export KISMET_URL=http://127.0.0.1:2501      # the default
export KISMET_TOKEN=...                      # a session token (Kismet's web UI creates one), or:
export KISMET_USER=... KISMET_PASSWORD=...   # HTTP Basic
```

The SDK needs no privilege for the read ops of the first example; the write ops of the second need the capability
their `x-privilege` names (`driver.doctor` shows what the process has).

## 1. Kismet owns the interface, the SDK observes

```sh
python kismet_observe.py --ifname wlan0 --samples 10 --interval 1
```

Prints the loaded module (`driver.identity`), Kismet's view of its source (hopping, channel), the SDK's
(`iface.info`: type, frequency, width; `monitor.profile`: did Kismet's `fcsfail` request take effect), then one line
per sample: the frequency the interface is on now, the change of every `rx_*` counter (`counters.read`) and Kismet's
packet rate. With Kismet hopping, the frequency changes between samples, and the drop and skip counters show whether a hop coincides with losses. No write op is called on either side. Exit 1 when Kismet has no running source on the interface.

## 2. The SDK owns the radio, Kismet captures

```sh
python kismet_owns_radio.py --ifname wlan0 --freq 2412 --flags fcsfail --lock-kismet
python kismet_owns_radio.py --ifname wlan0 --freq 2412 --lock-kismet --hand-back   # and let Kismet hop again
```

Before it writes anything it asks Kismet's REST whether a source is open on the interface and hopping. If one is,
the script refuses (exit 3) and nothing was written, unless `--lock-kismet` hands the channel over: Kismet's source
is locked to the channel (which stops its hopping), the script reads the source back and requires hopping to be off,
and only then does the SDK set the channel (and the flags). The frequency is checked first with a dry run of
`iface.set_channel`, against the adapter's own list, so a refused frequency leaves Kismet untouched. The interface
must already be in monitor mode; the script does not change its type.

Kismet's REST has two routes for hopping, and they are not opposites: `set_channel` with a `channel` locks the source
and turns hopping off; `set_hop` turns hopping on again over the channel list the source already holds. Hence
`--hand-back` calls `set_hop`, and only for a source this run locked: one that was not hopping when the script began
stays as it was. When the SDK refuses the channel or the flags after this run locked the source, the script hands the
lock back the same way, with or without `--hand-back`, and exits 4.

## 3. REST only

```sh
python kismet_rest_tour.py --seconds 5 --lock-channel 2437 --pcap-out kismet.pcapng
```

Lists the sources, locks a channel on request, reads the packet rate from the source's packet counter (two reads,
`--seconds` apart) and writes the first bytes of the `packets.pcapng` stream to a file after checking its section
header. The stream is Kismet's, not the SDK's: the SDK's own pcapng files (`monitor.capture`) carry the driver's
fields in the interface block.

## The REST calls

| Call | Used for |
|:---|:---|
| `GET /datasource/all_sources.json` | every source: `kismet.datasource.uuid`, `name`, `interface`, `capture_interface`, `running`, `paused`, `hopping`, `channel`, `hop_channels`, `hop_rate`, `num_packets` |
| `POST /datasource/by-uuid/<uuid>/set_channel.cmd` | body `{"channel": "2437"}`: lock the source |
| `POST /datasource/by-uuid/<uuid>/set_hop.cmd` | hop again |
| `GET /datasource/pcap/by-uuid/<uuid>/packets.pcapng` | the pcapng stream |

A route registered with the extension `cmd` answers only a path that ends in `.cmd`. A POST body is
`application/json` or a form whose `json` field holds the document; the client sends the form, which older releases
read as well. The channel syntax is Kismet's: a channel number or a frequency in MHz, with an optional width suffix
(`36HT40+`, `36VHT80`).

The PyPI package `kismet-rest` is not used: its last release is from 2020.

## Tests

`python/tests/test_kismet_examples.py` runs each example against a fake Kismet (a REST server on 127.0.0.1) and the
SDK's fake transport, and asserts the REST calls made, the owner check, and that no example starts a process or
touches netlink itself. A fake only proves the calls the client makes, not what a given Kismet release does with
them: run the examples once against your own Kismet before relying on them.
