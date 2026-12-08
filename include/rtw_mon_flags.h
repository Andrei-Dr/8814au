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
 * The receive path itself is as it was: in monitor mode the MAC hands every
 * frame up, and one with an FCS error still goes through the radiotap code,
 * which keeps the signal of the first MPDU of an A-MPDU for the MPDUs behind
 * it. It is at the hand-over to the stack that an interface gets it or not
 * (rtw_recv_monitor()).
 *
 * The rules are in a header of their own so that the host test in
 * tools/mon-fcsfail-test compiles what the module is built from.
 */
#ifndef __RTW_MON_FLAGS_H__
#define __RTW_MON_FLAGS_H__

/* recv_priv.mon_fcsfail: the interfaces that asked */
#define RTW_MON_FCSFAIL_IF	0x1	/* the adapter's interface */
#define RTW_MON_FCSFAIL_VIF	0x2	/* its monitor vif */

/* Monitor mode: does the interface @who get this frame? */
static inline bool rtw_mon_fcs_wanted(unsigned int fcsfail, unsigned int who, bool bad_fcs)
{
	return !bad_fcs || (fcsfail & who) != 0;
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
