/* SPDX-License-Identifier: GPL-2.0 */
#ifndef __RTW_BSS_HEARD_H__
#define __RTW_BSS_HEARD_H__

/*
 * The driver keeps a scanned BSS for up to 20 s (SCANQUEUE_LIFETIME) and
 * reports entries of that list to cfg80211 at the end of a scan and around a
 * join. The time each report carries is when that BSS was last heard, so
 * that a result's age is its own and not the age of the report: the clock
 * now, less the age of the entry.
 *
 * Plain C types, no kernel header: tools/bss-heard-test compiles this file
 * as the module does.
 */

/*
 * The age of an entry: the milliseconds since it was last heard, as the
 * driver's clock gives them (negative if that clock went backwards: no age).
 * The BSS the adapter is part of is heard now: its beacons reach the scan
 * list only while a scan runs, so its entry there says when a scan last
 * heard it.
 */
static inline unsigned int rtw_bss_age_ms(int ours, int passed_ms)
{
	if (ours || passed_ms < 0)
		return 0;
	return (unsigned int)passed_ms;
}

/*
 * When an entry of that age was heard, in microseconds on the clock now_us
 * is read from; an age that reaches behind the start of that clock ends there.
 */
static inline unsigned long long rtw_bss_heard_us(unsigned long long now_us, unsigned int age_ms)
{
	unsigned long long age_us = (unsigned long long)age_ms * 1000;

	return now_us > age_us ? now_us - age_us : 0;
}

/* The same instant in nanoseconds, the unit cfg80211 takes it in. */
static inline unsigned long long rtw_bss_heard_ns(unsigned long long heard_us)
{
	return heard_us * 1000;
}

/*
 * Whether the end of a scan reports an entry of the scan list: only one that
 * was heard since the last report. An entry this scan did not hear is not
 * reported again, so cfg80211 keeps the time of the report that did hear it
 * (NL80211_BSS_SEEN_MS_AGO counts from the report) and ages the entry out on
 * its own. HEARD and MARK (when the last report was made) are of the driver's
 * tick clock, which wraps: the difference is read as signed. An entry heard
 * at the tick of the mark is reported (once more, rather than never).
 */
static inline int rtw_bss_heard_since(int have_mark, unsigned long heard, unsigned long mark)
{
	if (!have_mark)
		return 1;
	return (long)(heard - mark) >= 0;
}

#endif /* __RTW_BSS_HEARD_H__ */
