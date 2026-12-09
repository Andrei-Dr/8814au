/* SPDX-License-Identifier: GPL-2.0 */
/*
 * A regulatory hint of the user: what it asks of the adapter's channel plan,
 * and how what it asks is carried out.
 *
 * The user sets a country with "iw reg set XX" or the country= of a
 * supplicant, and cfg80211 tells every wiphy (os_dep/linux/wifi_regd.c). The
 * adapter then takes the driver's channel plan of that country, in place of
 * the one it was loaded with (its EEPROM, rtw_country_code,
 * rtw_channel_plan), and "00", the world domain, brings that one back.
 *
 * Not on an adapter whose EEPROM fixes its plan, and not with the module
 * parameter rtw_regd_user_hint at 0. cfg80211 repeats the user's country
 * after every disconnect and for every new wiphy: the country of the last
 * hint the adapter followed changes nothing.
 *
 * Two numbers of the adapter hold the state (struct rf_ctl_t):
 *
 *   regd_user       the country the user asked for last, 0 for none (the
 *                   plan the adapter was loaded with). Written by cfg80211's
 *                   notifier only, under RTNL, after the probe set it to 0
 *                   (hal_com_record_channel_plan()).
 *   regd_user_done  the country whose plan was put in force for the user
 *                   last, 0 for the loaded plan; or a country whose plan
 *                   the driver cannot follow (none, or one that does not
 *                   validate), which the command refuses with a warning and
 *                   records here as settled, so that the change is not owed
 *                   forever. Written where the plan is changed: by the
 *                   command thread (0 at probe, as regd_user).
 *
 * While they differ, a change is owed. The command that makes it names no
 * plan: its handler takes regd_user as it is when the command runs, so
 * commands that were queued for two hints cannot apply their plans in the
 * wrong order, and one that never runs (the thread stopped with it queued:
 * a suspend) loses nothing, because the change is still owed when the
 * thread starts again.
 * One such command is queued at a time (regd_user_queued, drv_types.h): a
 * hint while one is queued queues none, since the one queued takes the
 * country asked for last. Its handler lets the next hint queue again before
 * it reads regd_user, and does nothing when no change is owed any more. A
 * command the stopping thread drops leaves the mark set; the start of the
 * thread clears it before it asks what is owed.
 *
 * What is set past cfg80211 is not a hint and moves neither number: a plan
 * by its number (rtw_set_channel_plan(): a debug build's /proc, a private
 * ioctl), or a country by rtw_set_country() (/proc, a private ioctl, an
 * Android private command and the vendor command of rtw_cfgvendor.c), which
 * changes the plan only in a build with CONFIG_RTW_IOCTL_SET_COUNTRY. It
 * holds until the user asks for another
 * country than the last one, and "00" undoes a country of the user, not
 * that. Whatever the plan, the wiphy's flags allow no more than the kernel's
 * domain does (os_dep/linux/wifi_regd.c).
 *
 * The rules are in a header of their own so that the host test in
 * tools/regd-user-test compiles what the module is built from.
 */
#ifndef __RTW_REGD_USER_H__
#define __RTW_REGD_USER_H__

enum rtw_regd_user_act {
	RTW_REGD_USER_KEEP,	/* the hint asks nothing new */
	RTW_REGD_USER_COUNTRY,	/* the plan of the country of the hint */
	RTW_REGD_USER_RESTORE,	/* the plan the adapter was loaded with */
};

static inline char rtw_regd_alpha_upper(char c)
{
	return c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c;
}

static inline bool rtw_regd_alpha(char c)
{
	c = rtw_regd_alpha_upper(c);
	return c >= 'A' && c <= 'Z';
}

static inline bool rtw_regd_alpha2_is_country(char a0, char a1)
{
	return rtw_regd_alpha(a0) && rtw_regd_alpha(a1);
}

/* the world domain: no country */
static inline bool rtw_regd_alpha2_is_world(char a0, char a1)
{
	return a0 == '0' && a1 == '0';
}

/*
 * The two letters as one number, in capitals; never 0 for a country. It is
 * what the adapter remembers of a hint, with 0 for none.
 */
static inline unsigned int rtw_regd_alpha2_code(char a0, char a1)
{
	return ((unsigned int)(unsigned char)rtw_regd_alpha_upper(a0) << 8) | (unsigned char)rtw_regd_alpha_upper(a1);
}

/* and back: the two letters of a country's number */
static inline void rtw_regd_code_alpha2(unsigned int code, char alpha2[2])
{
	alpha2[0] = (char)(code >> 8);
	alpha2[1] = (char)(code & 0xff);
}

/* The module parameter rtw_regd_user_hint takes 0 or 1; a write of anything else is refused. */
static inline bool rtw_regd_user_hint_valid(long v)
{
	return v == 0 || v == 1;
}

/*
 * What the hint @a0 @a1 asks.
 * @enabled: the module parameter rtw_regd_user_hint is not 0.
 * @locked: the adapter's EEPROM fixes its channel plan.
 * @user: the country the user asked for last (regd_user), 0 for none.
 * @known: the driver has a channel plan for the country of the hint.
 */
static inline enum rtw_regd_user_act rtw_regd_user_act(char a0, char a1, bool enabled, bool locked, unsigned int user,
	bool known)
{
	if (!enabled || locked)
		return RTW_REGD_USER_KEEP;
	if (rtw_regd_alpha2_is_world(a0, a1))
		return user ? RTW_REGD_USER_RESTORE : RTW_REGD_USER_KEEP;
	if (!rtw_regd_alpha2_is_country(a0, a1) || !known)
		return RTW_REGD_USER_KEEP;
	if (rtw_regd_alpha2_code(a0, a1) == user)
		return RTW_REGD_USER_KEEP;
	return RTW_REGD_USER_COUNTRY;
}

/* The country the user asks for once the hint is taken: @user's successor. */
static inline unsigned int rtw_regd_user_next(enum rtw_regd_user_act act, char a0, char a1, unsigned int user)
{
	if (act == RTW_REGD_USER_COUNTRY)
		return rtw_regd_alpha2_code(a0, a1);
	if (act == RTW_REGD_USER_RESTORE)
		return 0;
	return user;
}

/* Is a change owed? @user: regd_user. @done: regd_user_done. */
static inline bool rtw_regd_user_pending(unsigned int user, unsigned int done)
{
	return user != done;
}

/*
 * The channel plan in force and the country it was chosen by, as the one word
 * ethtool -S reports them from (reg_chplan, reg_country): written once the
 * adapter follows the plan, read by anyone. @country: the country's number,
 * 0 for a plan chosen by its ID.
 */
static inline unsigned int rtw_regd_applied(unsigned int chplan, unsigned int country)
{
	return ((chplan & 0xff) << 16) | (country & 0xffff);
}

static inline unsigned int rtw_regd_applied_chplan(unsigned int applied)
{
	return (applied >> 16) & 0xff;
}

static inline unsigned int rtw_regd_applied_country(unsigned int applied)
{
	return applied & 0xffff;
}

enum rtw_regd_user_how {
	RTW_REGD_USER_NOTHING,	/* no change is owed */
	RTW_REGD_USER_QUEUE,	/* queue it to the command thread, and do not wait for it */
	RTW_REGD_USER_HERE,	/* make it in the caller */
	RTW_REGD_USER_LATER,	/* leave it owed: the start of the command thread asks again */
};

/*
 * How a change that is owed is carried out.
 * @pending: one is owed. @thread: the command thread runs. @notifier: the
 * caller is cfg80211's notifier, under RTNL (the other caller is the start of
 * the command thread). @thread_seen: the command thread was started before,
 * at least once. @suspended: the adapter is suspended or resuming.
 *
 * The plan is changed by the command thread, in step with its scans, and
 * nobody waits for it: cfg80211 ops wait for that thread under RTNL, so a
 * wait from the notifier could only stall them. Before the first open of an
 * interface there is no thread and nothing that could cross the change, and
 * outside a resume the first start of the thread is under RTNL too: only
 * then, and never on a suspended adapter, is the change made in the
 * notifier, so that the wiphy's channels follow a hint on an adapter that
 * was never up. Once the thread has run, a change that finds it
 * stopped (a suspend) stays owed until it starts again: a resume starts it
 * without RTNL, and a change made in the notifier could run beside it.
 */
static inline enum rtw_regd_user_how rtw_regd_user_how(bool pending, bool thread, bool notifier, bool thread_seen,
	bool suspended)
{
	if (!pending)
		return RTW_REGD_USER_NOTHING;
	if (thread)
		return RTW_REGD_USER_QUEUE;
	if (notifier && !thread_seen && !suspended)
		return RTW_REGD_USER_HERE;
	return RTW_REGD_USER_LATER;
}

#endif /* __RTW_REGD_USER_H__ */
