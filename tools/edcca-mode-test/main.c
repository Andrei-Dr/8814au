// SPDX-License-Identifier: GPL-2.0
/*
 * User-space test of include/rtw_edcca_mode.h: the EDCCA mode in force for
 * every setting of rtw_adaptivity_en and every regulation a channel plan
 * carries. 0 is normal, 1 is ETSI adaptivity, 2 is auto: ETSI adaptivity
 * while the plan in force is ETSI and normal otherwise; any other value
 * reads as normal, like the driver runs it. The rule is stateless: the same
 * setting and plan answer the same mode every time, whatever came before.
 */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

typedef uint8_t u8;

#include "rtw_edcca_mode.h"

static unsigned long t_checks, t_failures;

#define CHECK(cond) \
	do { \
		t_checks++; \
		if (!(cond)) { \
			t_failures++; \
			fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
		} \
	} while (0)

/* The regulations a channel plan carries, as include/rtw_rf.h numbers them. */
enum {
	REGD_NONE = 0,
	REGD_FCC = 1,
	REGD_MKK = 2,
	REGD_ETSI = 3,
	REGD_IC = 4,
	REGD_KCC = 5,
	REGD_ACMA = 6,
	REGD_CHILE = 7,
	REGD_MEXICO = 8,
	REGD_WW = 9,
};

/* The rule as the test reads it, with nothing shared with the header. */
static u8 model(u8 user, u8 plan_regd)
{
	if (user == 2)
		return plan_regd == REGD_ETSI ? 1 : 0;
	if (user == 1)
		return 1;
	return 0;	/* 0 and every other value: normal */
}

/* The pairs the driver names, one table row at a time. */
static void table_cases(void)
{
	static const u8 plans_all[] = { REGD_FCC, REGD_MKK, REGD_ETSI, REGD_NONE, REGD_WW, REGD_KCC };
	static const u8 plans_named[] = { REGD_FCC, REGD_MKK, REGD_ETSI, REGD_NONE, REGD_WW };
	static const u8 plans_not_etsi[] = { REGD_FCC, REGD_MKK, REGD_NONE, REGD_WW, REGD_IC, REGD_MEXICO, 255 };
	static const u8 users_invalid[] = { 3, 7, 255 };
	static const u8 plans_two[] = { REGD_ETSI, REGD_FCC };
	size_t i;

	/* 0 normal, whatever the plan */
	for (i = 0; i < sizeof(plans_all); i++)
		CHECK(rtw_edcca_mode_eff(0, plans_all[i]) == 0);

	/* 1 ETSI adaptivity, whatever the plan */
	for (i = 0; i < sizeof(plans_named); i++)
		CHECK(rtw_edcca_mode_eff(1, plans_named[i]) == 1);

	/* 2 auto: ETSI adaptivity on an ETSI plan */
	CHECK(rtw_edcca_mode_eff(2, REGD_ETSI) == 1);

	/* 2 auto: normal on every other plan, named and unnamed */
	for (i = 0; i < sizeof(plans_not_etsi); i++)
		CHECK(rtw_edcca_mode_eff(2, plans_not_etsi[i]) == 0);

	/* any other value behaves as normal, on an ETSI plan as on any other */
	for (i = 0; i < sizeof(users_invalid); i++) {
		CHECK(rtw_edcca_mode_eff(users_invalid[i], REGD_ETSI) == 0);
		CHECK(rtw_edcca_mode_eff(users_invalid[i], REGD_FCC) == 0);
	}
	for (i = 0; i < sizeof(plans_two); i++)
		CHECK(rtw_edcca_mode_eff(3, plans_two[i]) == 0);
}

/* Every setting and plan value against the model. */
static void every_pair(void)
{
	int user, plan_regd;

	for (user = 0; user <= 255; user++) {
		for (plan_regd = 0; plan_regd <= 255; plan_regd++) {
			u8 eff = rtw_edcca_mode_eff((u8)user, (u8)plan_regd);

			CHECK(eff == model((u8)user, (u8)plan_regd));
			CHECK(eff == 0 || eff == 1);	/* a mode phydm knows */
		}
	}
}

/*
 * The tick recomputes the mode before it runs phydm: a plan change takes
 * hold at once, in both directions, and a mode that came back is the mode
 * that was there before it. Nothing between the calls is remembered.
 */
static void plan_changes(void)
{
	int i;

	CHECK(rtw_edcca_mode_eff(2, REGD_ETSI) == 1);
	CHECK(rtw_edcca_mode_eff(2, REGD_FCC) == 0);
	CHECK(rtw_edcca_mode_eff(2, REGD_ETSI) == 1);

	/* interleaved with the settings that do not look at the plan */
	for (i = 0; i < 8; i++) {
		if (i & 1)
			CHECK(rtw_edcca_mode_eff(2, REGD_FCC) == 0);
		else
			CHECK(rtw_edcca_mode_eff(2, REGD_ETSI) == 1);
		CHECK(rtw_edcca_mode_eff(0, REGD_ETSI) == 0);
		CHECK(rtw_edcca_mode_eff(1, REGD_FCC) == 1);
	}

	/* the same answer to the same pair, however often it is asked */
	for (i = 0; i < 4; i++) {
		CHECK(rtw_edcca_mode_eff(2, REGD_ETSI) == 1);
		CHECK(rtw_edcca_mode_eff(2, REGD_MKK) == 0);
	}
}

int main(void)
{
	table_cases();
	every_pair();
	plan_changes();

	printf("%lu checks, %lu failures\n", t_checks, t_failures);
	return t_failures != 0;
}
