// SPDX-License-Identifier: GPL-2.0
/*
 * The driver keeps a scanned BSS for up to 20 s and reports its whole list
 * to cfg80211 when a scan ends. What it reports as the time of each entry
 * must be when that BSS was last heard: the clock now, less the entry's age.
 * The BSS the adapter is part of is heard now, whatever its entry says.
 */
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>

#include "rtw_bss_heard.h"

static unsigned long checks;

#define CHECK(cond) do { \
	checks++; \
	if (!(cond)) { \
		fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond); \
		exit(1); \
	} \
} while (0)

typedef unsigned long long u64;

static void test_age(void)
{
	int ms;

	/* the entry's own age, as the driver's clock gives it */
	CHECK(rtw_bss_age_ms(0, 0) == 0);
	CHECK(rtw_bss_age_ms(0, 1) == 1);
	CHECK(rtw_bss_age_ms(0, 15000) == 15000);
	CHECK(rtw_bss_age_ms(0, INT_MAX) == (unsigned int)INT_MAX);

	/* a clock that went backwards is no age, not a huge one */
	CHECK(rtw_bss_age_ms(0, -1) == 0);
	CHECK(rtw_bss_age_ms(0, INT_MIN) == 0);

	/* the BSS the adapter is part of is heard now */
	CHECK(rtw_bss_age_ms(1, 0) == 0);
	CHECK(rtw_bss_age_ms(1, 15000) == 0);
	CHECK(rtw_bss_age_ms(1, INT_MAX) == 0);
	CHECK(rtw_bss_age_ms(1, -1) == 0);

	for (ms = 0; ms <= 40000; ms++) {
		CHECK(rtw_bss_age_ms(0, ms) == (unsigned int)ms);
		CHECK(rtw_bss_age_ms(1, ms) == 0);
		CHECK(rtw_bss_age_ms(0, -ms) == 0);
	}
}

static void test_heard(void)
{
	static const u64 now[] = {
		1, 999, 1000, 1001, 15000000ULL, 15000001ULL, 20000000ULL,
		3600000000ULL, 4294967295ULL, 4294967296ULL, 4294967295000ULL,
		4294967295001ULL, 1ULL << 40, 1ULL << 50,
	};
	unsigned int i, ms;

	/* 100 s after boot, heard 15 s ago: 85 s after boot */
	CHECK(rtw_bss_heard_us(100000000ULL, 15000) == 85000000ULL);
	/* heard now */
	CHECK(rtw_bss_heard_us(100000000ULL, 0) == 100000000ULL);
	/* one millisecond is 1000 on this clock */
	CHECK(rtw_bss_heard_us(100000000ULL, 1) == 99999000ULL);

	/* an age that reaches behind the boot ends at the boot */
	CHECK(rtw_bss_heard_us(15000000ULL, 15000) == 0);
	CHECK(rtw_bss_heard_us(15000000ULL, 15001) == 0);
	CHECK(rtw_bss_heard_us(15000001ULL, 15000) == 1);
	CHECK(rtw_bss_heard_us(0, 0) == 0);
	CHECK(rtw_bss_heard_us(0, 1) == 0);
	CHECK(rtw_bss_heard_us(5, UINT_MAX) == 0);

	/* the largest age is not cut to 32 bits on its way to microseconds */
	CHECK(rtw_bss_heard_us(4294967295000ULL, UINT_MAX) == 0);
	CHECK(rtw_bss_heard_us(4294967295001ULL, UINT_MAX) == 1);
	CHECK(rtw_bss_heard_us(1ULL << 50, UINT_MAX) == (1ULL << 50) - 4294967295000ULL);
	CHECK(rtw_bss_heard_us(1ULL << 50, 5000000) == (1ULL << 50) - 5000000000ULL);

	for (i = 0; i < sizeof(now) / sizeof(now[0]); i++) {
		for (ms = 0; ms <= 40000; ms++) {
			u64 age = (u64)ms * 1000;
			u64 want = now[i] > age ? now[i] - age : 0;
			u64 got = rtw_bss_heard_us(now[i], ms);

			CHECK(got == want);
			/* never later than now */
			CHECK(got <= now[i]);
			/* an older entry never reads newer */
			if (ms)
				CHECK(got <= rtw_bss_heard_us(now[i], ms - 1));
		}
	}
}

static void test_ns(void)
{
	static const u64 us[] = {
		0, 1, 999, 1000, 85000000ULL, 4294967295ULL, 4294967296ULL,
		1ULL << 40, 1ULL << 50,
	};
	unsigned int i;

	/* the same instant on cfg80211's clock: nanoseconds since boot */
	CHECK(rtw_bss_heard_ns(85000000ULL) == 85000000000ULL);
	CHECK(rtw_bss_heard_ns(1) == 1000);
	CHECK(rtw_bss_heard_ns(0) == 0);
	/* past 32 bits of microseconds (71 minutes of uptime) */
	CHECK(rtw_bss_heard_ns(4294967296ULL) == 4294967296000ULL);

	for (i = 0; i < sizeof(us) / sizeof(us[0]); i++) {
		CHECK(rtw_bss_heard_ns(us[i]) / 1000 == us[i]);
		CHECK(rtw_bss_heard_ns(us[i]) % 1000 == 0);
	}

	/* the whole way: 100 s after boot, a BSS heard 15 s ago, one of ours */
	CHECK(rtw_bss_heard_ns(rtw_bss_heard_us(100000000ULL, rtw_bss_age_ms(0, 15000))) ==
	      85000000000ULL);
	CHECK(rtw_bss_heard_ns(rtw_bss_heard_us(100000000ULL, rtw_bss_age_ms(1, 15000))) ==
	      100000000000ULL);
}

/*
 * The end of a scan reports the entries heard since the last report. One
 * that this scan did not hear is not reported again: cfg80211 keeps the
 * time of the report that did hear it, and ages it out on its own.
 */
static void test_since(void)
{
	static const unsigned long mark[] = {
		0, 1, 1000, 300000, LONG_MAX - 5, LONG_MAX, (unsigned long)LONG_MAX + 1,
		ULONG_MAX - 5000, ULONG_MAX - 1, ULONG_MAX,
	};
	unsigned int i;
	unsigned long d;

	/* the last report was at 1000: heard before it, at it, during the scan after it */
	CHECK(!rtw_bss_heard_since(1, 999, 1000));
	CHECK(!rtw_bss_heard_since(1, 0, 1000));
	CHECK(rtw_bss_heard_since(1, 1000, 1000));
	CHECK(rtw_bss_heard_since(1, 1001, 1000));
	CHECK(rtw_bss_heard_since(1, 6000, 1000));

	/* nothing was reported yet: every entry is new to cfg80211 */
	CHECK(rtw_bss_heard_since(0, 999, 1000));
	CHECK(rtw_bss_heard_since(0, 0, ULONG_MAX));
	CHECK(rtw_bss_heard_since(0, 1001, 1000));

	/* the clock wraps: an entry heard after the wrap is after a mark before it */
	CHECK(rtw_bss_heard_since(1, 5, ULONG_MAX - 5));
	CHECK(!rtw_bss_heard_since(1, ULONG_MAX - 5, 5));
	CHECK(rtw_bss_heard_since(1, 0, ULONG_MAX));
	CHECK(!rtw_bss_heard_since(1, ULONG_MAX, 0));

	for (i = 0; i < sizeof(mark) / sizeof(mark[0]); i++) {
		for (d = 0; d <= 20000; d++) {
			/* heard d ticks after the mark, or at it */
			CHECK(rtw_bss_heard_since(1, mark[i] + d, mark[i]));
			/* heard d + 1 ticks before the mark */
			CHECK(!rtw_bss_heard_since(1, mark[i] - d - 1, mark[i]));
			CHECK(rtw_bss_heard_since(0, mark[i] - d - 1, mark[i]));
		}
	}
}

int main(void)
{
	test_since();
	test_age();
	test_heard();
	test_ns();
	printf("bss-heard-test: %lu checks passed\n", checks);
	return 0;
}
