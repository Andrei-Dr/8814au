// SPDX-License-Identifier: GPL-2.0
/*
 * Tests of include/rtw_ra_rpt.h: the firmware's rate-adaptation reports as
 * running totals. See the Makefile.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef uint8_t u8;
typedef uint64_t u64;

#include "rtw_ra_rpt.h"

static unsigned long t_checks, t_failures;

#define CHECK(cond) \
	do { \
		t_checks++; \
		if (!(cond)) { \
			t_failures++; \
			fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
		} \
	} while (0)

static u64 sum(const u64 *v, int n)
{
	u64 s = 0;
	int i;

	for (i = 0; i < n; i++)
		s += v[i];
	return s;
}

static struct rtw_ra_rpt_acc fresh(void)
{
	struct rtw_ra_rpt_acc a;

	/* what init leaves must not depend on what was there */
	memset(&a, 7, sizeof(a));
	rtw_ra_rpt_init(&a);
	return a;
}

static void test_init(void)
{
	struct rtw_ra_rpt_acc a = fresh();

	CHECK(a.reports == 0);
	CHECK(sum(a.rsn, RTW_RA_RSN_NUM) == 0);
	CHECK(sum(a.nss, RTW_RA_NSS_NUM) == 0);
	CHECK(sum(a.bw, RTW_RA_BW_NUM) == 0);
	/* no report has said a PER yet: not a PER of 0 */
	CHECK(a.per == RTW_RA_NONE);
}

static void test_reasons(void)
{
	static const struct { u8 byte; int idx; } map[] = {
		{ 0xff, RTW_RA_RSN_FIXED }, { 1, RTW_RA_RSN_TRY_OK }, { 2, RTW_RA_RSN_TRY_FAIL },
		{ 3, RTW_RA_RSN_RATE_BACK }, { 4, RTW_RA_RSN_START_RSSI }, { 5, RTW_RA_RSN_TRY },
		{ 0, -1 }, { 6, -1 }, { 0x7f, -1 }, { 0xfe, -1 },
	};
	unsigned int i;

	for (i = 0; i < sizeof(map) / sizeof(map[0]); i++)
		CHECK(rtw_ra_rsn_index(map[i].byte) == map[i].idx);
	for (i = 0; i < sizeof(map) / sizeof(map[0]); i++) {
		struct rtw_ra_rpt_acc a = fresh();
		int r;

		rtw_ra_rpt_add(&a, map[i].byte, 1, RTW_RA_NONE, RTW_RA_NONE);
		CHECK(a.reports == 1);
		for (r = 0; r < RTW_RA_RSN_NUM; r++)
			CHECK(a.rsn[r] == (r == map[i].idx));
	}
}

static void test_streams_and_widths(void)
{
	struct rtw_ra_rpt_acc a = fresh();

	/* a 4-byte report: a reason and a rate, no PER, no width */
	rtw_ra_rpt_add(&a, 1, 2, RTW_RA_NONE, RTW_RA_NONE);
	CHECK(a.reports == 1 && a.nss[1] == 1 && a.nss[0] == 0 && a.nss[2] == 0);
	CHECK(sum(a.bw, RTW_RA_BW_NUM) == 0);
	CHECK(a.per == RTW_RA_NONE);

	/* 7-byte reports at each width and stream count */
	rtw_ra_rpt_add(&a, 3, 1, 10, 0);
	rtw_ra_rpt_add(&a, 3, 3, 20, 1);
	rtw_ra_rpt_add(&a, 3, 3, 30, 2);
	CHECK(a.reports == 4);
	CHECK(a.nss[0] == 1 && a.nss[1] == 1 && a.nss[2] == 2);
	CHECK(a.bw[0] == 1 && a.bw[1] == 1 && a.bw[2] == 1);
	CHECK(a.rsn[RTW_RA_RSN_RATE_BACK] == 3 && a.rsn[RTW_RA_RSN_TRY_OK] == 1);

	/* streams and widths outside the counted ones are counted as reports only */
	rtw_ra_rpt_add(&a, 0, 0, RTW_RA_NONE, 3);
	rtw_ra_rpt_add(&a, 0, 4, RTW_RA_NONE, 0xfe);
	CHECK(a.reports == 6);
	CHECK(sum(a.nss, RTW_RA_NSS_NUM) == 4);
	CHECK(sum(a.bw, RTW_RA_BW_NUM) == 3);
	CHECK(sum(a.rsn, RTW_RA_RSN_NUM) == 4);
}

static void test_per(void)
{
	struct rtw_ra_rpt_acc a = fresh();

	rtw_ra_rpt_add(&a, 1, 1, 42, 0);
	CHECK(a.per == 42);
	/* the last report that carried one wins */
	rtw_ra_rpt_add(&a, 1, 1, 0, 0);
	CHECK(a.per == 0);
	rtw_ra_rpt_add(&a, 1, 1, 99, 2);
	CHECK(a.per == 99);
	/* a report without one leaves it */
	rtw_ra_rpt_add(&a, 1, 1, RTW_RA_NONE, RTW_RA_NONE);
	CHECK(a.per == 99);
}

static void test_long_run(void)
{
	struct rtw_ra_rpt_acc a = fresh();
	unsigned long i;

	/* more than 2^16 reports: no counter is narrower than the total */
	for (i = 0; i < 70000; i++)
		rtw_ra_rpt_add(&a, (u8)(i % 7), (u8)(i % 3 + 1), (u8)(i % 101), (u8)(i % 3));
	CHECK(a.reports == 70000);
	CHECK(sum(a.nss, RTW_RA_NSS_NUM) == 70000);
	CHECK(sum(a.bw, RTW_RA_BW_NUM) == 70000);
	/* bytes 1-5 of 0-6 are reasons: 5 of every 7 */
	CHECK(sum(a.rsn, RTW_RA_RSN_NUM) == 50000);
	CHECK(a.per == (u8)(69999 % 101));
}

int main(void)
{
	test_init();
	test_reasons();
	test_streams_and_widths();
	test_per();
	test_long_run();
	printf("ra-report-test: %lu of %lu checks failed\n", t_failures, t_checks);
	return t_failures ? 1 : 0;
}
