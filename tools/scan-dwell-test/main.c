// SPDX-License-Identifier: GPL-2.0
/*
 * Tests of the dwell per channel a scan request names (include/rtw_scan_dwell.h):
 * usage scan_dwell_test. Every u16 dwell in TUs against an independent
 * statement of the rule: the ms are the TUs times 1.024, rounded up, and a
 * dwell whose ms do not fit in 16 bits is refused with the output untouched.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

typedef uint16_t u16;
typedef uint32_t u32;

#include "rtw_scan_dwell.h"

static unsigned long t_checks, t_failures;

#define CHECK(cond) \
	do { \
		t_checks++; \
		if (!(cond)) { \
			t_failures++; \
			if (t_failures <= 40) \
				fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond); \
		} \
	} while (0)

/* the rule, worked out in us: the smallest whole ms that is not shorter than tu TUs */
static long model_ms(unsigned tu)
{
	unsigned long us = (unsigned long)tu * 1024;
	unsigned long ms = us / 1000 + (us % 1000 != 0);

	return ms > 65535 ? -1 : (long)ms;
}

static int dwell(unsigned tu, u16 *ms)
{
	return rtw_scan_dwell_ms((u16)tu, ms);
}

static void test_fixed(void)
{
	u16 ms = 7;

	CHECK(dwell(0, &ms) == 0 && ms == 0);		/* names no dwell: the survey's own */
	CHECK(dwell(1, &ms) == 0 && ms == 2);		/* 1.024 ms, never shortened to 1 */
	CHECK(dwell(50, &ms) == 0 && ms == 52);		/* 51.2 ms */
	CHECK(dwell(100, &ms) == 0 && ms == 103);	/* 102.4 ms */
	CHECK(dwell(125, &ms) == 0 && ms == 128);	/* exactly 128 ms */
	CHECK(dwell(63999, &ms) == 0 && ms == 65535);	/* the longest the u16 holds */
	ms = 7;
	CHECK(dwell(64000, &ms) == -1 && ms == 7);	/* 65536 ms: refused, not clamped */
	CHECK(dwell(65535, &ms) == -1 && ms == 7);
}

static void test_every_tu(void)
{
	unsigned tu;

	for (tu = 0; tu <= 0xffff; tu++) {
		long want = model_ms(tu);
		u16 ms = 0x5a5a;
		int r = dwell(tu, &ms);

		if (want < 0)
			CHECK(r == -1 && ms == 0x5a5a);
		else
			CHECK(r == 0 && ms == want);
	}
}

/*
 * A request that gets no survey (the interface is busy, or inside a scan
 * hold-off): one that named a dwell was not carried out, and is reported
 * aborted; one that named none keeps its answer, complete from the last
 * survey's results unless it was refused.
 */
static void test_unrun(void)
{
	unsigned ms;

	CHECK(rtw_scan_unrun_aborted(0, 0) == 0);
	CHECK(rtw_scan_unrun_aborted(1, 0) == 1);
	CHECK(rtw_scan_unrun_aborted(0, 103) == 1);
	CHECK(rtw_scan_unrun_aborted(1, 103) == 1);
	for (ms = 1; ms <= 0xffff; ms++)
		CHECK(rtw_scan_unrun_aborted(0, (u16)ms) == 1 && rtw_scan_unrun_aborted(1, (u16)ms) == 1);
}

/*
 * The antenna-diversity baseline pass of a survey: half the survey's own
 * time on a channel, and the whole of a dwell the request named.
 */
static void test_baseline(void)
{
	unsigned ms;

	CHECK(rtw_scan_bl_ms(100, 0) == 50);
	CHECK(rtw_scan_bl_ms(101, 0) == 50);
	CHECK(rtw_scan_bl_ms(1, 0) == 0);
	CHECK(rtw_scan_bl_ms(103, 103) == 103);
	CHECK(rtw_scan_bl_ms(1, 1) == 1);
	for (ms = 1; ms <= 0xffff; ms++)
		CHECK(rtw_scan_bl_ms((u16)ms, (u16)ms) == ms && rtw_scan_bl_ms((u16)ms, 0) == ms / 2);
}

int main(void)
{
	test_fixed();
	test_every_tu();
	test_unrun();
	test_baseline();
	if (t_failures) {
		fprintf(stderr, "scan-dwell-test: %lu of %lu checks FAILED\n", t_failures, t_checks);
		return 1;
	}
	printf("scan-dwell-test: %lu checks passed\n", t_checks);
	return 0;
}
