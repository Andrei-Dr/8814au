<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# rtl8814au references

Every reference the rtl8814au skill and its MCP entry share, with its one-line description.

Parent skill: rtl8814au

## Topics

- [capture-engine.md](capture-engine.md): Which code read and parsed captured frames (`capture_engine`, `c_extension`, `parser`), and when that matters.
- [capturing-frames.md](capturing-frames.md): Reading frames with `monitor.sample`: what a frame and the capture report hold, and what the profile declares.
- [discovery.md](discovery.md): The first calls of a session, what each tells you, and how the module's `rtw_api` id decides what applies.
- [envelope.md](envelope.md): The one JSON answer every op gives, success or error, and what each of its fields means.
- [error-codes.md](error-codes.md): Every `error.code` the SDK returns, what it means, what to do about it, and whether a retry can succeed.
- [examples-first-calls.md](examples-first-calls.md): The discovery calls of a session as ops and args, then on the CLI, with Python objects, and with envelopes.
- [examples-monitor.md](examples-monitor.md): Putting an interface in monitor mode, choosing a channel from the adapter, sampling frames, and undoing it.
- [examples-radio.md](examples-radio.md): Five radio recipes on a monitor interface: replay a capture, probe and hear the answers, survey the band, log signal per frame, and listen where the domain in force says don't.
- [idempotency.md](idempotency.md): Why repeating a write is safe, what `changed` and `previous` say, and what a dry run checks and returns.
- [limits.md](limits.md): What the SDK does not do in this release, and what to use instead.
- [monitor-flags.md](monitor-flags.md): Which monitor flags a build honors, accepts and ignores, refuses or cannot tell, and the fcsfail rules.
- [operations.md](operations.md): Every op of the catalog in one table: its Python method, safety class, privilege, idempotency and summary.
- [ownership.md](ownership.md): One controller per radio: when the SDK only observes, when it may write, and how many monitor vifs fit.
- [privileges.md](privileges.md): The Linux capability each op needs, how to check it, and how to grant it narrowly.
- [safety.md](safety.md): The five safety classes of an op, and the `allow` a disruptive, transmit or persistent op needs to run.

## Ops

- [op-adapter.capabilities.md](op-adapter.capabilities.md): What the loaded module tells cfg80211 about one adapter (split wiphy dump): interface types, commands, ciphers, feature flags, bands and channels, combinations, limits.
- [op-adapter.list.md](op-adapter.list.md): The wiphys bound to this driver, each with its interfaces; wiphys of other drivers are counted, not described.
- [op-ap.md](op-ap.md): The ops of the `ap` namespace: `ap.status`.
- [op-counters.read.md](op-counters.read.md): The driver's ethtool -S counters of an interface, each with kind, scope, unit and domain from the manifest, and the epoch they count in.
- [op-counters.telemetry-examples.md](op-counters.telemetry-examples.md): The catalog's examples of `counters.telemetry`: each call and its answer.
- [op-counters.telemetry.md](op-counters.telemetry.md): The phydm tick's computed values for an interface: per-PHY-type FA/CCA/CRC32 counts, the noise histogram, channel load, carrier frequency offset and the gain they were measured at, each raw as the baseband computed it plus what the SDK derives from it (per-second rates, error percentages, kHz), with the state they were computed in and the diff against a previous read.
- [op-driver.doctor-examples.md](op-driver.doctor-examples.md): The catalog's examples of `driver.doctor`: each call and its answer.
- [op-driver.doctor.md](op-driver.doctor.md): What this process can do here: its capabilities, the module, the pyroute2 in use, and for each op whether it may run or why not.
- [op-driver.identity.md](op-driver.identity.md): Which module is loaded and which manifest it was built from: version, srcversion, rtw_api, kernel release, and per adapter its USB identity and the firmware version its chip runs.
- [op-events.md](op-events.md): The ops of the `events` namespace: `events.watch`.
- [op-iface.add_monitor.md](op-iface.add_monitor.md): Add a monitor vif on an adapter, as iw dev IF interface add NAME type monitor [flags]. One more vif than the driver takes per adapter (api/nl80211.json monitor_vif) is busy: refused before sending on a module this manifest describes, by the kernel on any other.
- [op-iface.del.md](op-iface.del.md): Delete a virtual interface (a monitor vif), as iw dev IF del. Deleting one that is not there reports changed false.
- [op-iface.info.md](op-iface.info.md): One interface: type, MAC, operating frequency and width, TX power level, link state.
- [op-iface.list.md](op-iface.list.md): The network interfaces of this driver's adapters: name, index, wiphy, type, MAC.
- [op-iface.set_channel.md](op-iface.set_channel.md): Tune a monitor interface: frequency in MHz, width in MHz and, where the frequency alone does not say it, the center frequency; the frequencies and widths this adapter offers now are in adapter.capabilities, and any other is refused before sending with invalid_argument (a channel the regulatory domain disables too, as the kernel would answer EINVAL). The result is the channel read back from the driver.
- [op-iface.set_mac.md](op-iface.set_mac.md): Set an interface's MAC address, as ip link set IF address MAC: the driver takes it only while the interface is down, and the address is read back from GET_INTERFACE.
- [op-iface.set_monitor_flags.md](op-iface.set_monitor_flags.md): Set the monitor flags of a monitor interface, as iw dev IF set monitor FLAGS: the flags given replace the old ones ([] clears them). v1 offers fcsfail only, the one flag this driver reads; it is refused (nothing sent) on a module that does not read it, and so is any request on the monitor vif of such a module (its driver would apply it to the adapter's interface). On a module that reads no flag, [] is already in force: nothing is sent (the driver would re-open the interface for it).
- [op-iface.set_power_save.md](op-iface.set_power_save.md): Turn power save on or off, as iw dev IF set power_save on \| off: the state cfg80211 keeps for the interface (GET_POWER_SAVE reads it back), which this driver applies while the interface is a station linked to an AP.
- [op-iface.set_txpower.md](op-iface.set_txpower.md): Set the TX power, as iw dev IF set txpower auto \| limit MBM \| fixed MBM, in nl80211's words: automatic = the power the calibration, the power-by-rate table and the driver's default offset give each rate; limited = the same, no rate above mbm; fixed = every rate at mbm. The power is per transmit path, in mBm (1/100 dBm). This driver keeps one power per adapter (scope adapter): every interface of the adapter changes. The result reads back the power in force (tx_power_mbm, as iface.info shows it), never echoes the request.
- [op-iface.set_type.md](op-iface.set_type.md): Change an interface's type (`iftype`: station, monitor, ap, adhoc), as iw dev IF set type. A type change to monitor starts with no monitor flags.
- [op-link.md](op-link.md): The ops of the `link` namespace: `link.set_state`.
- [op-manifest.md](op-manifest.md): The ops of the `manifest` namespace: `manifest.get`.
- [op-monitor.capture.md](op-monitor.capture.md): Capture frames from a monitor interface into a new pcap or pcapng file until a bound is reached (a duration, a frame count or a file size; at least one is required), and return what was written with the capture report. The frames go from the kernel's ring to the file unparsed; a pcapng file names the module that captured it (rtw_api, srcversion, capture profile) in its interface block.
- [op-monitor.exchange.md](op-monitor.exchange.md): Send frames out of a monitor interface and collect what answers them: the capture of the same interface is open before the send, and every frame the match rule takes within the window after the last send comes back with its kernel receive time and its delta from the send, with whether the radio heard its own frames come back.
- [op-monitor.inject.md](op-monitor.inject.md): Send frames out of a monitor interface: every one behind a radiotap header carrying the transmit vector this driver honors (a legacy rate, an HT MCS or a VHT vector, no-ACK, a retry count), a plan of frames sent once or count times, paced or flat out, from a list of frames or a capture file; the answer counts what the kernel accepted.
- [op-monitor.profile.md](op-monitor.profile.md): The capture profile of an interface: which monitor flags the driver honors, which are active, and which radiotap fields this build always, sometimes and never delivers on receive, and honors on injection.
- [op-monitor.sample.md](op-monitor.sample.md): Read a bounded number of frames from a monitor interface and return each one's radiotap fields as parsed against the manifest, with the kernel's receive timestamp; the raw header and 802.11 bytes on request; a capture report says how the capture ended, what the kernel stored and dropped, and which engine ran.
- [op-ops.list-examples.md](op-ops.list-examples.md): The catalog's examples of `ops.list`: each call and its answer.
- [op-ops.list.md](op-ops.list.md): Every op of this catalog with its safety class, privilege and, against the loaded module and this process, available true or the reason it is not.
- [op-params.md](op-params.md): The ops of the `params` namespace: `params.read`, `params.set`.
- [op-reg.get-examples.md](op-reg.get-examples.md): The catalog's examples of `reg.get`: each call and its answer.
- [op-reg.get.md](op-reg.get.md): The regulatory domain in force, as iw reg get: the kernel's global domain (alpha2, DFS region, rules), and per adapter of this driver the domain the wiphy holds of its own (this driver registers a custom domain) and its channels as the kernel has them now (disabled, no_ir, radar, the limit flags, max TX power, DFS state), with the driver's channel plan in force (plan) when the module reports it.
- [op-reg.set-examples.md](op-reg.set-examples.md): The catalog's examples of `reg.set`: each call and its answer.
- [op-reg.set.md](op-reg.set.md): Tell the kernel the country to use, as iw reg set ALPHA2 (00 = world): a user regulatory hint, system-wide, for every wireless adapter of the machine. The kernel applies a hint asynchronously and may drop it (a code its regulatory database lacks, a hint that comes while an earlier one is not yet applied); the op sends it, waits for the global domain to change and for each adapter that reports its channel plan to take the country, then reads the domain back with the adapters' channels. The result says what the kernel has in force, not what was asked.
- [op-scan.md](op-scan.md): The ops of the `scan` namespace: `scan.results`, `scan.run`.
- [op-sta.connect.md](op-sta.connect.md): Join a network through the wpa_supplicant running on an interface of this driver: add the network (ssid, the key management of its security, the passphrase, management frame protection, optionally a BSSID and a frequency), select it, and wait for wpa_supplicant to report the outcome. The result is the station state after it (as sta.status shows it).
- [op-sta.disconnect.md](op-sta.disconnect.md): Disconnect the station wpa_supplicant runs on an interface of this driver (DISCONNECT) and remove the networks sta.connect added (REMOVE_NETWORK, by id, only those whose id_str is rtl8814au); the result is the station state after it (as sta.status shows it).
- [op-sta.status.md](op-sta.status.md): The station state wpa_supplicant reports for an interface of this driver (its STATUS over the control socket): wpa_state, the BSS (bssid, ssid, freq), the network in use (network_id, and ours when sta.connect added it), key management, the pairwise and group ciphers, and the IP address when the daemon knows one.
- [op-station.md](op-station.md): The ops of the `station` namespace: `station.list`.

## Schemas

- [schema-AdapterIdentity.md](schema-AdapterIdentity.md): An adapter of this driver: its wiphy, its USB device (null when sysfs does not show it), the version of the firmware its chip runs as the driver reports it (ethtool's driver information, fw_version; null when it reports none: the chip runs none because the adapter is down or the driver keeps it powered off while idle, the module was built before it reported the firmware, or no interface of the adapter answers ethtool), and chip_cut, null in this version: the driver does not report the chip's cut
- [schema-AdapterList.md](schema-AdapterList.md): The `AdapterList` schema of the catalog.
- [schema-AdapterRef.md](schema-AdapterRef.md): A wiphy name (phy0) or the name of any interface on the adapter.
- [schema-Alpha2.md](schema-Alpha2.md): An ISO 3166-1 alpha-2 country code in capitals, or 00 for the world domain.
- [schema-Answer.md](schema-Answer.md): One received frame the exchange took as an answer.
- [schema-ApClient.md](schema-ApClient.md): One associated client as hostapd lists it (STA-FIRST, STA-NEXT); null where the daemon reports nothing
- [schema-ApStatus.md](schema-ApStatus.md): An access point as hostapd reports it (STATUS, its first BSS) with its associated clients; null where the daemon reports nothing
- [schema-ApiVersions.md](schema-ApiVersions.md): The `ApiVersions` schema of the catalog.
- [schema-Bss.md](schema-Bss.md): one entry of the GET_SCAN dump; every field but probe_response_seen is null when the kernel did not put it, never 0. ies are the elements of the last beacon or probe response, beacon_ies those of the last beacon; hex strings
- [schema-BssStatus.md](schema-BssStatus.md): nl80211's BSS status: this interface is authenticated with, associated with, or joined to the BSS
- [schema-BssStatusResult.md](schema-BssStatusResult.md): BssStatus as a result reports it: a value the vendored uAPI names do not have reads unknown:<the kernel's number>, with a warning
- [schema-Bssid.md](schema-Bssid.md): a BSS's MAC address, colon hex
- [schema-Capabilities.md](schema-Capabilities.md): The `Capabilities` schema of the catalog.
- [schema-CaptureEngine.md](schema-CaptureEngine.md): Which capture code is installed and which ran: c_extension present, absent, or present-but-disabled (RTL8814AU_FORCE_PY=1); parser, harvest and writer say c or python. The pure-Python path gives the same results; only the cost differs.
- [schema-CaptureFile.md](schema-CaptureFile.md): The file monitor.capture wrote. frames_written == capture.frames_returned; bytes_written is the file size, headers included.
- [schema-CaptureReport.md](schema-CaptureReport.md): What the capture did (declared == delivered). kernel_stored = frames that passed the kernel filter and got a place in the ring, kernel_dropped = those that found it full (PACKET_STATISTICS, summed); accounting is exact when kernel_stored == frames_returned + frames_unread held at close, else inexact with the numbers as measured. ended: timeout ends a monitor.sample, duration and max_bytes end a monitor.capture, the rest either. snaplen: radiotap (cut behind the radiotap header), full, or the bytes stored per frame. netdev_rx_dropped_delta = frames the interface itself dropped while the capture ran (its backlog was full), which no capture socket sees: its rx_dropped counter at the end minus at the start, not a count since boot; null when the counter could not be read or went back. no_signal = returned frames whose radiotap header names no signal field (no dBm antenna signal, no per-chain one), read from its presence words alone, ampdu + unknown == frames: ampdu = those carrying an A-MPDU status (a first MPDU whose PHY status gave no bandwidth, and with rtw_mon_ampdu_reuse=1 the MPDUs matched to one), unknown = the rest. At rtw_mon_ampdu_reuse=0 unknown is mostly the later MPDUs of A-MPDUs: the hardware gives a PHY status to the first MPDU only, and the driver does not guess which A-MPDU a later one belongs to; rtw_mon_ampdu_reuse=1 is the opt-in that groups them with their first MPDU (transmitter, rate, scrambler seed) and gives them its signal. The rest of unknown came without a PHY status or decoded no signal; the header does not say which. Frames whose header is not all stored or cannot be followed are in none. Null in a stream's report, which looks at no frame.
- [schema-ChanWidth.md](schema-ChanWidth.md): nl80211's channel widths as iface.info writes a word (MHz where the name is a number); which ones an adapter offers is its own to say (adapter.capabilities bands.<band>.widths)
- [schema-ChanWidthResult.md](schema-ChanWidthResult.md): ChanWidth as a result reports it: a value the vendored uAPI names do not have reads unknown:<the kernel's number>, with a warning
- [schema-Channel.md](schema-Channel.md): The `Channel` schema of the catalog.
- [schema-Counters.md](schema-Counters.md): The `Counters` schema of the catalog.
- [schema-CrcShare.md](schema-CrcShare.md): a PHY type's CRC32 verdicts of the last tick period; null when its rows are missing
- [schema-CtrlDir.md](schema-CtrlDir.md): An absolute directory of a daemon's control sockets (its ctrl_interface), printable ASCII without spaces; the socket path stays inside the 104 bytes a unix socket address holds
- [schema-DfsRegion.md](schema-DfsRegion.md): nl80211's DFS regions
- [schema-DfsRegionResult.md](schema-DfsRegionResult.md): DfsRegion as a result reports it: a value the vendored uAPI names do not have reads unknown:<the kernel's number>, with a warning
- [schema-DfsState.md](schema-DfsState.md): nl80211's DFS states of a channel
- [schema-DfsStateResult.md](schema-DfsStateResult.md): DfsState as a result reports it: a value the vendored uAPI names do not have reads unknown:<the kernel's number>, with a warning
- [schema-Doctor.md](schema-Doctor.md): The `Doctor` schema of the catalog.
- [schema-Element.md](schema-Element.md): one information element of ies: its id, the length its header declares (null for a stray last byte), the bytes there (len, hex); len < declared_len when the bytes end first
- [schema-Envelope.md](schema-Envelope.md): what every call returns (call(), the CLI, a tool call): ok with the result, or an error; nothing else
- [schema-Epoch.md](schema-Epoch.md): what the counters count from: a changed epoch means they restarted
- [schema-ErrorEnvelope.md](schema-ErrorEnvelope.md): The `ErrorEnvelope` schema of the catalog.
- [schema-Event.md](schema-Event.md): The `Event` schema of the catalog.
- [schema-EventData.md](schema-EventData.md): What the event's message carried, per kind: a field the kernel did not send is null and its name is in the event's absent, and a field of another kind is not present at all.
- [schema-EventKind.md](schema-EventKind.md): The events of one adapter that events.watch reads: from nl80211's mlme multicast group (connect to mic_failure), its config group (iface_new, iface_del, iface_type), its regulatory group (reg_change) and rtnetlink's link group (link). Event.cmd names the command behind the kind
- [schema-EventOld.md](schema-EventOld.md): The old value of what an event changed, per kind, from the snapshot the watch read after it joined its groups and each event since: a field the watch did not know is null and named in the event's absent as old.<field>, and a field of another kind is not present at all.
- [schema-EventWatch.md](schema-EventWatch.md): The `EventWatch` schema of the catalog.
- [schema-Exchange.md](schema-Exchange.md): What one monitor.exchange call sent and heard. The frames heard are stamped by the kernel's clock for the instant it took them; the sends are stamped by the transport for the instant the kernel took each frame's bytes, waits included. These are two clocks, not corrected for drift between them: delta_ns is the honest as-measured difference from the send the pacing plan places the frame at (send k begins interval_ms*k after the first, the loop's own rule), sound for a self-echo or an exchange of tens of milliseconds, not a sub-microsecond claim about the air. The window opens at the first send and closes window_ms after the last one, on the real send stamps; stopped_at_deadline says the call's timeout_ms closed it first. A frame received inside the window whose bytes are one of the frames that was sent (the FCS the hardware appends not counted) is the interface hearing itself: counted in self_rx, never an answer. Whether a radio hears its own transmission at all is a property of the radio; it is reported, never assumed. An injected frame goes out behind the same channel access as every other frame, so nothing here is timed at SIFS.
- [schema-FcsfailActive.md](schema-FcsfailActive.md): whether the adapter's interface and its monitor vif ask for FCS-error frames now, from the module's gauges mon_fcsfail_if and mon_fcsfail_vif (nl80211 never reports monitor flags back); unknown when the module has no such gauges. The gauges report the ask, not the delivery: beside a station a monitor vif's flag delivers nothing, FCS-error frames reach a monitor interface only while it is in monitor mode
- [schema-FlagVerdict.md](schema-FlagVerdict.md): The `FlagVerdict` schema of the catalog.
- [schema-Frame.md](schema-Frame.md): One received frame. len = bytes on the interface (radiotap + 802.11, FCS included when rtap.fcs_included); cap_len = bytes stored (cap_len < len: cut on purpose, e.g. payload=false keeps the radiotap header only). rtap is null when the header does not parse, and rtap_error says why; such a frame is still returned. rtap_raw, dot11 (hex) and fcs_len only with payload=true.
- [schema-Freq.md](schema-Freq.md): MHz
- [schema-Identity.md](schema-Identity.md): The `Identity` schema of the catalog.
- [schema-IfaceDeleted.md](schema-IfaceDeleted.md): The `IfaceDeleted` schema of the catalog.
- [schema-IfaceInfo.md](schema-IfaceInfo.md): The `IfaceInfo` schema of the catalog.
- [schema-IfaceList.md](schema-IfaceList.md): The `IfaceList` schema of the catalog.
- [schema-IfaceMac.md](schema-IfaceMac.md): The `IfaceMac` schema of the catalog.
- [schema-IfaceType.md](schema-IfaceType.md): The `IfaceType` schema of the catalog.
- [schema-Ifname.md](schema-Ifname.md): The `Ifname` schema of the catalog.
- [schema-Iftype.md](schema-Iftype.md): nl80211's interface types; which ones an adapter takes is its own to say (adapter.capabilities iftypes, checked at call time)
- [schema-IftypeResult.md](schema-IftypeResult.md): Iftype as a result reports it: a value the vendored uAPI names do not have reads unknown:<the kernel's number>, with a warning
- [schema-Injection.md](schema-Injection.md): What one monitor.inject call put on the air. sent counts the frames the kernel accepted, and a frame the driver drops after accepting it (a rate it cannot send on the band, width or chain count in force, a channel-plan or stopped-interface drop) is in sent too: acceptance is all the kernel answers about a frame, and what the driver did with an accepted frame afterwards shows only in the interface's netdev statistics (/sys/class/net/IF/statistics/tx_dropped). A frame the kernel itself refused (a transmit pool that stayed full through the transport's own waits, or any other send error) is counted in errors and the loop went on to the next frame. Injection uses the regulatory domain in force. An injected ACK or other control frame goes out behind the same channel access as every other frame, so it is NOT sent at SIFS (fine for a tool that runs its own exchange, useless as an acknowledgment to a live AP). path names which transmit path the call used and qdisc_bypass whether the sending socket bypassed the qdisc.
- [schema-KeyType.md](schema-KeyType.md): nl80211's MIC key types; the MIC failure event names the key type that failed
- [schema-KeyTypeResult.md](schema-KeyTypeResult.md): KeyType as a result reports it: a value the vendored uAPI names do not have reads unknown:<the kernel's number>, with a warning
- [schema-LinkState.md](schema-LinkState.md): The `LinkState` schema of the catalog.
- [schema-MacAddress.md](schema-MacAddress.md): The `MacAddress` schema of the catalog.
- [schema-Match.md](schema-Match.md): how the loaded module's rtw_api matches this SDK's manifest
- [schema-Mbm.md](schema-Mbm.md): A power in mBm (1/100 dBm) per transmit path; what the adapter may use on a channel is that channel's max_tx_power_mbm (reg.get).
- [schema-MonitorFlag.md](schema-MonitorFlag.md): nl80211's monitor flags; which ones the loaded driver reads is its build's to say (monitor.profile flags, checked at call time)
- [schema-MonitorFlagResult.md](schema-MonitorFlagResult.md): MonitorFlag as a result reports it: a value the vendored uAPI names do not have reads unknown:<the kernel's number>, with a warning
- [schema-MonitorFlagsState.md](schema-MonitorFlagsState.md): The `MonitorFlagsState` schema of the catalog.
- [schema-MonitorProfile.md](schema-MonitorProfile.md): The `MonitorProfile` schema of the catalog.
- [schema-OkEnvelope.md](schema-OkEnvelope.md): changed and previous on write ops (changed null when the state before is unknown); dry_run and would_send on a dry run of a write op, whose result is null (nothing happened) while changed and previous say what the write would do
- [schema-OpsList.md](schema-OpsList.md): The `OpsList` schema of the catalog.
- [schema-ParamName.md](schema-ParamName.md): The `ParamName` schema of the catalog.
- [schema-ParamSet.md](schema-ParamSet.md): The `ParamSet` schema of the catalog.
- [schema-Params.md](schema-Params.md): The `Params` schema of the catalog.
- [schema-Passphrase.md](schema-Passphrase.md): text with no control characters (the SDK's guard: 1 to 8192 characters, one control command's worth, any script); the bounds that bite are the daemon's, measured in bytes, which the op checks against the security: a WPA2 passphrase is 8 to 63 bytes of it, an SAE password 1 to 8192 bytes
- [schema-PowerSave.md](schema-PowerSave.md): The `PowerSave` schema of the catalog.
- [schema-RegAdapter.md](schema-RegAdapter.md): The `RegAdapter` schema of the catalog.
- [schema-RegChannel.md](schema-RegChannel.md): The `RegChannel` schema of the catalog.
- [schema-RegDomain.md](schema-RegDomain.md): The `RegDomain` schema of the catalog.
- [schema-RegInitiator.md](schema-RegInitiator.md): nl80211's regulatory initiators: who asked for the regulatory change an event reports
- [schema-RegInitiatorResult.md](schema-RegInitiatorResult.md): RegInitiator as a result reports it: a value the vendored uAPI names do not have reads unknown:<the kernel's number>, with a warning
- [schema-RegPlan.md](schema-RegPlan.md): The `RegPlan` schema of the catalog.
- [schema-RegRule.md](schema-RegRule.md): The `RegRule` schema of the catalog.
- [schema-RegType.md](schema-RegType.md): nl80211's regulatory domain types: what kind of domain a regulatory change set
- [schema-RegTypeResult.md](schema-RegTypeResult.md): RegType as a result reports it: a value the vendored uAPI names do not have reads unknown:<the kernel's number>, with a warning
- [schema-Regulatory.md](schema-Regulatory.md): The `Regulatory` schema of the catalog.
- [schema-RegulatorySet.md](schema-RegulatorySet.md): The `RegulatorySet` schema of the catalog.
- [schema-Rtap.md](schema-Rtap.md): The radiotap fields of api/radiotap.json, parsed. A field the header did not carry is null, never 0. band and modulation come from the CHANNEL flags; rate_kbps only for CCK and OFDM rates; mcs and vht with bw (MHz) and sgi null when the header does not say. freq and band are the channel the adapter was on when the USB transfer that carried the frame completed, not the one it is on when the frame is delivered: a capture that hops channels labels each frame with the channel it was received on (a hop inside one transfer, a few milliseconds, can still mislabel a frame: the chip names no channel), and the counter rx_mon_ch_changed (counters.read) counts the frames a hop came between. A vendor namespace in the header is no error: every other key reads as without it. quality is the driver's own block (the OUI and sub-namespace of api/radiotap.json rx.vendor, which the module writes where it was loaded with rtw_mon_phy_quality=1 and an interface takes monitor frames), null when the header has none: valid is the mask of the values that were measured and every value whose bit is clear is null; snr_db is per receive path and evm_db per spatial stream, in dB, in steps of 0.5; sig_evm_db is the error vector magnitude of the signal field of a legacy OFDM frame; cfo_short_khz and cfo_tail_khz are the carrier frequency offset the receiver estimated on paths A and B, from the short training field and from the end of the frame, in kHz, in steps of 312.5 / 128. vendor lists every other vendor namespace block, null when there is none: oui as aa:bb:cc, sub_namespace, length in bytes, raw the first 64 bytes of the block as hex and truncated true when the block is longer.
- [schema-Safety.md](schema-Safety.md): The `Safety` schema of the catalog.
- [schema-Sample.md](schema-Sample.md): The `Sample` schema of the catalog.
- [schema-ScanResults.md](schema-ScanResults.md): The `ScanResults` schema of the catalog.
- [schema-ScanRun.md](schema-ScanRun.md): The `ScanRun` schema of the catalog.
- [schema-SelfRx.md](schema-SelfRx.md): Whether the radio heard the frames this call sent: frames received inside the window whose bytes are one of the frames sent (the FCS the hardware appends not counted).
- [schema-StaSecurity.md](schema-StaSecurity.md): open: key_mgmt NONE; wpa2-psk: WPA-PSK, PMF optional; sae: SAE (WPA3-Personal), PMF required; wpa2-psk+sae: both (WPA3 transition), PMF optional
- [schema-StaStatus.md](schema-StaStatus.md): A station as wpa_supplicant reports it (STATUS); null where the daemon reports nothing
- [schema-Station.md](schema-Station.md): one peer of the GET_STATION dump; every field but mac is null when the driver did not fill it (its STA_INFO attribute is absent), never 0
- [schema-Stations.md](schema-Stations.md): The `Stations` schema of the catalog.
- [schema-Telemetry.md](schema-Telemetry.md): The `Telemetry` schema of the catalog.
- [schema-TxPower.md](schema-TxPower.md): The `TxPower` schema of the catalog.
- [schema-TxPowerMode.md](schema-TxPowerMode.md): nl80211's TX power settings (iw's auto, limit, fixed)
- [schema-TxPowerModeResult.md](schema-TxPowerModeResult.md): TxPowerMode as a result reports it: a value the vendored uAPI names do not have reads unknown:<the kernel's number>, with a warning
