/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Frames with an FCS error in monitor mode: who gets them.
 *
 * Only an interface whose user asked for them with the monitor flag
 * "fcsfail" of cfg80211 (iw dev <if> set monitor fcsfail), as on a mac80211
 * driver, where they are off by default. The flag is kept per interface:
 * the adapter's own interface, and the monitor vif added to it, each get
 * them or not by their own flag.
 *
 * The MAC is asked for such frames (RCR_ACRC32) only while an interface
 * that asked is up to take them, as mac80211 asks its driver only for the
 * monitor interfaces that run (rtw88 then sets the bit, under FIF_FCSFAIL):
 * without a request from an interface that is up they cost no USB transfer
 * and no CPU. With one they arrive for the adapter as a whole, and it is at
 * the hand-over to the stack that each interface gets them or not
 * (rtw_recv_monitor()).
 *
 * The rules are in a header of their own so that the host test in
 * tools/mon-fcsfail-test compiles what the module is built from.
 */
#ifndef __RTW_MON_FLAGS_H__
#define __RTW_MON_FLAGS_H__

/* recv_priv.mon_fcsfail: the interfaces that asked. The same bits name the interfaces that are up. */
#define RTW_MON_FCSFAIL_IF	0x1	/* the adapter's interface */
#define RTW_MON_FCSFAIL_VIF	0x2	/* its monitor vif */

/*
 * Does the MAC hand up frames with an FCS error for this adapter? Only while
 * its interface is in monitor mode (@monitor) and one that asked (@fcsfail:
 * the interface, its vif) is up (@up) to take them. One that is down gets no
 * frame, so its flag asks the MAC for nothing until it is up again. The vif
 * can carry its flag, up, beside a station or an AP: then never, the receive
 * filter of a station or an AP does not get the bit, and that holds for the
 * filter opened for a vif beside a station too (rtw_mon_sniff.h).
 */
static inline bool rtw_mon_accept_crc_err(bool monitor, unsigned int fcsfail, unsigned int up)
{
	return monitor && (fcsfail & up) != 0;
}

/* Monitor mode: does the interface @who get this frame? */
static inline bool rtw_mon_fcs_wanted(unsigned int fcsfail, unsigned int who, bool bad_fcs)
{
	return !bad_fcs || (fcsfail & who) != 0;
}

/*
 * Did the interface @who ask? What ethtool -S reports for it (mon_fcsfail_if,
 * mon_fcsfail_vif in rtw_ethtool_stats.h), because nl80211 never reports
 * monitor flags back. It is the flag the delivery goes by, not whether
 * frames flow: a vif beside an AP keeps its flag and gets nothing, one
 * beside a station keeps it and gets no frame with an FCS error, and an
 * interface that is down gets nothing.
 */
static inline bool rtw_mon_fcsfail_asked(unsigned int fcsfail, unsigned int who)
{
	return rtw_mon_fcs_wanted(fcsfail, who, true);
}

/*
 * The flag of an interface after a request of cfg80211.
 * @cur: the flag now. @monitor: the interface is a monitor interface after
 * the request. @was_monitor: it was one before. @given: the request carries
 * monitor flags. @fcsfail: fcsfail is among them.
 *
 * Flags that are given replace the old ones. Without flags a monitor
 * interface keeps what it has, and an interface that becomes one starts
 * without the flag. Any other type has none.
 */
static inline bool rtw_mon_fcsfail_next(bool cur, bool monitor, bool was_monitor, bool given, bool fcsfail)
{
	if (!monitor)
		return false;
	if (given)
		return fcsfail;
	return was_monitor && cur;
}

#endif /* __RTW_MON_FLAGS_H__ */
