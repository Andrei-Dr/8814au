// SPDX-License-Identifier: GPL-2.0
/*
 * Tests of include/rtw_txpwr_user.h: what a TX power request does to the
 * index offset of a rate. See the Makefile.
 */
#include <stdint.h>
#include <stdio.h>

typedef uint8_t u8;
typedef int16_t s16;
typedef int32_t s32;

#include "rtw_txpwr_user.h"

static unsigned long t_checks, t_failures;

#define CHECK(cond) \
	do { \
		t_checks++; \
		if (!(cond)) { \
			t_failures++; \
			fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
		} \
	} while (0)

#define PDBM 2	/* index steps per dB on this chip */
#define NONE 63	/* no regulatory limit: the chip's highest index */

static s32 min2(s32 a, s32 b) { return a < b ? a : b; }

/* floor(mbm * pdbm / 100) the slow way */
static s32 steps_model(s32 mbm, int pdbm)
{
	s32 v = mbm * pdbm, q = v / 100;

	if (v < 0 && q * 100 != v)
		q--;
	return q;
}

static void test_fixed(void)
{
	struct rtw_txpwr_user u = { RTW_TXPWR_AUTO, 0 };

	/* dBm to index steps: half a dB each, rounded down, also below zero */
	CHECK(rtw_txpwr_mbm_to_steps(2000, PDBM) == 40);
	CHECK(rtw_txpwr_mbm_to_steps(2049, PDBM) == 40);
	CHECK(rtw_txpwr_mbm_to_steps(2050, PDBM) == 41);
	CHECK(rtw_txpwr_mbm_to_steps(0, PDBM) == 0);
	CHECK(rtw_txpwr_mbm_to_steps(-1, PDBM) == -1);
	CHECK(rtw_txpwr_mbm_to_steps(-50, PDBM) == -1);
	CHECK(rtw_txpwr_mbm_to_steps(-51, PDBM) == -2);
	CHECK(rtw_txpwr_steps_to_mbm(41, PDBM) == 2050);
	CHECK(rtw_txpwr_steps_to_mbm(-3, PDBM) == -150);

	/* automatic: what the table gives the rate, under the limit, plus the default's steps */
	CHECK(rtw_txpwr_offset(&u, 0, NONE, 36, 1, PDBM) == 0 + RTW_TXPWR_AUTO_BOOST);
	CHECK(rtw_txpwr_offset(&u, 6, NONE, 36, 1, PDBM) == 6 + RTW_TXPWR_AUTO_BOOST);
	CHECK(rtw_txpwr_offset(&u, 6, 2, 36, 1, PDBM) == 2 + RTW_TXPWR_AUTO_BOOST);
	CHECK(rtw_txpwr_offset(&u, -4, 2, 36, 1, PDBM) == -4 + RTW_TXPWR_AUTO_BOOST);
	/* the same with no base power known */
	CHECK(rtw_txpwr_offset(&u, 6, 2, 0, 0, PDBM) == 2 + RTW_TXPWR_AUTO_BOOST);

	/* a limit of 15 dBm over a base of 18 dBm: 3 dB under the base, where the table is above that */
	u.type = RTW_TXPWR_LIMITED;
	u.mbm = 1500;
	CHECK(rtw_txpwr_offset(&u, 0, NONE, 36, 1, PDBM) == -6);
	CHECK(rtw_txpwr_offset(&u, 6, NONE, 36, 1, PDBM) == -6);
	CHECK(rtw_txpwr_offset(&u, -10, NONE, 36, 1, PDBM) == -10 + RTW_TXPWR_AUTO_BOOST);
	/* a limit above everything changes nothing */
	u.mbm = 4000;
	CHECK(rtw_txpwr_offset(&u, 6, 2, 36, 1, PDBM) == 2 + RTW_TXPWR_AUTO_BOOST);
	CHECK(rtw_txpwr_offset(&u, 6, NONE, 36, 1, PDBM) == 6 + RTW_TXPWR_AUTO_BOOST);

	/* fixed 20 dBm over a base of 18 dBm: 2 dB over the base for every rate, whatever the table says */
	u.type = RTW_TXPWR_FIXED;
	u.mbm = 2000;
	CHECK(rtw_txpwr_offset(&u, 0, NONE, 36, 1, PDBM) == 4);
	CHECK(rtw_txpwr_offset(&u, 6, NONE, 36, 1, PDBM) == 4);
	CHECK(rtw_txpwr_offset(&u, -4, NONE, 36, 1, PDBM) == 4);
	/* under the regulatory limit when there is one */
	CHECK(rtw_txpwr_offset(&u, 6, 2, 36, 1, PDBM) == 2);
	CHECK(rtw_txpwr_offset(&u, 6, -8, 36, 1, PDBM) == -8);
	/* fixed below the base lowers every rate */
	u.mbm = 1000;
	CHECK(rtw_txpwr_offset(&u, 6, 2, 36, 1, PDBM) == -16);
	/* fixed far above: bounded, so that the index sum cannot wrap */
	u.mbm = 30000;
	CHECK(rtw_txpwr_offset(&u, 0, NONE, 36, 1, PDBM) == NONE);
	CHECK(rtw_txpwr_offset(&u, 0, 1000, 36, 1, PDBM) == RTW_TXPWR_OFFSET_MAX);
	u.mbm = -30000;
	CHECK(rtw_txpwr_offset(&u, 0, NONE, 36, 1, PDBM) == -RTW_TXPWR_OFFSET_MAX);

	/* a request in dBm with no base power known cannot be mapped: the table's power */
	u.type = RTW_TXPWR_FIXED;
	u.mbm = 1000;
	CHECK(rtw_txpwr_offset(&u, 6, 2, 0, 0, PDBM) == 2 + RTW_TXPWR_AUTO_BOOST);
	u.type = RTW_TXPWR_LIMITED;
	CHECK(rtw_txpwr_offset(&u, 6, 2, 0, 0, PDBM) == 2 + RTW_TXPWR_AUTO_BOOST);
}

/* every request over a grid of table values, limits and bases, against the rule written out */
static void test_grid(void)
{
	static const s16 limits[] = { NONE, 20, 6, 2, 0, -3, -12 };
	struct rtw_txpwr_user u;
	s32 mbm, want, table, cap;
	s16 by_rate, base, got;
	unsigned int l;
	int type, pdbm;

	for (pdbm = 1; pdbm <= 4; pdbm++)
	for (type = RTW_TXPWR_AUTO; type <= RTW_TXPWR_FIXED; type++)
	for (mbm = -1000; mbm <= 4000; mbm += 37)
	for (by_rate = -12; by_rate <= 12; by_rate += 3)
	for (base = 20; base <= 48; base += 7)
	for (l = 0; l < sizeof(limits) / sizeof(limits[0]); l++) {
		u.type = (u8)type;
		u.mbm = mbm;
		CHECK(rtw_txpwr_mbm_to_steps(mbm, (u8)pdbm) == steps_model(mbm, pdbm));
		table = min2(by_rate, limits[l]) + RTW_TXPWR_AUTO_BOOST;
		cap = steps_model(mbm, pdbm) - base;
		if (type == RTW_TXPWR_AUTO)
			want = table;
		else if (type == RTW_TXPWR_LIMITED)
			want = min2(table, cap);
		else
			want = min2(cap, limits[l]);
		got = rtw_txpwr_offset(&u, by_rate, limits[l], base, 1, (u8)pdbm);
		CHECK(got == want);
		/* a request never lifts a rate over its regulatory limit (the default's steps aside) */
		if (limits[l] != NONE)
			CHECK(got <= limits[l] + (type == RTW_TXPWR_FIXED ? 0 : RTW_TXPWR_AUTO_BOOST));
		/* a limit request never raises a rate */
		if (type == RTW_TXPWR_LIMITED)
			CHECK(got <= table);
	}
}

int main(void)
{
	test_fixed();
	test_grid();

	printf("%lu checks, %lu failures\n", t_checks, t_failures);
	return t_failures ? 1 : 0;
}
