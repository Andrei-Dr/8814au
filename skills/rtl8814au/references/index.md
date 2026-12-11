<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
<!-- Generated from api/openrpc.json by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->
# rtl8814au references

Every reference file of the rtl8814au skill, with its one-line description.

Parent skill: rtl8814au

## ops/

- [ops/adapter.capabilities.md](ops/adapter.capabilities.md): What the loaded module tells cfg80211 about one adapter (split wiphy dump): interface types, commands, ciphers, feature flags, bands and channels, combinations, limits.
- [ops/adapter.list.md](ops/adapter.list.md): The wiphys bound to this driver, each with its interfaces; wiphys of other drivers are counted, not described.
- [ops/counters.md](ops/counters.md): The ops of the `counters` namespace: `counters.read`.
- [ops/driver.doctor.md](ops/driver.doctor.md): What this process can do here: its capabilities, the module, the pyroute2 in use, and for each op whether it may run or why not.
- [ops/driver.identity.md](ops/driver.identity.md): Which module is loaded and which manifest it was built from: version, srcversion, rtw_api, kernel release, and per adapter its USB identity.
- [ops/iface.add_monitor.md](ops/iface.add_monitor.md): Add a monitor vif on an adapter, as iw dev IF interface add NAME type monitor [flags]. One more vif than the driver takes per adapter (api/nl80211.json monitor_vif) is busy: refused before sending on a module this manifest describes, by the kernel on any other.
- [ops/iface.del.md](ops/iface.del.md): Delete a virtual interface (a monitor vif), as iw dev IF del. Deleting one that is not there reports changed false.
- [ops/iface.info.md](ops/iface.info.md): One interface: type, MAC, operating frequency and width, TX power level, link state.
- [ops/iface.list.md](ops/iface.list.md): The network interfaces of this driver's adapters: name, index, wiphy, type, MAC.
- [ops/iface.set_channel.md](ops/iface.set_channel.md): Tune a monitor interface: frequency in MHz, width in MHz and, where the frequency alone does not say it, the center frequency; the frequencies and widths this adapter offers now are in adapter.capabilities, and any other is refused before sending with invalid_argument (a channel the regulatory domain disables too, as the kernel would answer EINVAL). The result is the channel read back from the driver.
- [ops/iface.set_monitor_flags.md](ops/iface.set_monitor_flags.md): Set the monitor flags of a monitor interface, as iw dev IF set monitor FLAGS: the flags given replace the old ones ([] clears them). v1 offers fcsfail only, the one flag this driver reads; it is refused (nothing sent) on a module that does not read it, and so is any request on the monitor vif of such a module (its driver would apply it to the adapter's interface). On a module that reads no flag, [] is already in force: nothing is sent (the driver would re-open the interface for it).
- [ops/iface.set_txpower.md](ops/iface.set_txpower.md): Set the TX power, as iw dev IF set txpower auto \| limit MBM \| fixed MBM, in nl80211's words: automatic = the power the calibration, the power-by-rate table and the driver's default offset give each rate; limited = the same, no rate above mbm; fixed = every rate at mbm. The power is per transmit path, in mBm (1/100 dBm). This driver keeps one power per adapter (scope adapter): every interface of the adapter changes. The result reads back the power in force (tx_power_mbm, as iface.info shows it), never echoes the request.
- [ops/iface.set_type.md](ops/iface.set_type.md): Change an interface's type (station, monitor, ap, adhoc), as iw dev IF set type. A type change to monitor starts with no monitor flags.
- [ops/link.md](ops/link.md): The ops of the `link` namespace: `link.set_state`.
- [ops/manifest.md](ops/manifest.md): The ops of the `manifest` namespace: `manifest.get`.
- [ops/monitor.capture.md](ops/monitor.capture.md): Capture frames from a monitor interface into a new pcap or pcapng file until a bound is reached (a duration, a frame count or a file size; at least one is required), and return what was written with the capture report. The frames go from the kernel's ring to the file unparsed; a pcapng file names the module that captured it (rtw_api, srcversion, capture profile) in its interface block.
- [ops/monitor.profile.md](ops/monitor.profile.md): The capture profile of an interface: which monitor flags the driver honors, which are active, and which radiotap fields this build always, sometimes and never delivers on receive, and honors on injection.
- [ops/monitor.sample.md](ops/monitor.sample.md): Read a bounded number of frames from a monitor interface and return each one's radiotap fields as parsed against the manifest, with the kernel's receive timestamp; the raw header and 802.11 bytes on request; a capture report says how the capture ended, what the kernel stored and dropped, and which engine ran.
- [ops/ops.md](ops/ops.md): The ops of the `ops` namespace: `ops.list`.
- [ops/params.md](ops/params.md): The ops of the `params` namespace: `params.read`, `params.set`.
- [ops/reg.get-examples.md](ops/reg.get-examples.md): The catalog's examples of `reg.get`: each call and its answer.
- [ops/reg.get.md](ops/reg.get.md): The regulatory domain in force, as iw reg get: the kernel's global domain (alpha2, DFS region, rules), and per adapter of this driver the domain the wiphy holds of its own (this driver registers a custom domain) and its channels as the kernel has them now (disabled, no_ir, radar, the limit flags, max TX power, DFS state), with the driver's channel plan in force (plan) when the module reports it.
- [ops/reg.set-examples.md](ops/reg.set-examples.md): The catalog's examples of `reg.set`: each call and its answer.
- [ops/reg.set.md](ops/reg.set.md): Tell the kernel the country to use, as iw reg set ALPHA2 (00 = world): a user regulatory hint, system-wide, for every wireless adapter of the machine. The kernel applies a hint asynchronously and may drop it (a code its regulatory database lacks, a hint that comes while an earlier one is not yet applied); the op sends it, waits for the global domain to change and for each adapter that reports its channel plan to take the country, then reads the domain back with the adapters' channels. The result says what the kernel has in force, not what was asked.

## schemas/

- [schemas/AdapterIdentity.md](schemas/AdapterIdentity.md): An adapter of this driver: its wiphy, its USB device (null when sysfs does not show it), and firmware and chip_cut, null in this version: the driver reports neither through drvinfo or the wiphy
- [schemas/AdapterList.md](schemas/AdapterList.md): The `AdapterList` schema of the catalog.
- [schemas/AdapterRef.md](schemas/AdapterRef.md): A wiphy name (phy0) or the name of any interface on the adapter.
- [schemas/Alpha2.md](schemas/Alpha2.md): An ISO 3166-1 alpha-2 country code in capitals, or 00 for the world domain.
- [schemas/ApiVersions.md](schemas/ApiVersions.md): The `ApiVersions` schema of the catalog.
- [schemas/Capabilities.md](schemas/Capabilities.md): The `Capabilities` schema of the catalog.
- [schemas/CaptureEngine.md](schemas/CaptureEngine.md): Which capture code is installed and which ran: c_extension present, absent, or present-but-disabled (RTL8814AU_FORCE_PY=1); parser, harvest and writer say c or python. The pure-Python path gives the same results; only the cost differs.
- [schemas/CaptureFile.md](schemas/CaptureFile.md): The file monitor.capture wrote. frames_written == capture.frames_returned; bytes_written is the file size, headers included.
- [schemas/CaptureReport.md](schemas/CaptureReport.md): What the capture did (declared == delivered). kernel_stored = frames that passed the kernel filter and got a place in the ring, kernel_dropped = those that found it full (PACKET_STATISTICS, summed); accounting is exact when kernel_stored == frames_returned + frames_unread held at close, else inexact with the numbers as measured. ended: timeout ends a monitor.sample, duration and max_bytes end a monitor.capture, the rest either. snaplen: radiotap (cut behind the radiotap header), full, or the bytes stored per frame.
- [schemas/ChanWidth.md](schemas/ChanWidth.md): nl80211's channel widths as iface.info writes a word (MHz where the name is a number); which ones an adapter offers is its own to say (adapter.capabilities bands.<band>.widths)
- [schemas/ChanWidthResult.md](schemas/ChanWidthResult.md): ChanWidth as a result reports it: a value the vendored uAPI names do not have reads unknown:<the kernel's number>, with a warning
- [schemas/Channel.md](schemas/Channel.md): The `Channel` schema of the catalog.
- [schemas/Counters.md](schemas/Counters.md): The `Counters` schema of the catalog.
- [schemas/DfsRegion.md](schemas/DfsRegion.md): nl80211's DFS regions
- [schemas/DfsRegionResult.md](schemas/DfsRegionResult.md): DfsRegion as a result reports it: a value the vendored uAPI names do not have reads unknown:<the kernel's number>, with a warning
- [schemas/DfsState.md](schemas/DfsState.md): nl80211's DFS states of a channel
- [schemas/DfsStateResult.md](schemas/DfsStateResult.md): DfsState as a result reports it: a value the vendored uAPI names do not have reads unknown:<the kernel's number>, with a warning
- [schemas/Doctor.md](schemas/Doctor.md): The `Doctor` schema of the catalog.
- [schemas/Envelope.md](schemas/Envelope.md): what every call returns (call(), the CLI, a tool call): ok with the result, or an error; nothing else
- [schemas/ErrorEnvelope.md](schemas/ErrorEnvelope.md): The `ErrorEnvelope` schema of the catalog.
- [schemas/FcsfailActive.md](schemas/FcsfailActive.md): whether the adapter's interface and its monitor vif receive FCS-error frames now, from the module's gauges mon_fcsfail_if and mon_fcsfail_vif (nl80211 never reports monitor flags back); unknown when the module has no such gauges
- [schemas/FlagVerdict.md](schemas/FlagVerdict.md): The `FlagVerdict` schema of the catalog.
- [schemas/Frame.md](schemas/Frame.md): One received frame. len = bytes on the interface (radiotap + 802.11, FCS included when rtap.fcs_included); cap_len = bytes stored (cap_len < len: cut on purpose, e.g. payload=false keeps the radiotap header only). rtap is null when the header does not parse, and rtap_error says why; such a frame is still returned. rtap_raw, dot11 (hex) and fcs_len only with payload=true.
- [schemas/Freq.md](schemas/Freq.md): MHz
- [schemas/Identity.md](schemas/Identity.md): The `Identity` schema of the catalog.
- [schemas/IfaceDeleted.md](schemas/IfaceDeleted.md): The `IfaceDeleted` schema of the catalog.
- [schemas/IfaceInfo.md](schemas/IfaceInfo.md): The `IfaceInfo` schema of the catalog.
- [schemas/IfaceList.md](schemas/IfaceList.md): The `IfaceList` schema of the catalog.
- [schemas/IfaceType.md](schemas/IfaceType.md): The `IfaceType` schema of the catalog.
- [schemas/Ifname.md](schemas/Ifname.md): The `Ifname` schema of the catalog.
- [schemas/Iftype.md](schemas/Iftype.md): nl80211's interface types; which ones an adapter takes is its own to say (adapter.capabilities iftypes, checked at call time)
- [schemas/IftypeResult.md](schemas/IftypeResult.md): Iftype as a result reports it: a value the vendored uAPI names do not have reads unknown:<the kernel's number>, with a warning
- [schemas/LinkState.md](schemas/LinkState.md): The `LinkState` schema of the catalog.
- [schemas/Match.md](schemas/Match.md): how the loaded module's rtw_api matches this SDK's manifest
- [schemas/Mbm.md](schemas/Mbm.md): A power in mBm (1/100 dBm) per transmit path; what the adapter may use on a channel is that channel's max_tx_power_mbm (reg.get).
- [schemas/MonitorFlag.md](schemas/MonitorFlag.md): nl80211's monitor flags; which ones the loaded driver reads is its build's to say (monitor.profile flags, checked at call time)
- [schemas/MonitorFlagResult.md](schemas/MonitorFlagResult.md): MonitorFlag as a result reports it: a value the vendored uAPI names do not have reads unknown:<the kernel's number>, with a warning
- [schemas/MonitorFlagsState.md](schemas/MonitorFlagsState.md): The `MonitorFlagsState` schema of the catalog.
- [schemas/MonitorProfile.md](schemas/MonitorProfile.md): The `MonitorProfile` schema of the catalog.
- [schemas/OkEnvelope.md](schemas/OkEnvelope.md): changed and previous on write ops (changed null when the state before is unknown); dry_run and would_send on a dry run of a write op, whose result is null (nothing happened) while changed and previous say what the write would do
- [schemas/OpsList.md](schemas/OpsList.md): The `OpsList` schema of the catalog.
- [schemas/ParamName.md](schemas/ParamName.md): The `ParamName` schema of the catalog.
- [schemas/ParamSet.md](schemas/ParamSet.md): The `ParamSet` schema of the catalog.
- [schemas/Params.md](schemas/Params.md): The `Params` schema of the catalog.
- [schemas/RegAdapter.md](schemas/RegAdapter.md): The `RegAdapter` schema of the catalog.
- [schemas/RegChannel.md](schemas/RegChannel.md): The `RegChannel` schema of the catalog.
- [schemas/RegDomain.md](schemas/RegDomain.md): The `RegDomain` schema of the catalog.
- [schemas/RegPlan.md](schemas/RegPlan.md): The `RegPlan` schema of the catalog.
- [schemas/RegRule.md](schemas/RegRule.md): The `RegRule` schema of the catalog.
- [schemas/Regulatory.md](schemas/Regulatory.md): The `Regulatory` schema of the catalog.
- [schemas/RegulatorySet.md](schemas/RegulatorySet.md): The `RegulatorySet` schema of the catalog.
- [schemas/Rtap.md](schemas/Rtap.md): The radiotap fields of api/radiotap.json, parsed. A field the header did not carry is null, never 0. band and modulation come from the CHANNEL flags; rate_kbps only for CCK and OFDM rates; mcs and vht with bw (MHz) and sgi null when the header does not say.
- [schemas/Safety.md](schemas/Safety.md): The `Safety` schema of the catalog.
- [schemas/Sample.md](schemas/Sample.md): The `Sample` schema of the catalog.
- [schemas/TxPower.md](schemas/TxPower.md): The `TxPower` schema of the catalog.
- [schemas/TxPowerMode.md](schemas/TxPowerMode.md): nl80211's TX power settings (iw's auto, limit, fixed)
- [schemas/TxPowerModeResult.md](schemas/TxPowerModeResult.md): TxPowerMode as a result reports it: a value the vendored uAPI names do not have reads unknown:<the kernel's number>, with a warning
