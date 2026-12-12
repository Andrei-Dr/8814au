/* SPDX-License-Identifier: GPL-2.0 */
#ifndef __RTW_BSS_HEARD_H__
#define __RTW_BSS_HEARD_H__

/*
 * The driver keeps a scanned BSS for up to 20 s (SCANQUEUE_LIFETIME) and
 * reports its whole list to cfg80211 at the end of every scan. The time each
 * report carries is when that BSS was last heard, so that a result's age is
 * its own and not the age of the scan that reported it: the clock now, less
 * the age of the entry.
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

#endif /* __RTW_BSS_HEARD_H__ */
