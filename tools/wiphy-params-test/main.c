// SPDX-License-Identifier: GPL-2.0
/*
 * User-space test of include/rtw_wiphy_params.h: what cfg80211's
 * set_wiphy_params may ask of the driver (the retry limits, the RTS and the
 * fragmentation threshold, and the rest it refuses), the RTS threshold kept
 * for the transmit path and shown in the wiphy, and the retry limit in force.
 */
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;

#include "rtw_wiphy_params.h"

static unsigned long t_checks, t_failures;

#define CHECK(cond) \
	do { \
		t_checks++; \
		if (!(cond)) { \
			t_failures++; \
			fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
		} \
	} while (0)

#define FRAG_MAX 2346	/* MAX_FRAG_THRESHOLD of include/ieee80211.h */

static int check(struct rtw_wiphy_params p)
{
	return rtw_wiphy_params_check(&p, FRAG_MAX);
}

static void test_retry(void)
{
	struct rtw_wiphy_params p;
	int v;

	for (v = 0; v <= 255; v++) {
		memset(&p, 0, sizeof(p));
		p.set_retry_short = 1;
		p.retry_short = (u8)v;
		CHECK(check(p) == (v >= 1 && v <= 63 ? 0 : -EINVAL));
		memset(&p, 0, sizeof(p));
		p.set_retry_long = 1;
		p.retry_long = (u8)v;
		CHECK(check(p) == (v >= 1 && v <= 63 ? 0 : -EINVAL));
	}
	/* a value not asked for is not read */
	memset(&p, 0, sizeof(p));
	p.retry_short = 0;
	p.retry_long = 200;
	CHECK(check(p) == 0);
	/* each limit by itself */
	p.set_retry_short = 1;
	p.retry_short = 7;
	CHECK(check(p) == 0);
	p.set_retry_long = 1;
	CHECK(check(p) == -EINVAL);
	p.retry_long = 63;
	CHECK(check(p) == 0);
	p.retry_short = 64;
	CHECK(check(p) == -EINVAL);
}

static void test_rts(void)
{
	struct rtw_wiphy_params p;

	memset(&p, 0, sizeof(p));
	p.set_rts = 1;
	p.rts = RTW_WIPHY_THRESH_OFF;
	CHECK(check(p) == 0);
	p.rts = 0;
	CHECK(check(p) == 0);
	p.rts = 500;
	CHECK(check(p) == 0);
	p.rts = 2347;
	CHECK(check(p) == 0);
	p.rts = 0xffff;
	CHECK(check(p) == 0);
	p.rts = 0x10000;
	CHECK(check(p) == -EINVAL);
	p.rts = 0xfffffffeU;
	CHECK(check(p) == -EINVAL);
	/* not asked for: not read */
	p.set_rts = 0;
	CHECK(check(p) == 0);

	CHECK(rtw_rts_thresh_from_wiphy(RTW_WIPHY_THRESH_OFF) == RTW_RTS_THRESH_OFF);
	CHECK(rtw_rts_thresh_from_wiphy(500) == 500);
	CHECK(rtw_rts_thresh_from_wiphy(2347) == 2347);
	CHECK(rtw_rts_thresh_from_wiphy(0) == 0);
	/* a threshold above the longest frame (MAX_FRAG_THRESHOLD) adds RTS to no frame: the wiphy reads off */
	CHECK(rtw_rts_thresh_to_wiphy(RTW_RTS_THRESH_OFF, FRAG_MAX) == RTW_WIPHY_THRESH_OFF);
	CHECK(rtw_rts_thresh_to_wiphy(2347, FRAG_MAX) == RTW_WIPHY_THRESH_OFF);
	CHECK(rtw_rts_thresh_to_wiphy(0xfffe, FRAG_MAX) == RTW_WIPHY_THRESH_OFF);
	CHECK(rtw_rts_thresh_to_wiphy(2346, FRAG_MAX) == 2346);
	CHECK(rtw_rts_thresh_to_wiphy(500, FRAG_MAX) == 500);
	CHECK(rtw_rts_thresh_to_wiphy(0, FRAG_MAX) == 0);
}

static void test_frag(void)
{
	struct rtw_wiphy_params p;

	memset(&p, 0, sizeof(p));
	p.set_frag = 1;
	p.frag = RTW_WIPHY_THRESH_OFF;
	CHECK(check(p) == 0);
	p.frag = FRAG_MAX;
	CHECK(check(p) == 0);
	p.frag = FRAG_MAX - 2;
	CHECK(check(p) == -EOPNOTSUPP);
	p.frag = 256;
	CHECK(check(p) == -EOPNOTSUPP);
	p.frag = FRAG_MAX + 2;
	CHECK(check(p) == -EINVAL);
	p.set_frag = 0;
	CHECK(check(p) == 0);
}

static void test_other(void)
{
	struct rtw_wiphy_params p;

	memset(&p, 0, sizeof(p));
	p.other = 1;
	CHECK(check(p) == -EOPNOTSUPP);
	/* refused whole, with values that alone would be taken */
	p.set_retry_short = 1;
	p.retry_short = 7;
	p.set_rts = 1;
	p.rts = 500;
	CHECK(check(p) == -EOPNOTSUPP);
	/* the first refusal decides nothing else: any one refuses the whole */
	p.other = 0;
	p.set_frag = 1;
	p.frag = 256;
	CHECK(check(p) == -EOPNOTSUPP);
	p.frag = RTW_WIPHY_THRESH_OFF;
	CHECK(check(p) == 0);
	memset(&p, 0, sizeof(p));
	CHECK(check(p) == 0);	/* nothing asked: nothing refused */
}

static void test_pick(void)
{
	CHECK(rtw_retry_limit_pick(0, 48) == 48);
	CHECK(rtw_retry_limit_pick(0, 7) == 7);
	CHECK(rtw_retry_limit_pick(7, 48) == 7);
	CHECK(rtw_retry_limit_pick(63, 7) == 63);
	CHECK(rtw_retry_limit_pick(1, 48) == 1);
}

int main(void)
{
	test_retry();
	test_rts();
	test_frag();
	test_other();
	test_pick();

	if (t_failures) {
		fprintf(stderr, "wiphy-params-test: %lu of %lu checks failed\n", t_failures, t_checks);
		return 1;
	}
	printf("wiphy-params-test: %lu checks passed\n", t_checks);
	return 0;
}
