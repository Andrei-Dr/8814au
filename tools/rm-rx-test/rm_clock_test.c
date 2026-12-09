// SPDX-License-Identifier: GPL-2.0
/*
 * Test of the measurement clocks of the 802.11k code (CONFIG_RTW_80211K):
 * rm_alloc_rmobj(), rm_free_rmobj() and the clock functions they call, cut
 * out of core/rtw_rm_fsm.c whole (rm_clock_extract.h), with RM_TIMER_NUM
 * as include/rtw_rm.h has it.
 *
 * A peer's measurement requests take one measurement object each. Every
 * pending measurement has a clock of its own: past RM_TIMER_NUM pending ones
 * a new measurement is refused and holds nothing, and no clock changes
 * owner. The last clock was handed out again: the timer's events went to
 * the newest owner, freeing any owner stopped the others' clock, and a
 * measurement whose clock was taken never timed out and kept its memory.
 */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t u8;
typedef uint32_t u32;
typedef struct list_head { struct list_head *next, *prev; } _list;
typedef struct { int v; } ATOMIC_T;

#define ATOMIC_SET(a, x)	((a)->v = (x))
#define _rtw_memset(d, c, n)	memset((d), (c), (n))

#include "rm_clock_num.h"	/* RM_TIMER_NUM */

enum RM_EV_ID { RM_EV_first, RM_EV_max };

struct rm_obj;
struct rm_clock {
	struct rm_obj *prm;
	ATOMIC_T counter;
	enum RM_EV_ID evid;
};
struct rm_priv { struct rm_clock clock[RM_TIMER_NUM]; };
typedef struct _ADAPTER { struct rm_priv rmpriv; } _adapter;

/* the fields of a measurement the cut-out functions touch */
struct rm_obj {
	_list list;
	struct {
		char *pssid;
		struct { struct { u8 *req_start; u8 req_len; } bcn; } opt;
	} q;
	struct rm_clock *pclock;
};

static long live;

static void *rtw_malloc(u32 sz)
{
	void *p = malloc(sz);

	if (p)
		live++;
	return p;
}

static void rtw_mfree(void *p, u32 sz)
{
	(void)sz;
	if (p)
		live--;
	free(p);
}

static void rtw_list_delete(_list *l)
{
	l->prev->next = l->next;
	l->next->prev = l->prev;
	l->next = l->prev = l;
}

#include "rm_clock_extract.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

/* every clock that has an owner is that owner's clock, and no owner shares one */
static void clocks_owned(_adapter *a, struct rm_obj **o, int n, const char *when)
{
	int i, j;

	for (i = 0; i < n; i++) {
		if (!o[i])
			continue;
		CHECK(o[i]->pclock && o[i]->pclock->prm == o[i], "%s: measurement %d does not own its clock", when, i);
		for (j = 0; j < i; j++)
			CHECK(!o[j] || o[j]->pclock != o[i]->pclock, "%s: measurements %d and %d share a clock", when, j, i);
	}
	for (i = 0; i < RM_TIMER_NUM; i++) {
		struct rm_obj *p = a->rmpriv.clock[i].prm;

		for (j = 0; p && j < n && o[j] != p; j++)
			;
		CHECK(!p || j < n, "%s: clock %d owned by a measurement that is gone", when, i);
	}
}

int main(void)
{
	static _adapter a;
	struct rm_obj *o[RM_TIMER_NUM];
	struct rm_obj *x;
	int i, round;

	for (i = 0; i < RM_TIMER_NUM; i++) {
		o[i] = rm_alloc_rmobj(&a);
		CHECK(o[i] != NULL, "measurement %d of %d refused", i, RM_TIMER_NUM);
	}
	clocks_owned(&a, o, RM_TIMER_NUM, "every clock taken");
	CHECK(live == RM_TIMER_NUM, "%ld allocations for %d measurements", live, RM_TIMER_NUM);

	/* a peer's requests past the clocks: each refused, nothing held, no clock changes owner */
	for (round = 0; round < 4 * RM_TIMER_NUM; round++) {
		x = rm_alloc_rmobj(&a);
		CHECK(x == NULL, "round %d: a measurement taken with every clock owned", round);
		CHECK(live == RM_TIMER_NUM, "round %d: %ld allocations held, %d measurements", round, live, RM_TIMER_NUM);
		if (x) {
			/* free what the parent handed out so the rounds stay apart */
			x->pclock = NULL;
			rtw_mfree(x, sizeof(*x));
		}
		clocks_owned(&a, o, RM_TIMER_NUM, "after a refusal");
	}

	/* a freed measurement gives its clock back: the next one takes it */
	for (i = 0; i < RM_TIMER_NUM; i += 7) {
		struct rm_clock *c = o[i]->pclock;

		rm_free_rmobj(o[i]);
		CHECK(c->prm == NULL, "clock of freed measurement %d still owned", i);
		o[i] = rm_alloc_rmobj(&a);
		CHECK(o[i] != NULL && o[i]->pclock == c, "measurement after freeing %d: not given the free clock", i);
		clocks_owned(&a, o, RM_TIMER_NUM, "after a free and a new measurement");
	}

	for (i = 0; i < RM_TIMER_NUM; i++)
		rm_free_rmobj(o[i]);
	CHECK(live == 0, "%ld allocations held with every measurement freed", live);
	for (i = 0; i < RM_TIMER_NUM; i++)
		CHECK(a.rmpriv.clock[i].prm == NULL, "clock %d owned with every measurement freed", i);

	if (fails) {
		printf("rm-clock: %d checks failed\n", fails);
		return 1;
	}
	printf("rm-clock: %d clocks, a measurement past them refused, none shared: ok\n", RM_TIMER_NUM);
	return 0;
}
