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

/*
 * @in_set: the channel set in force has the channel. @passive: the set scans
 * it passively. @dfs: it is a DFS channel. (A build with DFS master support
 * passes @passive and @dfs as false once it knows its DFS region.)
 */
static inline unsigned int rtw_regd_ch_rule(bool in_set, bool passive, bool dfs)
{
	if (!in_set)
		return RTW_REGD_CH_DISABLED;
	return (passive || dfs ? RTW_REGD_CH_NO_IR : 0) | (dfs ? RTW_REGD_CH_RADAR : 0);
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

#endif /* __RTW_CHPLAN_RULES_H__ */
