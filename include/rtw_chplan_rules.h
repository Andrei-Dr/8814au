/* SPDX-License-Identifier: GPL-2.0 */
/*
 * What a change of the channel plan must hold, as rules the module is built
 * from and the host test in tools/chplan-change-test compiles.
 */
#ifndef __RTW_CHPLAN_RULES_H__
#define __RTW_CHPLAN_RULES_H__

/* what the driver's channel set says of one channel of the wiphy */
#define RTW_REGD_CH_DISABLED	0x1	/* the set does not have it */
#define RTW_REGD_CH_NO_IR	0x2	/* no transmission before something was heard there */
#define RTW_REGD_CH_RADAR	0x4	/* radar detection is required */
/* and what only the kernel's domain says, and what follows from it (rtw_regd_ch_ht40()) */
#define RTW_REGD_CH_NO_HT40MINUS	0x8	/* no 40 MHz channel whose other 20 MHz lie below */
#define RTW_REGD_CH_NO_HT40PLUS	0x10	/* no 40 MHz channel whose other 20 MHz lie above */
#define RTW_REGD_CH_NO_HT40	(RTW_REGD_CH_NO_HT40MINUS | RTW_REGD_CH_NO_HT40PLUS)

/*
 * @in_set: the channel set in force has the channel. @passive: the set scans
 * it passively. @dfs: it is a DFS channel. (A build with DFS master support
 * passes both as false for a DFS channel once it knows its DFS region.)
 */
static inline unsigned int rtw_regd_ch_rule(bool in_set, bool passive, bool dfs)
{
	if (!in_set)
		return RTW_REGD_CH_DISABLED;
	return (passive || dfs ? RTW_REGD_CH_NO_IR : 0) | (dfs ? RTW_REGD_CH_RADAR : 0);
}

/*
 * What the kernel's regulatory domain says of one channel, for the request
 * cfg80211 has just applied to the wiphy (its notifier). The domain is the
 * kernel's only for a request of the user or of a country IE: for its core
 * request and a driver's, cfg80211 applies this driver's own custom table to
 * the wiphy, which says nothing the driver's channel set does not.
 */
enum rtw_regd_kernel_take {
	RTW_REGD_KERNEL_NONE,	/* nothing of the kernel's: the driver's set alone */
	RTW_REGD_KERNEL_RULE,	/* the rule the domain has for the channel, or none */
	RTW_REGD_KERNEL_KEEP,	/* what was taken for the channel before */
};

/*
 * @kernel: the request is the user's or a country IE's. @country_ie: a
 * country IE's. @found: the domain has a rule for the channel. @no_band: it
 * has none in the channel's band at all. cfg80211 disables a channel the
 * domain has no rule for, unless a country IE says nothing of its band: then
 * it leaves the channel as it was.
 */
static inline enum rtw_regd_kernel_take rtw_regd_kernel_take(bool kernel, bool country_ie, bool found, bool no_band)
{
	if (!kernel)
		return RTW_REGD_KERNEL_NONE;
	if (!found && country_ie && no_band)
		return RTW_REGD_KERNEL_KEEP;
	return RTW_REGD_KERNEL_RULE;
}

/* the kernel's rule of one channel: @found, and the @no_ir and @dfs of the rule found */
static inline unsigned int rtw_regd_kernel_ch_rule(bool found, bool no_ir, bool dfs)
{
	if (!found)
		return RTW_REGD_CH_DISABLED;
	return (no_ir ? RTW_REGD_CH_NO_IR : 0) | (dfs ? RTW_REGD_CH_RADAR : 0);
}

/*
 * The 40 MHz bits of the kernel's rule of one channel: the rule's own
 * @no_minus and @no_plus, and @narrow: the rule allows less than 40 MHz,
 * which forbids both.
 */
static inline unsigned int rtw_regd_kernel_ch_ht40(bool no_minus, bool no_plus, bool narrow)
{
	if (narrow)
		return RTW_REGD_CH_NO_HT40;
	return (no_minus ? RTW_REGD_CH_NO_HT40MINUS : 0) | (no_plus ? RTW_REGD_CH_NO_HT40PLUS : 0);
}

/* may a channel showing @rule be one half of a 40 MHz channel at all */
static inline bool rtw_regd_ch_ht40_ok(unsigned int rule)
{
	return !(rule & RTW_REGD_CH_DISABLED) && (rule & RTW_REGD_CH_NO_HT40) != RTW_REGD_CH_NO_HT40;
}

/*
 * The rule a channel shows, @rule, with the 40 MHz bits that follow from its
 * neighbors, as cfg80211 derives them (reg_process_ht_flags_channel()): a
 * channel that cannot be half of a 40 MHz channel takes neither, and one that
 * can takes NO_HT40MINUS when the channel 20 MHz below cannot (@below), and
 * NO_HT40PLUS when the one above cannot (@above); a channel the band does not
 * have is passed as RTW_REGD_CH_DISABLED. cfg80211 walks a band's channels
 * in order and changes each in place, so a neighbor below is passed with the
 * bits it took, one above with the ones it had. cfg80211 derives them from the
 * flags it starts from, the ones of registration (the plan of load time) and
 * not the set in force: derived again from the rules the wiphy shows, they
 * follow the set, and a channel the plan of load time lacked and the set has
 * no longer narrows its neighbors.
 */
static inline unsigned int rtw_regd_ch_ht40(unsigned int rule, unsigned int below, unsigned int above)
{
	if (!rtw_regd_ch_ht40_ok(rule))
		return rule | RTW_REGD_CH_NO_HT40;
	if (!rtw_regd_ch_ht40_ok(below))
		rule |= RTW_REGD_CH_NO_HT40MINUS;
	if (!rtw_regd_ch_ht40_ok(above))
		rule |= RTW_REGD_CH_NO_HT40PLUS;
	return rule;
}

/*
 * The rule the wiphy shows for a channel: what the kernel allows, narrowed by
 * the driver's channel set, never widened. Each says no to what it forbids,
 * so the two add up.
 */
static inline unsigned int rtw_regd_ch_narrow(unsigned int kernel_rule, unsigned int set_rule)
{
	return kernel_rule | set_rule;
}

/*
 * May the work that makes the wiphy's flags follow the channel set write
 * them? @off: the wiphy is going away (set before it is unregistered).
 * @registered: cfg80211 has the wiphy. Asked under RTNL, which both
 * wiphy_register() and wiphy_unregister() take.
 */
static inline bool rtw_regd_flags_may_follow(bool off, bool registered)
{
	return !off && registered;
}

/* what a step of a scan does with the channel it was given when the scan started */
enum rtw_scan_step {
	RTW_SCAN_STEP_SKIP,	/* the channel set in force does not have the channel any more */
	RTW_SCAN_STEP_PASSIVE,
	RTW_SCAN_STEP_ACTIVE,
};

/*
 * @in_set: the channel set in force has the channel. @set_passive: that set
 * scans it passively. @req_passive: the scan was started with the channel
 * marked passive. A probe request goes out only where the plan in force
 * allows one, also when the plan changed after the scan started.
 */
static inline enum rtw_scan_step rtw_scan_step(bool in_set, bool set_passive, bool req_passive)
{
	if (!in_set)
		return RTW_SCAN_STEP_SKIP;
	return set_passive || req_passive ? RTW_SCAN_STEP_PASSIVE : RTW_SCAN_STEP_ACTIVE;
}

/*
 * reg_plan (drv_types.h) between the publish of a channel set and the naming
 * of its plan: rtw_regd_applied() never makes it (its top byte is 0). A copy
 * of the set taken in that window is of the new plan while the TX power is
 * still of the old one: what ethtool -S reports is left as it is, and the
 * work the change schedules last names the plan.
 */
#define RTW_REGD_PLAN_UNNAMED	0xffffffffu

static inline bool rtw_regd_plan_named(unsigned int plan)
{
	return plan != RTW_REGD_PLAN_UNNAMED;
}

/*
 * A change of the plan that names its plan (_rtw_set_chplan_cmd()) is made
 * once, or reported as not made. Who makes it is asked under chplan_mutex
 * (drv_types.h), which the command thread takes to say that it runs and
 * that it stops: with no thread, the caller makes it there and then; with
 * one, the command is queued to it and waited for. @thread: the command
 * thread runs. @taken_back: this request queued a command before, that was
 * late, and took it back out of the queue: a thread that runs and did not
 * take it within the wait is held up, and the request is not queued to it
 * again. A queued command that nobody runs (RTW_CMD_NOT_RUN, rtw_cmd_rules.h:
 * dropped by a stopping thread, or taken back) is asked for again here.
 */
enum rtw_chplan_who {
	RTW_CHPLAN_HERE,	/* the caller makes the change */
	RTW_CHPLAN_QUEUE,	/* queue the command and wait for it */
	RTW_CHPLAN_GIVE_UP,	/* report it as not made */
};

static inline enum rtw_chplan_who rtw_chplan_who(bool thread, bool taken_back)
{
	if (!thread)
		return RTW_CHPLAN_HERE;
	return taken_back ? RTW_CHPLAN_GIVE_UP : RTW_CHPLAN_QUEUE;
}

/*
 * Nothing transmits on a channel the plan in force lacks. A request that
 * names a channel is checked by its caller, and again by its handler when
 * the command thread runs it (rtw_set_chbw_hdl(), ro_ch_handler(),
 * rtw_mgnt_tx_handler(), join_cmd_hdl(), createbss_hdl(), the AP's start):
 * while the thread runs it is the one writer of the plan
 * (_rtw_set_chplan_cmd()), so a change queued between the caller's check and
 * the handler is seen. What already stands on a channel when a change
 * removes it is ended by the change (set_chplan_locked()), by this rule.
 * cfg80211 ends a stale station, IBSS or AP only after a change of the
 * regulatory domain it processed itself, and 60 s later (reg_check_channels(),
 * REG_ENFORCE_GRACE_MS): never after a change of the driver's own plan.
 */
enum rtw_ch_user {
	RTW_CH_USER_STA,	/* a station on a BSS, or joining one */
	RTW_CH_USER_IBSS,
	RTW_CH_USER_AP,		/* an AP, a P2P GO, a mesh point */
	RTW_CH_USER_ROC,	/* a remain on channel: a P2P listen answers probe requests */
	RTW_CH_USER_MONITOR,	/* injects on the channel the chip is on */
};

enum rtw_ch_user_end {
	RTW_CH_USER_STAYS,	/* its channel is in the set in force */
	RTW_CH_USER_LEAVES,	/* cfg80211 is told to stop the interface, its own leave */
	RTW_CH_USER_ROC_ENDS,	/* the listen ends now, reported as expired */
	RTW_CH_USER_TX_OFF,	/* receive stays up (listening is not regulated); what it would send is refused */
};

/* what a change of the plan does to a user of a channel; @in_set: the channel is in the new set */
static inline enum rtw_ch_user_end rtw_ch_user_after_plan(enum rtw_ch_user user, bool in_set)
{
	if (in_set)
		return RTW_CH_USER_STAYS;
	switch (user) {
	case RTW_CH_USER_STA:
	case RTW_CH_USER_IBSS:
	case RTW_CH_USER_AP:
		return RTW_CH_USER_LEAVES;
	case RTW_CH_USER_ROC:
		return RTW_CH_USER_ROC_ENDS;
	case RTW_CH_USER_MONITOR:
	default:
		return RTW_CH_USER_TX_OFF;
	}
}

/*
 * The width of a station's link under the plan in force: the widest one, no
 * wider than the BSS's (@bw), of which the set has every 20 MHz channel.
 * @bw and the result count as the driver counts widths (0: 20 MHz, 1: 40,
 * 2: 80); @whole[w] says whether the set has width w whole around the
 * link's primary channel (and, in a build that detects radar as a DFS
 * slave, no channel of it in its non-occupancy time:
 * rtw_rfctl_chset_sta_chbw()). 20 MHz is the primary channel alone, which is not
 * asked about here: a station whose primary channel the set lacks does not
 * join, and leaves (rtw_ch_user_after_plan()). A BSS wider than 80 MHz is
 * joined 80 MHz wide at most.
 *
 * A join takes this width (join_cmd_hdl()), so the station tunes and
 * transmits over no channel the set lacks; the HT and VHT capabilities its
 * association request carries were narrowed the same way when the join was
 * issued (rtw_restructure_ht_ie(), rtw_restructure_vht_ie()). A link whose
 * width a later change of the plan takes away has this differ from the
 * width it has, and leaves (rtw_sta_width_in_plan()).
 */
#define RTW_STA_BW_MAX	2

static inline unsigned int rtw_sta_bw_in_plan(unsigned int bw, const bool whole[RTW_STA_BW_MAX + 1])
{
	if (bw > RTW_STA_BW_MAX)
		bw = RTW_STA_BW_MAX;
	while (bw > 0 && !whole[bw])
		bw--;
	return bw;
}

/*
 * Whether a station's link stays after a change of the plan: its primary
 * channel is in the new set (@primary), and so is the width it has
 * (@bw: as above). It stayed on the primary channel alone before, and went
 * on transmitting 40 or 80 MHz wide over a channel the new set lacks. It
 * leaves instead, as cfg80211 has a station leave a channel definition its
 * regulatory domain no longer allows; the join that follows takes the width
 * the new set has.
 */
static inline bool rtw_sta_width_in_plan(bool primary, unsigned int bw, const bool whole[RTW_STA_BW_MAX + 1])
{
	return primary && bw <= RTW_STA_BW_MAX && rtw_sta_bw_in_plan(bw, whole) == bw;
}

/*
 * The side of a station's secondary channel when its association response
 * is in. The join took the side from the scan entry and asked the channel set
 * in force about the width for THAT side (join_cmd_hdl()). The HT operation
 * element of the response names a side again, and it used to replace the
 * join's for every link wider than 20 MHz, with no question: a response that
 * names the other side (from the AP, or from whoever answers the request
 * first with the AP's address) put a 40 MHz link on a pair of channels
 * nothing had asked the set about, and one that names no side left a wide
 * link with none, which no tune can use.
 *
 * The response's side is taken when the set has the link whole on it: the
 * join's own test, and with it the 40 MHz pair of that side, which the join's
 * test does not look at for an 80 MHz link (rtw_sta_side_in_plan()).
 * Otherwise the join's side stays, and so does the width:
 * the association request already told the AP how wide the station receives,
 * and the driver has no frame to take that back with.
 *
 * Sides count as the driver counts them (0: none, 1: the primary channel is
 * the lower one of the pair, 2: the upper one).
 */
#define RTW_STA_OFFSET_NONE	0
#define RTW_STA_OFFSET_LOWER	1
#define RTW_STA_OFFSET_UPPER	2

/* the side the secondary channel offset field of an HT operation element (its two bits) names */
static inline unsigned int rtw_ht_op_sta_offset(unsigned int field)
{
	switch (field & 0x3) {
	case 1:
		return RTW_STA_OFFSET_LOWER;	/* the secondary channel is above the primary */
	case 3:
		return RTW_STA_OFFSET_UPPER;	/* below it */
	default:
		return RTW_STA_OFFSET_NONE;	/* no secondary channel, or the reserved value */
	}
}

enum rtw_assoc_offset {
	RTW_ASSOC_OFFSET_SAME,	/* the response names what the join has: nothing to take */
	RTW_ASSOC_OFFSET_ASK,	/* another side: taken if the set has the link whole on it (rtw_sta_side_in_plan()) */
	RTW_ASSOC_OFFSET_KEEP,	/* no side, for a link wider than 20 MHz: the join's stays */
};

/* what the side an association response names (@rsp_offset) means for a link wider than 20 MHz that the join put on @join_offset */
static inline enum rtw_assoc_offset rtw_sta_assoc_offset(unsigned int join_offset, unsigned int rsp_offset)
{
	if (rsp_offset == join_offset)
		return RTW_ASSOC_OFFSET_SAME;
	if (rsp_offset == RTW_STA_OFFSET_NONE)
		return RTW_ASSOC_OFFSET_KEEP;
	return RTW_ASSOC_OFFSET_ASK;
}

/*
 * Whether the set has a link of width @bw (1: 40 MHz, 2: 80) whole on the
 * side @offset. @whole: what the set says of each width for THAT side, as
 * for rtw_sta_bw_in_plan(). The 40 MHz pair of the side is asked about by
 * itself: an 80 MHz width is the same four channels on either side, and only
 * its 40 MHz half says whether the side is one the primary channel has. No
 * side is none the set has: what the set says of a 40 MHz width with no side
 * is its answer for the upper one.
 */
static inline bool rtw_sta_side_in_plan(unsigned int bw, unsigned int offset, const bool whole[RTW_STA_BW_MAX + 1])
{
	return offset != RTW_STA_OFFSET_NONE && bw >= 1 && whole[1] && rtw_sta_bw_in_plan(bw, whole) == bw;
}

#endif /* __RTW_CHPLAN_RULES_H__ */
