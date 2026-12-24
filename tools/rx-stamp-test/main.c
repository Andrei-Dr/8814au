// SPDX-License-Identifier: GPL-2.0
/*
 * Host test of the host time a monitor frame is dated with. It compiles the
 * header the module is built from (include/rtw_rx_stamp.h) and runs its rule
 * over its inputs.
 *
 * What it holds:
 *   - a transfer is dated only where the user asked and an interface takes
 *     monitor frames (the adapter's own in monitor mode, or a vif that is
 *     up): never by default, and never for a station alone;
 *   - the first stamped transfer counts no gap; every one after it counts
 *     the time since the one before, into the largest gap and the mean;
 *   - a transfer that completed without a stamp breaks the chain: the time
 *     without stamps is no gap;
 *   - a write of the control starts the numbers afresh;
 *   - a clock that did not move forward counts no gap, and the chain goes
 *     on from the new reading;
 *   - a full count is halved with its sum, so the mean stays what it was.
 */
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rtw_rx_stamp.h"

static int failures, checks;

#define CHECK(cond, ...) do { \
	checks++; \
	if (!(cond)) { \
		failures++; \
		printf("FAIL %s:%d: ", __func__, __LINE__); \
		printf(__VA_ARGS__); \
		printf("\n"); \
	} \
} while (0)

/* a host time in ns: some second of 2026, far above 32 bits */
#define T0	1798000000000000000ull

static void test_wanted(void)
{
	unsigned int v;

	for (v = 0; v < 8; v++) {
		bool on = v & 1, monitor = v & 2, vif = v & 4;
		bool want = on && (monitor || vif);

		CHECK(rtw_rx_stamp_wanted(on, monitor, vif) == want, "control %d, monitor %d, vif %d: dated %d, want %d",
		      on, monitor, vif, !want, want);
	}
}

static void test_chain(void)
{
	struct rtw_rx_stamp_gap g;

	memset(&g, 0, sizeof(g));
	CHECK(rtw_rx_stamp_gap_mean(&g) == 0, "mean of no gap is %llu", (unsigned long long)rtw_rx_stamp_gap_mean(&g));

	rtw_rx_stamp_gap_note(&g, 0, T0);
	CHECK(g.n == 0 && g.max == 0 && g.sum == 0, "the first stamp counts a gap (n %u, max %llu)", g.n,
	      (unsigned long long)g.max);
	CHECK(g.last == T0, "the first stamp is not kept");

	rtw_rx_stamp_gap_note(&g, 0, T0 + 100);
	CHECK(g.n == 1 && g.max == 100 && g.sum == 100, "one gap of 100: n %u, max %llu, sum %llu", g.n,
	      (unsigned long long)g.max, (unsigned long long)g.sum);

	rtw_rx_stamp_gap_note(&g, 0, T0 + 400);
	CHECK(g.n == 2 && g.max == 300 && g.sum == 400, "gaps of 100 and 300: n %u, max %llu, sum %llu", g.n,
	      (unsigned long long)g.max, (unsigned long long)g.sum);
	CHECK(rtw_rx_stamp_gap_mean(&g) == 200, "mean of 100 and 300 is %llu", (unsigned long long)rtw_rx_stamp_gap_mean(&g));

	/* a smaller gap leaves the largest */
	rtw_rx_stamp_gap_note(&g, 0, T0 + 450);
	CHECK(g.n == 3 && g.max == 300 && g.sum == 450, "gaps of 100, 300 and 50: n %u, max %llu, sum %llu", g.n,
	      (unsigned long long)g.max, (unsigned long long)g.sum);
	CHECK(rtw_rx_stamp_gap_mean(&g) == 150, "mean of 100, 300 and 50 is %llu", (unsigned long long)rtw_rx_stamp_gap_mean(&g));
	CHECK(g.last == T0 + 450, "the last stamp is not kept");
}

/* a transfer without a stamp in between: the time across it is no gap */
static void test_break(void)
{
	struct rtw_rx_stamp_gap g;

	memset(&g, 0, sizeof(g));
	rtw_rx_stamp_gap_note(&g, 0, T0);
	rtw_rx_stamp_gap_note(&g, 0, T0 + 100);
	rtw_rx_stamp_gap_break(&g);
	rtw_rx_stamp_gap_note(&g, 0, T0 + 5000000);
	CHECK(g.n == 1 && g.max == 100 && g.sum == 100, "the time across a break was counted: n %u, max %llu", g.n,
	      (unsigned long long)g.max);
	rtw_rx_stamp_gap_note(&g, 0, T0 + 5000070);
	CHECK(g.n == 2 && g.max == 100 && g.sum == 170, "the gap behind a break: n %u, max %llu, sum %llu", g.n,
	      (unsigned long long)g.max, (unsigned long long)g.sum);
}

/* a write of the control: the numbers of the capture that follows, alone */
static void test_write(void)
{
	struct rtw_rx_stamp_gap g;

	memset(&g, 0, sizeof(g));
	rtw_rx_stamp_gap_note(&g, 0, T0);
	rtw_rx_stamp_gap_note(&g, 0, T0 + 900);
	rtw_rx_stamp_gap_note(&g, 1, T0 + 1000);
	CHECK(g.n == 0 && g.max == 0 && g.sum == 0, "a write keeps the numbers before it: n %u, max %llu, sum %llu", g.n,
	      (unsigned long long)g.max, (unsigned long long)g.sum);
	CHECK(g.gen == 1 && g.last == T0 + 1000, "a write: generation %u, last stamp not the new one", g.gen);
	rtw_rx_stamp_gap_note(&g, 1, T0 + 1040);
	CHECK(g.n == 1 && g.max == 40 && g.sum == 40, "the first gap behind a write: n %u, max %llu", g.n,
	      (unsigned long long)g.max);
	/* the same write again changes nothing */
	rtw_rx_stamp_gap_note(&g, 1, T0 + 1100);
	CHECK(g.n == 2 && g.max == 60 && g.sum == 100, "the second gap behind a write: n %u, max %llu", g.n,
	      (unsigned long long)g.max);
}

/* a clock that was set back, or that did not move */
static void test_clock(void)
{
	struct rtw_rx_stamp_gap g;

	memset(&g, 0, sizeof(g));
	rtw_rx_stamp_gap_note(&g, 0, T0);
	rtw_rx_stamp_gap_note(&g, 0, T0 + 100);
	rtw_rx_stamp_gap_note(&g, 0, T0 + 100);
	CHECK(g.n == 1 && g.sum == 100, "a clock that stood still counted a gap: n %u, sum %llu", g.n,
	      (unsigned long long)g.sum);
	rtw_rx_stamp_gap_note(&g, 0, T0 - 3000000000ull);
	CHECK(g.n == 1 && g.max == 100 && g.sum == 100, "a clock set back counted a gap: n %u, max %llu", g.n,
	      (unsigned long long)g.max);
	CHECK(g.last == T0 - 3000000000ull, "a clock set back: the chain does not go on from the new reading");
	rtw_rx_stamp_gap_note(&g, 0, T0 - 3000000000ull + 30);
	CHECK(g.n == 2 && g.max == 100 && g.sum == 130, "the gap behind a clock set back: n %u, max %llu, sum %llu", g.n,
	      (unsigned long long)g.max, (unsigned long long)g.sum);
}

/* days of capture: the count is full, the sum is far above 32 bits */
static void test_full(void)
{
	struct rtw_rx_stamp_gap g;
	const u64 each = 250000;	/* 250 us */

	memset(&g, 0, sizeof(g));
	g.last = T0;
	g.n = 0xffffffffu;
	g.sum = each * 0xffffffffull;
	g.max = 9 * each;
	CHECK(rtw_rx_stamp_gap_mean(&g) == each, "mean of a full count is %llu, want %llu",
	      (unsigned long long)rtw_rx_stamp_gap_mean(&g), (unsigned long long)each);

	rtw_rx_stamp_gap_note(&g, 0, T0 + each);
	CHECK(g.n == 0x80000000u, "a full count plus one gap is %u, want half plus one", g.n);
	CHECK(g.sum == ((each * 0xffffffffull) >> 1) + each, "the sum was not halved with the count");
	CHECK(g.max == 9 * each, "the largest gap changed with the halving");
	CHECK(rtw_rx_stamp_gap_mean(&g) == each, "mean behind the halving is %llu, want %llu",
	      (unsigned long long)rtw_rx_stamp_gap_mean(&g), (unsigned long long)each);

	/* one short of full: no halving yet */
	memset(&g, 0, sizeof(g));
	g.last = T0;
	g.n = 0xfffffffeu;
	g.sum = each * 0xfffffffeull;
	rtw_rx_stamp_gap_note(&g, 0, T0 + each);
	CHECK(g.n == 0xffffffffu && g.sum == each * 0xffffffffull, "one short of a full count was halved: n %u", g.n);
}

int main(void)
{
	test_wanted();
	test_chain();
	test_break();
	test_write();
	test_clock();
	test_full();

	if (failures) {
		printf("%d of %d checks failed\n", failures, checks);
		return 1;
	}
	printf("rx-stamp-test: %d checks passed\n", checks);
	return 0;
}
