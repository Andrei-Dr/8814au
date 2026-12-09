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

#endif /* __RTW_CHPLAN_RULES_H__ */
