// SPDX-License-Identifier: GPL-2.0
/*
 * Tests of the policy of the AP's high-queue looks (rtw_hiq_chk.h): one
 * chain of looks at a time, a chain that may run as long as the queue holds
 * frames, a claim that every way out lets go of (twice over too), and a
 * wait ahead of each next look that is longer than a control read and short
 * against a beacon interval.
 */
#include <stdbool.h>
#include <stdio.h>

/* the driver's atomics, as plain ints: the test is one thread (unused while the header does not count) */
typedef int ATOMIC_T;

static inline __attribute__((unused)) bool ATOMIC_INC_UNLESS(ATOMIC_T *v, int u)
{
	if (*v == u)
		return false;
	(*v)++;
	return true;
}

static inline __attribute__((unused)) void ATOMIC_SET(ATOMIC_T *v, int i)
{
	*v = i;
}

#include "rtw_hiq_chk.h"

static unsigned long t_checks, t_failures;

#define CHECK(cond) \
	do { \
		t_checks++; \
		if (!(cond)) { \
			t_failures++; \
			fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
		} \
	} while (0)

/*
 * A model of the command thread's view: the looks the queue holds and the
 * starts that were refused. A start claims; a look that finds frames keeps
 * the claim and queues the next; a look that ends the chain lets go.
 */
struct model {
	ATOMIC_T pending;
	int queued;
	int refused;
};

static void start(struct model *m)
{
	if (rtw_hiq_chk_claim(&m->pending))
		m->queued++;
	else
		m->refused++;
}

/* one look: frames left in the high queue queue the next look under the same claim */
static void look(struct model *m, bool frames_left)
{
	m->queued--;
	if (frames_left)
		m->queued++;
	else
		rtw_hiq_chk_release(&m->pending);
}

int main(void)
{
	struct model m = { 0 };
	int i;

	/* the wait: more than a control read (about 1 ms on USB 2), at most a tenth of a 102.4 ms beacon interval */
	CHECK(RTW_HIQ_CHK_WAIT_US >= 1000);
	CHECK(RTW_HIQ_CHK_WAIT_US <= 10240);

	/* the first start makes the chain; starts while it runs make no second one */
	start(&m);
	CHECK(m.queued == 1 && m.refused == 0);
	start(&m);
	start(&m);
	CHECK(m.queued == 1 && m.refused == 2);

	/* no end but an empty queue: a thousand looks that find frames keep the one chain */
	for (i = 0; i < 1000; i++) {
		look(&m, true);
		start(&m);
	}
	CHECK(m.queued == 1 && m.refused == 1002);

	/* the chain ends: the next start makes a new one */
	look(&m, false);
	CHECK(m.queued == 0 && m.pending == 0);
	start(&m);
	CHECK(m.queued == 1 && m.refused == 1002);

	/* a look dropped unrun lets go too; a second letting go (its queuing failed as well) leaves one claim possible, not two */
	m.queued--;
	rtw_hiq_chk_release(&m.pending);
	rtw_hiq_chk_release(&m.pending);
	CHECK(m.pending == 0);
	CHECK(rtw_hiq_chk_claim(&m.pending));
	CHECK(!rtw_hiq_chk_claim(&m.pending));
	CHECK(m.pending == 1);

	printf("hiq_chk_test: %lu checks, %lu failures\n", t_checks, t_failures);
	return t_failures != 0;
}
