// SPDX-License-Identifier: GPL-2.0
/*
 * Tests of include/rtw_sec_epoch.h: which queued reset of the security state
 * may clear it. See the Makefile.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t u8;
typedef uint32_t u32;

#include "rtw_sec_epoch.h"

static unsigned long t_checks, t_failures;

#define CHECK(cond) \
	do { \
		t_checks++; \
		if (!(cond)) { \
			t_failures++; \
			fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
		} \
	} while (0)

static void test_fixed(void)
{
	struct rtw_sec_epoch e;
	u32 s, s2;

	/* a link ends and nothing follows: the queued reset clears */
	memset(&e, 0, sizeof(e));
	s = rtw_sec_reset_queued(&e);
	CHECK(e.reset_owed);
	CHECK(rtw_sec_reset_due(&e, s));
	CHECK(!e.reset_owed);
	/* a second one queued for the same end clears again: harmless */
	CHECK(rtw_sec_reset_due(&e, s));

	/* the connect begins before the queued reset runs: it clears first, the queued one does not */
	memset(&e, 0, sizeof(e));
	s = rtw_sec_reset_queued(&e);
	CHECK(rtw_sec_connect_begin(&e));
	CHECK(!e.reset_owed);
	CHECK(!rtw_sec_reset_due(&e, s));

	/* the reset ran before the connect began: the connect clears nothing */
	memset(&e, 0, sizeof(e));
	s = rtw_sec_reset_queued(&e);
	CHECK(rtw_sec_reset_due(&e, s));
	CHECK(!rtw_sec_connect_begin(&e));

	/* a connect with no link before it clears nothing, twice in a row */
	memset(&e, 0, sizeof(e));
	CHECK(!rtw_sec_connect_begin(&e));
	CHECK(!rtw_sec_connect_begin(&e));

	/* a reset queued after the connect began is that connect's own (it failed): it clears */
	memset(&e, 0, sizeof(e));
	CHECK(!rtw_sec_connect_begin(&e));
	s = rtw_sec_reset_queued(&e);
	CHECK(rtw_sec_reset_due(&e, s));

	/* a stale reset leaves alone what a newer one owes */
	memset(&e, 0, sizeof(e));
	s = rtw_sec_reset_queued(&e);
	CHECK(rtw_sec_connect_begin(&e));
	s2 = rtw_sec_reset_queued(&e);
	CHECK(!rtw_sec_reset_due(&e, s));
	CHECK(e.reset_owed);
	CHECK(rtw_sec_connect_begin(&e));
	CHECK(!rtw_sec_reset_due(&e, s2));

	/* a join asked for while linked: the reset its disconnect queued is void, and nothing is owed */
	memset(&e, 0, sizeof(e));
	s = rtw_sec_reset_queued(&e);
	rtw_sec_join_asked(&e);
	CHECK(!e.reset_owed);
	CHECK(!rtw_sec_reset_due(&e, s));
	CHECK(!rtw_sec_connect_begin(&e));

	/* the same when the reset is queued between the asking and the issue (a survey came first) */
	memset(&e, 0, sizeof(e));
	rtw_sec_join_asked(&e);
	s = rtw_sec_reset_queued(&e);
	rtw_sec_join_issued(&e);
	CHECK(!e.reset_owed);
	CHECK(!rtw_sec_reset_due(&e, s));

	/* the link of an issued join ends later: its reset clears */
	memset(&e, 0, sizeof(e));
	rtw_sec_join_issued(&e);
	s = rtw_sec_reset_queued(&e);
	CHECK(rtw_sec_reset_due(&e, s));

	/* an issued join that could not start clears its settings */
	memset(&e, 0, sizeof(e));
	CHECK(!rtw_sec_connect_begin(&e));
	rtw_sec_join_issued(&e);
	s = rtw_sec_reset_queued(&e);
	CHECK(rtw_sec_join_failed_due(&e));
	CHECK(!e.reset_owed);
	(void)s;

	/* not when a connect has begun since */
	memset(&e, 0, sizeof(e));
	rtw_sec_join_issued(&e);
	CHECK(!rtw_sec_connect_begin(&e));
	CHECK(!rtw_sec_join_failed_due(&e));

	/* nor when another join was asked for since, and what is owed then stays owed */
	memset(&e, 0, sizeof(e));
	rtw_sec_join_issued(&e);
	rtw_sec_join_asked(&e);
	s = rtw_sec_reset_queued(&e);
	CHECK(!rtw_sec_join_failed_due(&e));
	CHECK(e.reset_owed);
	CHECK(rtw_sec_reset_due(&e, s));

	/* the number wraps without losing its meaning */
	memset(&e, 0, sizeof(e));
	e.gen = 0xffffffffu;
	s = rtw_sec_reset_queued(&e);
	CHECK(s == 0xffffffffu);
	CHECK(rtw_sec_connect_begin(&e));
	CHECK(e.gen == 0);
	CHECK(!rtw_sec_reset_due(&e, s));
	s = rtw_sec_reset_queued(&e);
	CHECK(rtw_sec_reset_due(&e, s));
}

/*
 * Random sequences against a model that keeps the history instead of a
 * number: every queued reset remembers how many times the settings had
 * changed hands, and may clear only if that count is still the same.
 */
#define MAX_PENDING 8

static u32 rnd_state = 0x1234567u;

static u32 rnd(void)
{
	rnd_state ^= rnd_state << 13;
	rnd_state ^= rnd_state >> 17;
	rnd_state ^= rnd_state << 5;
	return rnd_state;
}

static void test_random(unsigned long rounds)
{
	struct rtw_sec_epoch e;
	u32 stamp[MAX_PENDING];
	unsigned long hands_at[MAX_PENDING], hands = 0, join_hands = 0;
	int pending = 0, owed = 0;
	unsigned long r;

	memset(&e, 0, sizeof(e));
	e.gen = rnd();
	e.join_gen = e.gen;

	for (r = 0; r < rounds; r++) {
		switch (rnd() % 6) {
		case 0: /* a disconnect queues a reset */
			if (pending == MAX_PENDING)
				break;
			stamp[pending] = rtw_sec_reset_queued(&e);
			hands_at[pending] = hands;
			pending++;
			owed = 1;
			break;
		case 1: /* the oldest queued reset runs */
			if (!pending)
				break;
			if (hands_at[0] == hands) {
				CHECK(rtw_sec_reset_due(&e, stamp[0]));
				owed = 0;
			} else {
				CHECK(!rtw_sec_reset_due(&e, stamp[0]));
			}
			pending--;
			memmove(stamp, stamp + 1, pending * sizeof(stamp[0]));
			memmove(hands_at, hands_at + 1, pending * sizeof(hands_at[0]));
			break;
		case 2: /* a connect begins to write */
			CHECK(rtw_sec_connect_begin(&e) == owed);
			owed = 0;
			hands++;
			break;
		case 3: /* a join is asked for */
			rtw_sec_join_asked(&e);
			owed = 0;
			hands++;
			break;
		case 4: /* a join is issued */
			rtw_sec_join_issued(&e);
			owed = 0;
			hands++;
			join_hands = hands;
			break;
		case 5: /* the issued join could not start */
			if (join_hands == hands) {
				CHECK(rtw_sec_join_failed_due(&e));
				owed = 0;
			} else {
				CHECK(!rtw_sec_join_failed_due(&e));
			}
			break;
		}
		CHECK(e.reset_owed == owed);
	}
}

int main(void)
{
	test_fixed();
	test_random(2000000);

	printf("%lu checks, %lu failures\n", t_checks, t_failures);
	return t_failures ? 1 : 0;
}
