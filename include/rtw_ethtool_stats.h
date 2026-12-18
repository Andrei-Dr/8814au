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
 *           which)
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

/* the beamformee state */
RTW_STAT(bf_su_bfee, gauge, device, stations, policy, rtw_phydm_su_bfee_peers(self))	/* beamformer peers that have an entry (we are their beamformee) */
RTW_STAT(bf_ndpa_rx, counter, interface, frames, air, self->mlmeextpriv.ndpa_rx_cnt)	/* sounding announcements linked stations addressed to us */

/* the gain control (DIG), device-wide; dig_fa, dig_cca and dig_bcn are the counts of its last 2 s period, replaced at each one */
RTW_STAT(dig_igi, gauge, device, index, policy, dig.igi)	/* initial gain index in force */
RTW_STAT(dig_fa, gauge, device, events, air, dig.fa)	/* false alarms per 2 s: the count of the gain control's last period */
RTW_STAT(dig_cca, gauge, device, events, air, dig.cca)	/* carrier detections per 2 s: the count of the gain control's last period */
RTW_STAT(dig_bcn, gauge, device, frames, air, dig.bcn)	/* beacons of our AP per 2 s: the count of the gain control's last period */
RTW_STAT(dig_bcn_loss_th, threshold, device, frames, policy, dig.bcn_loss_th)	/* fewer beacons than this in a period count as losing them (rtw_dig_bcn_loss_pct) */
RTW_STAT(dig_bcn_loss, counter, device, events, air, dig.bcn_loss_cnt)	/* periods the gain was dropped to its floor for that, since the device was probed */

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

#undef RTW_STAT
#undef RTW_STAT_RX_DROP
#undef RTW_STAT_RX_SKIP
#undef RTW_STAT_RX_URB
