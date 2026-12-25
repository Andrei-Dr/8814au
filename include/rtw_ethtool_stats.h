/* SPDX-License-Identifier: GPL-2.0 */
/*
 * ethtool -S: every statistic of an interface, one row each, in the order
 * ethtool prints them.
 *
 * This table is the only place a statistic's name is written. The string
 * list, the place of each value and the code that reads the values are
 * expansions of it (os_dep/linux/os_intfs.c), and so are enum
 * rtw_rx_drop_reason and struct rtw_rx_urb_stats (rtw_recv.h): a name, its
 * place, its value and the counter behind it cannot come apart.
 *
 * The file has no include guard. It is included once per use, with RTW_STAT
 * defined to what the user wants of a row, and it undefines the row macros
 * at its end:
 *
 *   RTW_STAT(name, kind, scope, unit, domain, value)
 *
 *   name    the string ethtool shows: a-z, 0-9 and _, at most 31 characters
 *   kind    counter    a running total
 *           gauge      the state at the time of the read
 *           threshold  a limit a gauge is compared with
 *   scope   interface  of the interface that is asked: counted on the
 *                      interface the packet or the event belonged to
 *           primary    of the adapter, on its first interface: counted, or
 *                      part of it, where a received packet has no interface
 *                      yet (the walk of a USB transfer, a firmware report).
 *                      Any other interface of the adapter reports only what
 *                      was counted once the packet was its own, for most of
 *                      these rows nothing; the sum over the interfaces is
 *                      the adapter's count
 *           device     of the adapter as a whole: each of its interfaces
 *                      reports the same value
 *   unit    what one count is: frames, MPDUs, PPDUs (one transmission on
 *           the air, which carries one frame or an A-MPDU of several MPDUs),
 *           events, transfers (bulk-in USB transfers), URBs, stations, flag
 *           (0 or 1), index (a step on a scale), state (the number of a
 *           state), code (a number that stands for a name; the row says
 *           which), ns and ms (nanoseconds and milliseconds of a stated
 *           clock), khz (kilohertz)
 *   domain  where the cause lies, in one word. A count of something the
 *           driver did goes where its trigger lies (a keep-alive because a
 *           flow went silent: air). What is in force by a choice, the
 *           user's or the driver's own rule, with no one event behind it,
 *           is policy.
 *           air       what was received is damaged or incomplete, or what
 *                     the channel and the peers did or did not do
 *           usb       the bus: a transfer, or how packets are laid out in it
 *           host      memory, queues and the life cycle of the driver
 *           firmware  the chip and its firmware are the cause (a report
 *                     that is wrong or did not come, what the chip attached
 *                     to a frame), or the count is of the driver's exchange
 *                     with the firmware; never what the firmware merely
 *                     counted of the air
 *           policy    a rule refused something that arrived or was to be
 *                     sent whole, or it is a setting in force
 *   value   the expression the read assigns, over the locals of
 *           rtw_ethtool_get_stats()
 *
 * Three kinds of row leave out what the rest of them fixes, because a
 * second list comes from them: RTW_STAT_RX_DROP and RTW_STAT_RX_SKIP (the
 * reasons a received packet did not reach the stack: rx_drop_<name> and
 * rx_skip_<name>, whose numbers are enum rtw_rx_drop_reason; each says its
 * scope, interface or primary, by where it is counted) and RTW_STAT_RX_URB
 * (rx_urb_<name>, whose counters are the fields of struct rtw_rx_urb_stats).
 * A user that does not define them gets them as RTW_STAT rows, by the three
 * definitions below.
 *
 * The comment at the end of a row says what the statistic is. Tools read
 * this file as text, without a preprocessor: a row and its comment stay on
 * one line, the options a row depends on are #ifdef lines around it, and
 * the words of a column are the ones defined below. tools/ethtool-stats-test
 * holds that.
 */
#ifndef RTW_RECV_STAT_OPTIONS_DECIDED
#error "rtw_recv.h first, up to where it has decided CONFIG_RTW_RX_URB_RECOVERY and CONFIG_RTW_RX_AGG_ADAPTIVE: rows of this table depend on both"
#endif

/* the words of each column; a row with any other word does not compile */
#define RTW_STAT_KIND_counter 1
#define RTW_STAT_KIND_gauge 1
#define RTW_STAT_KIND_threshold 1
#define RTW_STAT_SCOPE_interface 1
#define RTW_STAT_SCOPE_primary 1
#define RTW_STAT_SCOPE_device 1
#define RTW_STAT_UNIT_frames 1
#define RTW_STAT_UNIT_MPDUs 1
#define RTW_STAT_UNIT_PPDUs 1
#define RTW_STAT_UNIT_events 1
#define RTW_STAT_UNIT_transfers 1
#define RTW_STAT_UNIT_URBs 1
#define RTW_STAT_UNIT_stations 1
#define RTW_STAT_UNIT_flag 1
#define RTW_STAT_UNIT_index 1
#define RTW_STAT_UNIT_state 1
#define RTW_STAT_UNIT_code 1
#define RTW_STAT_UNIT_ns 1
#define RTW_STAT_UNIT_ms 1
#define RTW_STAT_UNIT_khz 1
#define RTW_STAT_DOMAIN_air 1
#define RTW_STAT_DOMAIN_usb 1
#define RTW_STAT_DOMAIN_host 1
#define RTW_STAT_DOMAIN_firmware 1
#define RTW_STAT_DOMAIN_policy 1

#ifndef RTW_STAT_RX_DROP
#define RTW_STAT_RX_DROP(id, name, scope, unit, domain) RTW_STAT(rx_drop_##name, counter, scope, unit, domain, rtw_rx_drop_read(rx, RTW_RX_DROP_##id))
#endif
#ifndef RTW_STAT_RX_SKIP
#define RTW_STAT_RX_SKIP(id, name, scope, unit, domain) RTW_STAT(rx_skip_##name, counter, scope, unit, domain, rtw_rx_drop_read(rx, RTW_RX_SKIP_##id))
#endif
#ifndef RTW_STAT_RX_URB
#define RTW_STAT_RX_URB(name, unit, domain) RTW_STAT(rx_urb_##name, counter, device, unit, domain, ATOMIC_READ(&dev_rx->rx_urb_stats.name))
#endif

/*
 * RTW_STAT_SIGNED(name, kind, scope, unit, domain, value): an RTW_STAT whose
 * value is signed. ethtool carries every value in a u64, so a negative one
 * arrives as its two's complement; the fact that a row is signed is in the
 * manifest (api/counters.json, "signed": true) and a reader converts back.
 * A consumer that does not define it gets it as its RTW_STAT: the read
 * itself changes nothing, only what the tools record.
 */
#ifndef RTW_STAT_SIGNED
#define RTW_STAT_SIGNED(name, kind, scope, unit, domain, value) RTW_STAT(name, kind, scope, unit, domain, value)
#endif

/*
 * Why a received packet did not reach the stack (rtw_recv.h says what a
 * reason is). The drop reasons first: they add up to the driver's share of
 * the interface's rx_dropped. Then the skip reasons.
 *
 * A reason the walk of a USB transfer counts (hal/rtl8814a/usb/usb_ops_linux.c)
 * and a reason of a firmware report are counted on the adapter whose walk
 * it is, its first interface, before any packet has an interface: scope
 * primary. tools/ethtool-stats-test holds the scope of every reason to where
 * the source counts it.
 */
RTW_STAT_RX_DROP(AGG_CHAIN, agg_chain, primary, transfers, usb)	/* USB aggregate: lengths do not add up, rest of the transfer lost */
RTW_STAT_RX_DROP(DESC_DRVINFO, desc_drvinfo, primary, frames, usb)	/* RX descriptor: driver info neither absent nor a PHY status */
RTW_STAT_RX_DROP(DESC_LEN, desc_len, primary, frames, usb)	/* RX descriptor: longer than any MPDU */
RTW_STAT_RX_DROP(DESC_RATE, desc_rate, primary, frames, usb)	/* RX descriptor: unknown rate code */
RTW_STAT_RX_DROP(DESC_PHYST, desc_physt, primary, frames, usb)	/* RX descriptor: PHY status flagged without driver info */
RTW_STAT_RX_DROP(RUNT, runt, primary, frames, air)	/* shorter than an ACK; also a packet the walk gave up for a cause that has no reason of its own */
RTW_STAT_RX_DROP(NO_RECVFRAME, no_recvframe, primary, frames, host)	/* recv_frame pool empty */
RTW_STAT_RX_DROP(NO_SKB, no_skb, primary, frames, host)	/* no skb for the frame: in the walk of a transfer; later, for a subframe of an A-MSDU or at the hand-over to the stack, on the frame's interface */
RTW_STAT_RX_DROP(HDR_SHORT, hdr_short, interface, frames, air)	/* shorter than the 802.11 header of its type */
RTW_STAT_RX_DROP(MGMT_FRAG, mgmt_frag, interface, frames, policy)	/* fragmented management frame */
RTW_STAT_RX_DROP(MGMT_SHORT, mgmt_short, interface, frames, air)	/* management frame shorter than its fixed fields */
RTW_STAT_RX_DROP(DATA_SHORT, data_short, interface, frames, air)	/* data frame shorter than its header, IV and ICV */
RTW_STAT_RX_DROP(GROUP_TA, group_ta, interface, frames, policy)	/* management or data frame from a group address, which no station sends from: forged */
RTW_STAT_RX_DROP(DEFRAG, defrag, interface, frames, air)	/* MSDU lost in reassembly; also a fragment to a group address, which the receive rules refuse */
RTW_STAT_RX_DROP(AMSDU, amsdu, interface, frames, policy)	/* A-MSDU that cannot be one: group address, WEP or TKIP, subframes that do not add up or are addressed to an LLC header */
RTW_STAT_RX_DROP(NO_KEY, no_key, interface, frames, policy)	/* protected, on a link without a cipher, or unicast while its station's pairwise key is not in place */
RTW_STAT_RX_DROP(KEYID, keyid, interface, frames, policy)	/* unicast CCMP or TKIP that names a key ID other than 0, the only one a pairwise key is installed under */
RTW_STAT_RX_DROP(PORT, port, interface, frames, policy)	/* not EAPOL, and the 802.1X port of its transmitter is closed */
RTW_STAT_RX_DROP(PLAINTEXT, plaintext, interface, frames, policy)	/* unprotected data on a link with a key */
RTW_STAT_RX_DROP(EAPOL_DA, eapol_da, interface, frames, policy)	/* EAPOL addressed to someone else */
RTW_STAT_RX_DROP(REPLAY, replay, interface, frames, policy)	/* packet number not above the last one its key accepted */
RTW_STAT_RX_DROP(REKEY, rekey, interface, frames, policy)	/* arrived while its key was being replaced, or a TKIP frame with a wrong MIC while a replacement of its key waits */
RTW_STAT_RX_DROP(ASSOC_END, assoc_end, interface, frames, policy)	/* its association ended on the way: waited in a reorder queue, a fragment to be queued, its TKIP MIC was to be checked, or software decrypted it */
RTW_STAT_RX_DROP(MON_RADIOTAP, mon_radiotap, interface, frames, host)	/* monitor: no room for the radiotap header */
RTW_STAT_RX_DROP(MON_STOPPED, mon_stopped, interface, frames, host)	/* monitor: driver stopping */
RTW_STAT_RX_SKIP(SEQ_GAP, seq_gap, interface, MPDUs, air)	/* sequence numbers skipped by the reorder window */
RTW_STAT_RX_SKIP(CRC_ERR, crc_err, primary, frames, air)	/* FCS error, not asked for: dropped in the walk of a transfer; in monitor mode, at the hand-over, on the interface that did not ask */
RTW_STAT_RX_SKIP(ICV_ERR, icv_err, primary, frames, policy)	/* ICV error, not asked for: the frame passed its FCS, so the MAC tried a key that is not the frame's */
RTW_STAT_RX_SKIP(DECRYPT, decrypt, interface, frames, policy)	/* software decryption failed: integrity check, or no key for the frame */
RTW_STAT_RX_SKIP(C2H_DESC, c2h_desc, primary, events, firmware)	/* firmware report with a bad descriptor */
RTW_STAT_RX_SKIP(C2H_LEN, c2h_len, primary, events, firmware)	/* firmware report shorter than the fields of its ID */
RTW_STAT_RX_SKIP(C2H_QUEUE, c2h_queue, primary, events, host)	/* firmware report dropped: too many wait for the command thread, or no memory */

#ifdef CONFIG_RTW_RX_URB_RECOVERY
/*
 * The bulk-in URB slots: one counter per way a slot leaves the normal
 * submit and complete cycle (rtw_recv.h), then four gauges. The URBs belong
 * to the primary adapter; every interface reports them.
 */
RTW_STAT_RX_URB(submit_err, events, usb)	/* usb_submit_urb failed: slot parked for retry */
RTW_STAT_RX_URB(alloc_err, events, host)	/* no RX buffer: slot parked for retry */
RTW_STAT_RX_URB(retried, events, usb)	/* parked slot resubmitted by the retry work */
RTW_STAT_RX_URB(err_transient, events, usb)	/* completion error, slot resubmitted */
RTW_STAT_RX_URB(err_overflow, events, usb)	/* -EOVERFLOW completion, slot resubmitted */
RTW_STAT_RX_URB(err_backoff, events, usb)	/* error past the budget: slot parked with backoff */
RTW_STAT_RX_URB(bad_len, transfers, usb)	/* completed with an impossible length */
RTW_STAT_RX_URB(buf_full, transfers, usb)	/* completed with the buffer full: a longer transfer goes on in the next one */
RTW_STAT_RX_URB(after_full, transfers, usb)	/* completed behind a full one with bytes of packets in it: not walked, they are lost */
RTW_STAT_RX_URB(bad_head, transfers, usb)	/* walked, and the first RX descriptor is none: not the start of a packet */
RTW_STAT_RX_URB(halt, events, usb)	/* -EPIPE: endpoint stalled, halt cleared */
RTW_STAT_RX_URB(halt_clear_err, events, usb)	/* usb_clear_halt failed */
RTW_STAT_RX_URB(unlinked, events, usb)	/* unlink or device gone: parked at the slowest retry */
RTW_STAT_RX_URB(busy, events, usb)	/* submit found the URB still in flight */
RTW_STAT_RX_URB(cannot_rx, events, host)	/* completion or submit while RX is stopped: slot idle */
RTW_STAT_RX_URB(skbq_drop, transfers, host)	/* aggregate dropped: rx_skb_queue at its bound */
RTW_STAT(rx_urb_in_flight, gauge, device, URBs, usb, max(ATOMIC_READ(&dev_rx->rx_pending_cnt) - 1, 0))	/* bulk-in URBs submitted and not yet completed */
RTW_STAT(rx_urb_parked, gauge, device, URBs, usb, usb_rx_urb_parked(GET_PRIMARY_ADAPTER(self)))	/* slots waiting to be resubmitted */
RTW_STAT(rx_skbq_len, gauge, device, transfers, host, skb_queue_len(&dev_rx->rx_skb_queue))	/* filled buffers waiting for the RX walk */
RTW_STAT(rx_skbq_hwm, gauge, device, transfers, host, dev_rx->rx_urb_stats.skbq_hwm)	/* the most filled buffers that ever waited for the RX walk */
RTW_STAT(rx_urb_gap_ns_max, gauge, device, ns, usb, gap.max)	/* monitor, rtw_mon_rx_stamp=1: the largest time between the completions of two bulk-in transfers in a row that were dated, host clock, ns, since the last write of that parameter: how late the time of a frame can be, to within the time a transfer takes on the bus; 0 while no two were dated */
RTW_STAT(rx_urb_gap_ns_mean, gauge, device, ns, usb, rtw_rx_stamp_gap_mean(&gap))	/* monitor, rtw_mon_rx_stamp=1: the mean of those times, ns; 0 while no two were dated */
#endif

#ifdef CONFIG_PROC_DEBUG
/* a debug build's count of frames by PHY status and shift (rtl8814a_rxparse.h) */
RTW_STAT(rx_physt, counter, device, frames, firmware, dev_rx->rx_physt_stat.physt)	/* frames with a PHY status */
RTW_STAT(rx_shift, counter, device, frames, firmware, dev_rx->rx_physt_stat.shift)	/* frames with a nonzero shift */
RTW_STAT(rx_physt_shift, counter, device, frames, firmware, dev_rx->rx_physt_stat.physt_shift)	/* frames with both: where their PHY status lies is the open question */
#endif

/* the link liveness counters of the interface, and the RF calibrations of the device */
RTW_STAT(sta_tim_wake, counter, interface, events, air, self->mlmeextpriv.tim_wake_cnt)	/* TIM answers due: the AP held frames for us while awake */
RTW_STAT(sta_flow_wake, counter, interface, events, air, self->mlmeextpriv.flow_wake_cnt)	/* keep-alives due because a flow toward us went silent */
RTW_STAT(rfk_away, counter, device, events, policy, adapter_to_rfctl(self)->rfk_away_cnt)	/* RF calibrations while linked for which the driver told the AP it was away, and back */
RTW_STAT(sec_reset_stale, counter, interface, events, host, self->sec_reset_stale)	/* security-state resets, queued by a disconnect, that found a newer connect's settings in place and left them */

/* the firmware's TX reports over this interface's stations (rtw_adapter_tx_report()): what the peers did is air, the exchange of the reports is firmware */
RTW_STAT(tx_acked, counter, interface, frames, air, tx_rpt.ok)	/* frames a peer acknowledged */
RTW_STAT(tx_retries, counter, interface, frames, air, tx_rpt.retry)	/* retransmissions */
RTW_STAT(tx_failed, counter, interface, frames, air, tx_rpt.fail)	/* frames given up on */
RTW_STAT(tx_report_requests, counter, device, events, firmware, tx_rpt_requests)	/* requests handed to the firmware of the device */
RTW_STAT(tx_report_timeouts, counter, device, events, firmware, tx_rpt_timeouts)	/* of those, the ones whose reports did not all come */

/* the start of the firmware's rate adaptation for a peer (rtw_phydm_ra_registed()) */
RTW_STAT(ra_reg_rssi_unknown, counter, device, events, host, ATOMIC_READ(&GET_HAL_DATA(self)->ra_reg_rssi_unknown))	/* registrations of a peer none of whose frames was measured yet: it starts at level 1, not at the level of its signal */
/*
 * The firmware commands (H2C) of the device since it was probed: every one
 * the driver hands the firmware's mailbox (rate masks, RSSI, media status,
 * TX report requests, power save, beacon and keep-alive control), as sent or
 * under the reason it was dropped. A dropped command is not tried again. The
 * wait is the poll for a free mailbox, under the command mutex every other
 * command waits on.
 */
RTW_STAT(h2c_sent, counter, device, events, firmware, atomic64_read(&adapter_to_dvobj(self)->h2c_stat.sent))	/* commands written to a mailbox; the writes' USB status is not checked, so a command whose mailbox write failed counts here too */
RTW_STAT(h2c_drop_busy, counter, device, events, firmware, atomic64_read(&adapter_to_dvobj(self)->h2c_stat.drop_busy))	/* dropped: the mailbox was still full after its poll */
RTW_STAT(h2c_drop_notready, counter, device, events, firmware, atomic64_read(&adapter_to_dvobj(self)->h2c_stat.drop_notready))	/* dropped: the firmware was not ready (not yet downloaded, or stopped) */
RTW_STAT(h2c_drop_len, counter, device, events, host, atomic64_read(&adapter_to_dvobj(self)->h2c_stat.drop_len))	/* dropped: no buffer, or longer than a mailbox takes */
RTW_STAT(h2c_drop_removed, counter, device, events, usb, atomic64_read(&adapter_to_dvobj(self)->h2c_stat.drop_removed))	/* dropped: the device was gone */
RTW_STAT(h2c_drop_ra, counter, device, events, firmware, atomic64_read(&adapter_to_dvobj(self)->h2c_stat.drop_ra))	/* of the drops, the rate mask commands (0x40, 0x46) */
RTW_STAT(h2c_drop_rssi, counter, device, events, firmware, atomic64_read(&adapter_to_dvobj(self)->h2c_stat.drop_rssi))	/* of the drops, the RSSI updates (0x42) */
RTW_STAT(h2c_drop_txrpt, counter, device, events, firmware, atomic64_read(&adapter_to_dvobj(self)->h2c_stat.drop_txrpt))	/* of the drops, the TX report requests (0x43) */
RTW_STAT(h2c_wait_ns_total, counter, device, ns, firmware, atomic64_read(&adapter_to_dvobj(self)->h2c_stat.wait_ns_total))	/* ns of CLOCK_MONOTONIC polling for a free mailbox: over h2c_sent plus h2c_drop_busy, the mean */
RTW_STAT(h2c_wait_ns_max, gauge, device, ns, firmware, atomic64_read(&adapter_to_dvobj(self)->h2c_stat.wait_ns_max))	/* the longest such poll, ns */

#ifdef CONFIG_RTW_RX_AGG_ADAPTIVE
/* the adaptive RX aggregation of the device (rtw_rx_agg.h) */
RTW_STAT(rx_agg_xfers, counter, device, transfers, usb, dev_rx->rx_agg.xfers)	/* bulk-in transfers that carried data */
RTW_STAT(rx_agg_full, counter, device, transfers, usb, dev_rx->rx_agg.full)	/* of those, closed by the aggregation size threshold */
RTW_STAT(rx_agg_state, gauge, device, state, policy, dev_rx->rx_agg.ctl.state)	/* enum rtw_rx_agg_state: 0 fixed setting, 1 idle */
RTW_STAT(rx_agg_switches, counter, device, events, policy, dev_rx->rx_agg.ctl.switches)	/* changes of the aggregation setting at run time */
#endif

/* the transmit side of a key hand-over (rtw_tx_key.h) */
RTW_STAT(tx_drop_rekey, counter, interface, frames, policy, ATOMIC_READ(&tx->tx_drop_rekey))	/* data frames refused while the frames of a key being replaced or removed left */
RTW_STAT(tx_drop_key_stale, counter, interface, frames, policy, ATOMIC_READ(&tx->tx_drop_key_stale))	/* frames marked for the MAC whose key had left the security CAM */
RTW_STAT(tx_key_drain_timeout, counter, interface, events, host, ATOMIC_READ(&tx->tx_key_drain_timeout))	/* hand-overs, clears and table wipes that went on with frames of the old key still on their way */
RTW_STAT(tx_drop_port, counter, interface, frames, policy, ATOMIC_READ(&tx->tx_drop_port))	/* data frames, not EAPOL, refused to a station whose 802.1X port is closed (no key yet, or its key was removed) */

/* the bus side of transmit */
RTW_STAT(tx_drop_frag, counter, interface, frames, host, ATOMIC_READ(&tx->tx_frag_drop))	/* frames dropped for coming in more than one fragment, which the transfer path does not send (rtw_dump_xframe()) */
RTW_STAT(tx_urb_err_transient, counter, interface, URBs, usb, ATOMIC_READ(&tx->tx_urb_err_transient))	/* bulk-out transfers the bus or the host controller failed, the device staying up: their frames are lost (rtw_usb_tx_status.h) */
RTW_STAT(tx_urb_err_stall, counter, interface, URBs, usb, ATOMIC_READ(&tx->tx_urb_err_stall))	/* bulk-out transfers that completed with -EPIPE: the endpoint is halted, and the halt is not cleared */
RTW_STAT(tx_urb_err_last, gauge, interface, code, usb, READ_ONCE(tx->tx_urb_err_last))	/* the errno of the last of those, as a positive number (71 is EPROTO); 0 if none */

/* power save: what the radio can do with the request, where `iw get power_save` is only the request (rtw_ps_state.h) */
RTW_STAT(power_save, gauge, interface, flag, policy, rtw_ps_can_run(RTW_PS_LPS_BUILT, adapter_to_pwrctl(self)->bLeisurePs, rtw_cfg80211_pwr_mgmt(self), MLME_IS_STA(self)))	/* 1 when power save can run on this interface: the build has LPS (CONFIG_POWER_SAVING = y), the module was loaded with power save (rtw_power_mgnt other than 0), power save is asked for (iw set power_save on) and the interface is a station; the radio then sleeps while it is linked to an AP and idle. 0 otherwise, and always in the default build, whatever iw get power_save answers */

/* the firmware download of the last bring-up of the chip */
RTW_STAT(fw_ready, gauge, device, flag, firmware, hal->bFWReady)	/* 1 when the chip runs the firmware; 0 when the download failed (the log says where) and the interface runs without it */
RTW_STAT(fw_dl_ms, gauge, device, ms, firmware, hal->fw_dl_ms)	/* how long the last firmware download took, its retries included */
RTW_STAT(fw_dl_retries, counter, device, events, firmware, hal->fw_dl_retries)	/* firmware uploads run again after a failed one, since the probe */

/* injection: what a radiotap header asked for and the driver does not carry out (api/radiotap.json, tx.ignored) */
RTW_STAT(tx_inject_req_ignored, counter, interface, frames, policy, ATOMIC_READ(&tx->tx_inject_req_ignored))	/* injected frames sent without something their radiotap header asked for: transmit power, RTS retries, antenna or short preamble in a header with the TX flags field, HT greenfield, an RTS no station would answer, a sub-channel or a VHT group the radio or the frame cannot take; frames of the monitor interface added to this one included */

/* the beamformee state */
RTW_STAT(bf_su_bfee, gauge, device, stations, policy, rtw_phydm_su_bfee_peers(self))	/* beamformer peers that have an entry (we are their beamformee) */
RTW_STAT(bf_ndpa_rx, counter, interface, frames, air, self->mlmeextpriv.ndpa_rx_cnt)	/* sounding announcements linked stations addressed to us */

/*
 * The firmware's rate-adaptation reports (C2H 0x0C) since the adapter was
 * probed, of every station it reports on: the firmware's own rate control,
 * read as it decides. A report gives the reason for its last decision, the
 * rate (its streams here) and, when 7 bytes or longer, the PER and the width.
 * The reason rows count byte 3's six named values; a report with any other
 * (0 among them) counts in ra_reports only, as one shorter than 7 bytes does
 * in the width rows. Reports of a 4-stream rate count in no stream row.
 */
RTW_STAT(ra_reports, counter, device, events, firmware, ra.reports)	/* rate-adaptation reports from the firmware */
RTW_STAT(ra_per, gauge, device, index, air, ra.per)	/* the packet error ratio of the last report that carried one, as the firmware gives it (taken as 1 % per unit, not confirmed); 255 before any did */
RTW_STAT(ra_rsn_fixed, counter, device, events, policy, ra.rsn[RTW_RA_RSN_FIXED])	/* reports of a fixed rate (reason 0xff) */
RTW_STAT(ra_rsn_try_ok, counter, device, events, policy, ra.rsn[RTW_RA_RSN_TRY_OK])	/* reports of a try at a higher rate that succeeded (reason 1) */
RTW_STAT(ra_rsn_try_fail, counter, device, events, policy, ra.rsn[RTW_RA_RSN_TRY_FAIL])	/* reports of a try that failed, tried again (reason 2) */
RTW_STAT(ra_rsn_rate_back, counter, device, events, policy, ra.rsn[RTW_RA_RSN_RATE_BACK])	/* reports of a step back to a lower rate (reason 3) */
RTW_STAT(ra_rsn_start_rssi, counter, device, events, policy, ra.rsn[RTW_RA_RSN_START_RSSI])	/* reports of a start rate chosen by the RSSI (reason 4) */
RTW_STAT(ra_rsn_try, counter, device, events, policy, ra.rsn[RTW_RA_RSN_TRY])	/* reports of a try rate (reason 5) */
RTW_STAT(ra_nss1, counter, device, events, policy, ra.nss[0])	/* reports of a 1-stream rate, legacy rates included */
RTW_STAT(ra_nss2, counter, device, events, policy, ra.nss[1])	/* reports of a 2-stream rate */
RTW_STAT(ra_nss3, counter, device, events, policy, ra.nss[2])	/* reports of a 3-stream rate */
RTW_STAT(ra_bw20, counter, device, events, policy, ra.bw[0])	/* reports at 20 MHz */
RTW_STAT(ra_bw40, counter, device, events, policy, ra.bw[1])	/* reports at 40 MHz */
RTW_STAT(ra_bw80, counter, device, events, policy, ra.bw[2])	/* reports at 80 MHz */

/* the gain control (DIG), device-wide; dig_fa, dig_cca and dig_bcn are the counts of its last 2 s period, replaced at each one */
RTW_STAT(dig_igi, gauge, device, index, policy, dig.igi)	/* initial gain index in force */
RTW_STAT(dig_fa, gauge, device, events, air, dig.fa)	/* false alarms per 2 s: the count of the gain control's last period */
RTW_STAT(dig_cca, gauge, device, events, air, dig.cca)	/* carrier detections per 2 s: the count of the gain control's last period */
RTW_STAT(dig_bcn, gauge, device, frames, air, dig.bcn)	/* beacons of our AP per 2 s: the count of the gain control's last period */
RTW_STAT(dig_bcn_loss_th, threshold, device, frames, policy, dig.bcn_loss_th)	/* fewer beacons than this in a period count as losing them (rtw_dig_bcn_loss_pct) */
RTW_STAT(dig_bcn_loss, counter, device, events, air, dig.bcn_loss_cnt)	/* periods the gain was dropped to its floor for that, since the device was probed */

/*
 * What the dynamic tick computed, copied at its end (rtw_phydm_tele.h).
 * The false-alarm, CCA and CRC32 rows are the last tick period (its length:
 * phydm_period_ms), replaced at each one, as dig_fa and dig_cca are; the
 * PHY type is the preamble or the modulation phydm sorted the event under.
 * Raw counts in phydm's own units: rates, shares and dBm are what a reader
 * works out.
 */
RTW_STAT(fa_cck, gauge, device, events, air, tele.fa_cck)	/* false alarms on a CCK preamble per tick period: the count of the tick's last period */
RTW_STAT(fa_ofdm, gauge, device, events, air, tele.fa_ofdm)	/* false alarms on an OFDM preamble per tick period: the count of the tick's last period */
RTW_STAT(cca_cck, gauge, device, events, air, tele.cca_cck)	/* carrier detections with a CCK preamble per tick period: the count of the tick's last period */
RTW_STAT(cca_ofdm, gauge, device, events, air, tele.cca_ofdm)	/* carrier detections with an OFDM preamble per tick period: the count of the tick's last period */
RTW_STAT(crc_ok_cck, gauge, device, PPDUs, air, tele.crc_ok_cck)	/* CCK PHY words whose CRC32 passed per tick period: the count of the tick's last period */
RTW_STAT(crc_err_cck, gauge, device, PPDUs, air, tele.crc_err_cck)	/* CCK PHY words whose CRC32 failed per tick period: the count of the tick's last period */
RTW_STAT(crc_ok_ofdm, gauge, device, PPDUs, air, tele.crc_ok_ofdm)	/* legacy OFDM PHY words (neither HT nor VHT) whose CRC32 passed per tick period: the count of the tick's last period */
RTW_STAT(crc_err_ofdm, gauge, device, PPDUs, air, tele.crc_err_ofdm)	/* legacy OFDM PHY words (neither HT nor VHT) whose CRC32 failed per tick period: the count of the tick's last period */
RTW_STAT(crc_ok_ht, gauge, device, PPDUs, air, tele.crc_ok_ht)	/* HT PHY words whose CRC32 passed per tick period, aggregated or not: the count of the tick's last period */
RTW_STAT(crc_err_ht, gauge, device, PPDUs, air, tele.crc_err_ht)	/* HT PHY words whose CRC32 failed per tick period, aggregated or not: the count of the tick's last period */
RTW_STAT(crc_ok_vht, gauge, device, PPDUs, air, tele.crc_ok_vht)	/* VHT PHY words whose CRC32 passed per tick period: the count of the tick's last period */
RTW_STAT(crc_err_vht, gauge, device, PPDUs, air, tele.crc_err_vht)	/* VHT PHY words whose CRC32 failed per tick period: the count of the tick's last period */
RTW_STAT(crc_ok_all, gauge, device, PPDUs, air, tele.crc_ok_all)	/* every PHY word whose CRC32 passed per tick period, whatever PHY type: the CCK, OFDM, HT and VHT counts summed, each of them counted once (the tick period) */
RTW_STAT(crc_err_all, gauge, device, PPDUs, air, tele.crc_err_all)	/* every PHY word whose CRC32 failed per tick period, whatever PHY type: the CCK, OFDM, HT and VHT counts summed, each of them counted once (the tick period) */
RTW_STAT(edcca_on, gauge, device, flag, policy, tele.edcca)	/* 1 when the baseband's energy-detect indication bit stood as the last fresh read of it showed it: what the MAC deferred on at that moment, not a choice of this driver's parameter alone; the read runs only inside the false-alarm statistics function, so phydm_fa_fresh 0 says this is that function's last fresh answer, not this tick's */

/*
 * The noise histogram (NHM) and the channel load (CLM): the last report
 * each holds, for its own period (nhm_period, clm_period: units of 4 us),
 * not for the tick's. The stamps count up per report and wrap at 256: a
 * stamp that moved says a new report; the bins and thresholds of one read
 * are one set (rtw_phydm_tele.h). A bin is a share of the period: 255 is
 * 100 %. nhm_th is the level each bin was measured against, on the
 * doubled-gain scale phydm uses; nhm_igi is the receive gain of the report.
 * What the bins counted says nhm_incl_cca and nhm_incl_txon; how they were
 * scaled says nhm_divider (enum nhm_divider_opt_all).
 */
RTW_STAT(nhm_ratio, gauge, device, index, air, tele.nhm_ratio)	/* share of the histogram period above the level the gain could not overcome: 1 % per unit */
RTW_STAT(nhm_igi, gauge, device, index, policy, tele.nhm_igi)	/* the receive gain the histogram report was measured at */
RTW_STAT(nhm_period, gauge, device, index, policy, tele.nhm_period)	/* the histogram report's period, in units of 4 us */
RTW_STAT(nhm_sum, gauge, device, index, air, tele.nhm_sum)	/* the histogram report's raw sum over the bins */
RTW_STAT(nhm_stamp, gauge, device, events, air, tele.nhm_stamp)	/* which histogram report the bins are: counts up, wraps at 256 */
RTW_STAT(nhm_incl_cca, gauge, device, flag, policy, tele.nhm_incl_cca)	/* 1 when the bins count carrier-detected time */
RTW_STAT(nhm_incl_txon, gauge, device, flag, policy, tele.nhm_incl_txon)	/* 1 when the bins count our own transmit time */
RTW_STAT(nhm_divider, gauge, device, code, policy, tele.nhm_divider)	/* how the bins were scaled: enum nhm_divider_opt_all */
RTW_STAT(nhm_bin_00, gauge, device, index, air, tele.nhm_bin[0])	/* noise histogram bin 0: a share of the report period, 255 is 100 % */
RTW_STAT(nhm_bin_01, gauge, device, index, air, tele.nhm_bin[1])	/* noise histogram bin 1: a share of the report period, 255 is 100 % */
RTW_STAT(nhm_bin_02, gauge, device, index, air, tele.nhm_bin[2])	/* noise histogram bin 2: a share of the report period, 255 is 100 % */
RTW_STAT(nhm_bin_03, gauge, device, index, air, tele.nhm_bin[3])	/* noise histogram bin 3: a share of the report period, 255 is 100 % */
RTW_STAT(nhm_bin_04, gauge, device, index, air, tele.nhm_bin[4])	/* noise histogram bin 4: a share of the report period, 255 is 100 % */
RTW_STAT(nhm_bin_05, gauge, device, index, air, tele.nhm_bin[5])	/* noise histogram bin 5: a share of the report period, 255 is 100 % */
RTW_STAT(nhm_bin_06, gauge, device, index, air, tele.nhm_bin[6])	/* noise histogram bin 6: a share of the report period, 255 is 100 % */
RTW_STAT(nhm_bin_07, gauge, device, index, air, tele.nhm_bin[7])	/* noise histogram bin 7: a share of the report period, 255 is 100 % */
RTW_STAT(nhm_bin_08, gauge, device, index, air, tele.nhm_bin[8])	/* noise histogram bin 8: a share of the report period, 255 is 100 % */
RTW_STAT(nhm_bin_09, gauge, device, index, air, tele.nhm_bin[9])	/* noise histogram bin 9: a share of the report period, 255 is 100 % */
RTW_STAT(nhm_bin_10, gauge, device, index, air, tele.nhm_bin[10])	/* noise histogram bin 10: a share of the report period, 255 is 100 % */
RTW_STAT(nhm_bin_11, gauge, device, index, air, tele.nhm_bin[11])	/* noise histogram bin 11: a share of the report period, 255 is 100 % */
RTW_STAT(nhm_th_00, threshold, device, index, policy, tele.nhm_th[0])	/* the level bin 0 was measured against, on the doubled-gain scale phydm uses */
RTW_STAT(nhm_th_01, threshold, device, index, policy, tele.nhm_th[1])	/* the level bin 1 was measured against, on the doubled-gain scale phydm uses */
RTW_STAT(nhm_th_02, threshold, device, index, policy, tele.nhm_th[2])	/* the level bin 2 was measured against, on the doubled-gain scale phydm uses */
RTW_STAT(nhm_th_03, threshold, device, index, policy, tele.nhm_th[3])	/* the level bin 3 was measured against, on the doubled-gain scale phydm uses */
RTW_STAT(nhm_th_04, threshold, device, index, policy, tele.nhm_th[4])	/* the level bin 4 was measured against, on the doubled-gain scale phydm uses */
RTW_STAT(nhm_th_05, threshold, device, index, policy, tele.nhm_th[5])	/* the level bin 5 was measured against, on the doubled-gain scale phydm uses */
RTW_STAT(nhm_th_06, threshold, device, index, policy, tele.nhm_th[6])	/* the level bin 6 was measured against, on the doubled-gain scale phydm uses */
RTW_STAT(nhm_th_07, threshold, device, index, policy, tele.nhm_th[7])	/* the level bin 7 was measured against, on the doubled-gain scale phydm uses */
RTW_STAT(nhm_th_08, threshold, device, index, policy, tele.nhm_th[8])	/* the level bin 8 was measured against, on the doubled-gain scale phydm uses */
RTW_STAT(nhm_th_09, threshold, device, index, policy, tele.nhm_th[9])	/* the level bin 9 was measured against, on the doubled-gain scale phydm uses */
RTW_STAT(nhm_th_10, threshold, device, index, policy, tele.nhm_th[10])	/* the level bin 10 was measured against, on the doubled-gain scale phydm uses */
RTW_STAT(clm_ratio, gauge, device, index, air, tele.clm_ratio)	/* share of the load report's period the channel was busy: 1 % per unit */
RTW_STAT(clm_result, gauge, device, index, air, tele.clm_result)	/* busy time of the load report, in units of 4 us */
RTW_STAT(clm_period, gauge, device, index, policy, tele.clm_period)	/* the load report's period, in units of 4 us */
RTW_STAT(clm_stamp, gauge, device, events, air, tele.clm_stamp)	/* which load report clm_ratio is: counts up, wraps at 256 */

/*
 * The tick itself: phydm_tick counts the copies since this adapter was
 * probed - a phydm init re-zeroes the values but keeps the count, so it
 * never starts over and two reads stay comparable across one - and
 * phydm_tick_ns is when the last copy ran, ns of CLOCK_BOOTTIME: a reader
 * with that clock says how old the record is, and two reads of the pair
 * say the tick's cadence and any gap in it. phydm_period_ms is the tick's
 * own period, so a reader needs no constant of its own. phydm_inits counts
 * the phydm re-inits: phydm starts with the hardware, on the first open
 * and on every open, IPS leave or resume that runs after the chip was
 * powered down - an open that leaves the chip powered does not re-init it.
 * Each re-init re-zeroes the value rows; phydm_ticked says whether a copy has run since the last
 * of them, so a reader can tell the init's zeroes from a tick's numbers.
 * phydm_fa_fresh says whether the last copy refreshed the false-alarm,
 * CCA and CRC counts: with ODM_BB_FA_CNT off in the ability mask those
 * rows hold their last fresh values while every other row keeps updating.
 */
RTW_STAT(phydm_tick, counter, device, events, host, tele.tick)	/* dynamic ticks copied since this adapter was probed: kept across phydm inits, so it never restarts */
RTW_STAT(phydm_tick_ns, gauge, device, ns, host, tele.tick_ns)	/* CLOCK_BOOTTIME of the last copy of the tick's values, ns: a reader on that clock can tell the record's age; a phydm init keeps it, so the numbers a re-init zeroed keep aging until the next copy */
RTW_STAT(phydm_period_ms, gauge, device, ms, policy, tele.period_ms)	/* the tick's period, ms (RTW_DYNAMIC_CHECK_MS): what one period of the per-tick counts covers; written when the record is set up, so it is never 0 */
RTW_STAT(phydm_inits, counter, device, events, host, tele.inits)	/* phydm re-inits since this record was set up: phydm starts with the hardware, on the first open and on every open, IPS leave or resume that runs after the chip was powered down, not on an open that leaves the chip powered; each re-init re-zeroes the value rows while tick and stamp carry over */
RTW_STAT(phydm_ticked, gauge, device, flag, host, tele.ticked)	/* 1 once the tick has copied again since the last phydm re-init: 0 means the value rows are that re-init's zeroes, not some tick's numbers */
RTW_STAT(phydm_fa_fresh, gauge, device, flag, host, tele.fa_fresh)	/* 1 when the last copy refreshed the fa_*, cca_* and crc_* counts and the edcca_on flag: 0 means ODM_BB_FA_CNT is off in the ability mask, so they hold their values from the last copy that refreshed them while the other rows keep updating */

/*
 * The MAC's own receive counters as running totals (rtw_mac_rxcnt.h): what
 * the chip received after the baseband, before the host took it off the bus.
 * Read by the watchdog every 2 s while the firmware is awake and only while
 * rtw_mac_rx_counters is 1; 0 rows and a still mac_rx_reads say nobody
 * asked. Each total starts from a base at every hardware init and when the
 * parameter is set again, so the totals cover the reads, not the time in
 * between. In monitor mode, where the receive filter passes every frame, the
 * OK totals against the frames a capture got say how complete it is.
 */
RTW_STAT(mac_rx_ok_cck, counter, device, MPDUs, air, mac_rx.total[RTW_MAC_RXCNT_OK_CCK])	/* CCK frames the MAC received with a good FCS; only while rtw_mac_rx_counters=1 */
RTW_STAT(mac_rx_ok_ofdm, counter, device, MPDUs, air, mac_rx.total[RTW_MAC_RXCNT_OK_OFDM])	/* legacy OFDM frames (neither HT nor VHT) the MAC received with a good FCS; only while rtw_mac_rx_counters=1 */
RTW_STAT(mac_rx_ok_ht, counter, device, MPDUs, air, mac_rx.total[RTW_MAC_RXCNT_OK_HT])	/* HT MPDUs the MAC received with a good FCS, aggregated or not; only while rtw_mac_rx_counters=1 */
RTW_STAT(mac_rx_ok_vht, counter, device, MPDUs, air, mac_rx.total[RTW_MAC_RXCNT_OK_VHT])	/* VHT MPDUs the MAC received with a good FCS; only while rtw_mac_rx_counters=1 */
RTW_STAT(mac_rx_crc_err_cck, counter, device, MPDUs, air, mac_rx.total[RTW_MAC_RXCNT_ERR_CCK])	/* CCK frames the MAC received with an FCS error; only while rtw_mac_rx_counters=1 */
RTW_STAT(mac_rx_crc_err_ofdm, counter, device, MPDUs, air, mac_rx.total[RTW_MAC_RXCNT_ERR_OFDM])	/* legacy OFDM frames (neither HT nor VHT) the MAC received with an FCS error; only while rtw_mac_rx_counters=1 */
RTW_STAT(mac_rx_crc_err_ht, counter, device, MPDUs, air, mac_rx.total[RTW_MAC_RXCNT_ERR_HT])	/* HT MPDUs the MAC received with an FCS error; only while rtw_mac_rx_counters=1 */
RTW_STAT(mac_rx_crc_err_vht, counter, device, MPDUs, air, mac_rx.total[RTW_MAC_RXCNT_ERR_VHT])	/* VHT MPDUs the MAC received with an FCS error; only while rtw_mac_rx_counters=1 */
RTW_STAT(mac_rx_fifo_drop, counter, device, MPDUs, usb, mac_rx.total[RTW_MAC_RXCNT_FIFO_DROP])	/* frames the MAC dropped with its receive FIFO full: the bus did not take them off in time; only while rtw_mac_rx_counters=1 */
RTW_STAT(mac_rx_reads, counter, device, events, host, mac_rx.reads)	/* watchdog ticks that read the counters into these totals, since the adapter was probed; only while rtw_mac_rx_counters=1. A tick whose read failed is none, and power save skips ticks: the frames of those periods are in no total. MP mode and a DBG_RX_COUNTER_DUMP build reset the counters, and the totals then gain about a lap at each reset. Each tick is 19 control transfers on the command thread, which commands queued behind it wait for */

/*
 * The carrier frequency offset: the average phydm itself worked out for
 * its last tracked period, in kHz, signed (a negative value is two's
 * complement in the u64 the row carries). It comes off received frames and
 * stands at its last value whenever the tracking skips an update - no
 * link, no frames since the last look, or the tracking paused:
 * cfo_adjusted and cfo_crystal_cap say what the tracking did with it.
 */
RTW_STAT_SIGNED(cfo_khz, gauge, device, khz, air, tele.cfo_khz)	/* carrier frequency offset phydm averaged for its last tracked period, kHz, signed: the value its crystal tuning works from */
RTW_STAT(cfo_crystal_cap, gauge, device, index, policy, tele.cfo_crystal_cap)	/* the crystal capacity the CFO tracking last tuned to */
RTW_STAT(cfo_adjusted, gauge, device, flag, policy, tele.cfo_adjusted)	/* the CFO tracking's adjust state now: 1 while it is adjusting the crystal capacity, 0 while the offset sits at or under its stop threshold, back to 1 at every phydm init - not a latch */

/*
 * Monitor mode: who asked for frames with an FCS error (the monitor flag
 * fcsfail, rtw_mon_flags.h). nl80211 does not report monitor flags back, and
 * the monitor interface added to an adapter has no statistics of its own, so
 * the adapter's interface reports both flags. A row is the flag an interface
 * asked with, not whether such frames reach it: the MAC hands them up only
 * while the adapter's interface is in monitor mode, and an interface that is
 * down gets none.
 */
RTW_STAT(mon_fcsfail_if, gauge, interface, flag, policy, rtw_mon_fcsfail_asked(READ_ONCE(rx->mon_fcsfail), RTW_MON_FCSFAIL_IF))	/* 1 while this interface is a monitor interface that asked for frames with an FCS error: the flag, not the delivery (the flag stays 1 while the interface is down) */
RTW_STAT(mon_fcsfail_vif, gauge, interface, flag, policy, rtw_mon_fcsfail_asked(READ_ONCE(rx->mon_fcsfail), RTW_MON_FCSFAIL_VIF))	/* 1 while the monitor interface added to this one asked for frames with an FCS error: the flag, not the delivery (the flag stays 1 while that interface is down or this one is not in monitor mode) */

/*
 * Monitor mode: the A-MPDUs by what became of their PHY status
 * (rtw_mon_ampdu.h). The MAC hands the PHY status up with the first MPDU of
 * a PPDU only. An MPDU behind it that has its transmitter, rate and
 * scrambler seed is a match (it gets that MPDU's bandwidth, signal, channel
 * and A-MPDU reference only with rtw_mon_ampdu_reuse=1), whatever channel
 * the path was on when it delivered the MPDU. A first MPDU whose PHY status
 * gave no bandwidth is a first MPDU all the same: it and its matches go
 * without bandwidth and signal. An A-MPDU whose first MPDU did not arrive,
 * or came without its PHY status, is seen as a run of MPDUs that match
 * none. An MPDU with an FCS error ends no A-MPDU of its own PPDU and is in
 * no row but head; a good MPDU behind a first MPDU whose FCS failed is a
 * match once one carries that MPDU's address, and in no row while none has.
 * Counted the same way whatever the parameter says, where the radiotap
 * header is made, for every frame monitor mode delivers to the adapter's
 * interface, as that interface's capture holds them: a frame it does not
 * take (an FCS error it did not ask for, which a vif may have asked for) is
 * in no row, nor is one dropped before (no memory for the header, the
 * adapter stopping), and the A-MPDU whose first MPDU it was counts as one
 * whose first MPDU did not arrive. Raw counts: the share of A-MPDUs
 * that lost their first MPDU (or its PHY status) is at least
 * orphan_burst / (orphan_burst + head).
 */
RTW_STAT(rx_mon_ampdu_head, counter, interface, PPDUs, air, rtw_mon_ampdu_read(rx, RTW_MON_AMPDU_CNT_HEAD))	/* monitor: A-MPDUs whose first delivered MPDU came with the PHY status, whatever its FCS and whether that gave a bandwidth */
RTW_STAT(rx_mon_ampdu_hit, counter, interface, MPDUs, air, rtw_mon_ampdu_read(rx, RTW_MON_AMPDU_CNT_HIT))	/* monitor: MPDUs with a good FCS and no PHY status of their own that match the first MPDU of the A-MPDU before them: transmitter, rate and scrambler seed */
RTW_STAT(rx_mon_ampdu_orphan, counter, interface, MPDUs, air, rtw_mon_ampdu_read(rx, RTW_MON_AMPDU_CNT_ORPHAN))	/* monitor: aggregated MPDUs with a good FCS, no PHY status of their own and no first MPDU that matches: without bandwidth and signal whatever rtw_mon_ampdu_reuse says */
RTW_STAT(rx_mon_ampdu_orphan_burst, counter, interface, PPDUs, air, rtw_mon_ampdu_read(rx, RTW_MON_AMPDU_CNT_ORPHAN_BURST))	/* monitor: runs of such MPDUs with one transmitter, rate and scrambler seed: A-MPDUs whose first MPDU did not arrive or came without its PHY status, a lower bound */
RTW_STAT(rx_mon_ch_changed, counter, interface, frames, host, (u64)atomic64_read(&rx->mon_ch_changed))	/* monitor: frames delivered after the channel was changed that came in a USB transfer completed before the change: their radiotap channel is the one of their transfer, where they were received, not the one of their delivery */

#ifdef CONFIG_PROC_DEBUG
/* a debug build's count of the frames whose PHY status gave no bandwidth (a first MPDU among them is a head above too) and of the frames that are not aggregated and came without a PHY status (how often the MAC hands up without one an MPDU that should carry it; an aggregated first MPDU so handed up is an orphan above); a build without these rows does not count them */
RTW_STAT(rx_mon_physt_nobw, counter, interface, frames, firmware, rtw_mon_ampdu_read(rx, RTW_MON_AMPDU_CNT_PHYST_NOBW))	/* monitor: frames whose PHY status gave no bandwidth */
RTW_STAT(rx_mon_nophyst_single, counter, interface, frames, firmware, rtw_mon_ampdu_read(rx, RTW_MON_AMPDU_CNT_NOPHYST_SINGLE))	/* monitor: frames that are not aggregated and came without a PHY status */
#endif

/*
 * The channel plan the adapter goes by. A regulatory hint of the user changes
 * it (rtw_regd_user.h) a moment after the hint returns, when the command
 * thread has applied it: these two say when, and whether it did. They change
 * together and last, when the channel set, the wiphy's channel flags and the
 * TX power limits follow the plan, so a program that waits for them reads
 * the rest at once.
 */
RTW_STAT(reg_chplan, gauge, device, code, policy, rtw_regd_applied_chplan(reg))	/* the channel plan in force: Realtek's channel plan ID */
RTW_STAT(reg_country, gauge, device, code, policy, rtw_regd_applied_country(reg))	/* the country whose channel plan is in force: its two letters as one number, the first times 256 plus the second; 0 when the plan was chosen by its ID */

/*
 * The hardware channel switches of the device (set_channel_bwmode()), every
 * one whatever asked for it: a monitor hop, a scan's next channel, a join, a
 * channel switch announcement. Their time is that of the HAL switch alone,
 * in ns of CLOCK_MONOTONIC: the retune, the width, the TX power tables, a
 * calibration when one is due, the receiver re-arm; not the request's way to
 * the command thread and back. The channel the hardware init sets and the
 * switches of MP mode (hal_mp.c) go around it and are not counted. A
 * request the PHY returns from without programming the hardware (the
 * channel, width and offsets already in force with no IQK owed, an illegal
 * channel, a device that cannot run) is no switch: neither counted nor
 * timed. A call that only runs an IQK the PHY owed counts as one.
 */
RTW_STAT(ch_switch_count, counter, device, events, policy, atomic64_read(&adapter_to_dvobj(self)->ch_switch_cnt))	/* hardware channel switches since the adapter was probed: calls that programmed the hardware, not requests (a request for the channel, width and offsets in force is none) */
RTW_STAT(ch_switch_ns_total, counter, device, ns, host, atomic64_read(&adapter_to_dvobj(self)->ch_switch_ns_total))	/* ns spent inside those switches: the total over ch_switch_count is the mean */
RTW_STAT(ch_switch_ns_max, gauge, device, ns, host, atomic64_read(&adapter_to_dvobj(self)->ch_switch_ns_max))	/* the longest of those switches, ns */

#undef RTW_STAT
#undef RTW_STAT_RX_DROP
#undef RTW_STAT_RX_SKIP
#undef RTW_STAT_RX_URB
#undef RTW_STAT_SIGNED
