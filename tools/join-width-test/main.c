// SPDX-License-Identifier: GPL-2.0
/*
 * User-space test of include/rtw_join_width.h: when a join waits for its
 * first beacon 20 MHz wide, and how it gets from there to the AP's width and
 * to its authentication.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef uint8_t u8;
typedef uint32_t u32;

#include "rtw_join_width.h"

static unsigned long t_checks, t_failures;

#define CHECK(cond) \
	do { \
		t_checks++; \
		if (!(cond)) { \
			t_failures++; \
			fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
		} \
	} while (0)

#define BW20 0
#define BW40 1
#define BW80 2
#define BW160 3

static void test_starts_narrow(void)
{
	int c;

	/* a station by itself joining a 40 or 80 MHz AP, the option on */
	CHECK(rtw_join_starts_narrow(1, 1, 1, BW80) == 1);
	CHECK(rtw_join_starts_narrow(1, 1, 1, BW40) == 1);
	CHECK(rtw_join_starts_narrow(1, 1, 1, BW160) == 1);
	/* a 20 MHz AP has nothing to widen to */
	CHECK(rtw_join_starts_narrow(1, 1, 1, BW20) == 0);
	/* the option off: as the driver always did */
	CHECK(rtw_join_starts_narrow(0, 1, 1, BW80) == 0);
	/* an ad hoc join does not wait for a beacon */
	CHECK(rtw_join_starts_narrow(1, 0, 1, BW40) == 0);
	/* another interface holds the channel at its width */
	CHECK(rtw_join_starts_narrow(1, 1, 0, BW80) == 0);

	for (c = 0; c < 32; c++) {
		int option = c & 1, ess = (c >> 1) & 1, alone = (c >> 2) & 1;
		u8 bw = (u8)(c >> 3);

		CHECK(rtw_join_starts_narrow(option, ess, alone, bw) == (option && ess && alone && bw != BW20));
	}

	CHECK(rtw_join_begin(1) == RTW_JOIN_NARROW);
	CHECK(rtw_join_begin(0) == RTW_JOIN_WIDE);
}

static void test_states(void)
{
	u8 s;

	/* a join tuned wide from the start: the beacon starts the authentication, every time it is asked */
	s = rtw_join_begin(0);
	CHECK(rtw_join_on_beacon(&s) == RTW_JOIN_BCN_AUTH && s == RTW_JOIN_WIDE);
	CHECK(rtw_join_on_beacon(&s) == RTW_JOIN_BCN_AUTH && s == RTW_JOIN_WIDE);
	/* and a queued widening of an older join has nothing to do with it */
	CHECK(!rtw_join_widen_due(s, 1));

	/* a narrow join: the first beacon asks for the widening, once */
	s = rtw_join_begin(1);
	CHECK(!rtw_join_widen_due(s, 1));		/* no beacon yet: a stale step does not tune */
	CHECK(rtw_join_on_beacon(&s) == RTW_JOIN_BCN_WIDEN && s == RTW_JOIN_WIDENING);
	CHECK(rtw_join_on_beacon(&s) == RTW_JOIN_BCN_NONE && s == RTW_JOIN_WIDENING);
	CHECK(rtw_join_on_beacon(&s) == RTW_JOIN_BCN_NONE && s == RTW_JOIN_WIDENING);
	/* the step's turn: it tunes, and the authentication starts */
	CHECK(rtw_join_widen_due(s, 1));
	CHECK(rtw_join_widened(&s, 1) == 1 && s == RTW_JOIN_WIDE);
	/* a second step queued for the same join finds it done */
	CHECK(!rtw_join_widen_due(s, 1));

	/* the join timed out or was aborted before the step's turn: no tuning */
	s = rtw_join_begin(1);
	CHECK(rtw_join_on_beacon(&s) == RTW_JOIN_BCN_WIDEN);
	CHECK(!rtw_join_widen_due(s, 0));
	/* or while it tuned: the radio is wide, and no authentication starts */
	CHECK(rtw_join_widen_due(s, 1));
	CHECK(rtw_join_widened(&s, 0) == 0 && s == RTW_JOIN_WIDE);

	/* the widening could not be queued: the next beacon asks again */
	s = rtw_join_begin(1);
	CHECK(rtw_join_on_beacon(&s) == RTW_JOIN_BCN_WIDEN);
	rtw_join_widen_not_queued(&s);
	CHECK(s == RTW_JOIN_NARROW);
	CHECK(rtw_join_on_beacon(&s) == RTW_JOIN_BCN_WIDEN && s == RTW_JOIN_WIDENING);
	/* only a join that asked goes back to waiting */
	s = RTW_JOIN_WIDE;
	rtw_join_widen_not_queued(&s);
	CHECK(s == RTW_JOIN_WIDE);
	s = RTW_JOIN_NARROW;
	rtw_join_widen_not_queued(&s);
	CHECK(s == RTW_JOIN_NARROW);

	/*
	 * A step queued by a join that is over, and the next join's state:
	 * no beacon yet, nothing; beacon in, it is that join's own widening.
	 */
	s = rtw_join_begin(1);
	CHECK(rtw_join_on_beacon(&s) == RTW_JOIN_BCN_WIDEN);	/* the old join queues */
	s = rtw_join_begin(1);					/* the next join begins */
	CHECK(!rtw_join_widen_due(s, 1));			/* the old step runs: nothing */
	CHECK(rtw_join_on_beacon(&s) == RTW_JOIN_BCN_WIDEN);	/* the next join's beacon */
	CHECK(rtw_join_widen_due(s, 1));
}

static u32 rnd_state = 0x8814a193u;

static u32 rnd(void)
{
	rnd_state ^= rnd_state << 13;
	rnd_state ^= rnd_state >> 17;
	rnd_state ^= rnd_state << 5;
	return rnd_state;
}

/*
 * Random histories, run the way the driver uses the rule, against what must
 * hold whatever the order of events: the authentication of a join starts at
 * most once, never while the radio is still tuned narrow, and a join that
 * keeps waiting and whose steps run does get there.
 */
static void test_random(unsigned long rounds)
{
	u8 s = RTW_JOIN_WIDE, was;
	int waiting = 0;	/* the join waits for its first beacon */
	int wide = 1;		/* the radio is tuned to the link's width */
	int auths = 0;		/* authentications started in this join */
	int queued = 0;		/* widening steps in the command queue */
	int asked = 0;		/* this join has a step queued that has not run */
	unsigned long r;

	for (r = 0; r < rounds; r++) {
		switch (rnd() % 8) {
		case 0: { /* a join begins */
			int narrow = rnd() & 1;

			s = rtw_join_begin(narrow);
			waiting = 1;
			wide = !narrow;
			auths = 0;
			asked = 0;
			break;
		}
		case 1: /* a beacon of the AP */
		case 2:
		case 3:
			if (!waiting)
				break;
			was = s;
			switch (rtw_join_on_beacon(&s)) {
			case RTW_JOIN_BCN_AUTH:
				CHECK(wide);
				CHECK(was == RTW_JOIN_WIDE);
				auths++;
				waiting = 0;
				break;
			case RTW_JOIN_BCN_WIDEN:
				CHECK(!wide && !asked);
				if (queued < 4 && (rnd() % 8)) {
					queued++;
					asked = 1;
				} else {
					rtw_join_widen_not_queued(&s);
					CHECK(s == RTW_JOIN_NARROW);
				}
				break;
			default:
				/* a step of this join is on its way */
				CHECK(asked && !wide && s == was);
				break;
			}
			break;
		case 4: /* a queued step's turn */
		case 5:
			if (!queued)
				break;
			queued--;
			was = s;
			if (rtw_join_widen_due(s, waiting)) {
				int still = waiting && (rnd() % 8);

				CHECK(asked && !wide);
				wide = 1;
				asked = 0;
				if (!still)
					waiting = 0;
				if (rtw_join_widened(&s, still)) {
					CHECK(still);
					auths++;
					waiting = 0;
				}
				CHECK(s == RTW_JOIN_WIDE);
			} else {
				/* not this join's, or the join is over: nothing is tuned */
				CHECK(s == was);
				CHECK(!(asked && waiting && s == RTW_JOIN_WIDENING));
			}
			break;
		case 6: /* the join times out or is aborted */
			waiting = 0;
			break;
		default:
			break;
		}
		CHECK(auths <= 1);
		/* a join that waits wide has no step it depends on; one that waits narrow has not authenticated */
		if (waiting && !wide)
			CHECK(auths == 0 && s != RTW_JOIN_WIDE);
		if (waiting && wide)
			CHECK(s == RTW_JOIN_WIDE);
	}
}

int main(void)
{
	test_starts_narrow();
	test_states();
	test_random(2000000);

	printf("join-width-test: %lu checks, %lu failures\n", t_checks, t_failures);
	return t_failures ? 1 : 0;
}
