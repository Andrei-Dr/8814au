// SPDX-License-Identifier: GPL-2.0
/*
 * User-space test of include/rtw_join_abort.h: an abort ends the join
 * issued before it and reports that end once, whatever order the join's
 * steps and the abort's timer run in, and never touches a join issued after
 * it or a link that is up.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

typedef uint8_t u8;

#include "rtw_join_abort.h"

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
 * The driver around the mark, as far as the rule sees it: one join at a
 * time, under way or not, and the link timer, which ends an aborted join
 * that is under way and reports that if the header says so.
 */
struct world {
	u8 mark;
	int under_way;		/* the join's state is one of its steps */
	int linked;		/* the join ended in a link */
	int reports;		/* -4 reports of the current join */
	int timer_due;		/* the timer is armed to fire at once */
};

static void issue(struct world *w)
{
	rtw_join_abort_issued(&w->mark);
	w->under_way = 1;
	w->linked = 0;
	w->reports = 0;
	w->timer_due = 0;
}

static void abort_begin(struct world *w)
{
	rtw_join_abort_begin(&w->mark);
	w->timer_due = 1;	/* set_link_timer(pmlmeext, 1) */
}

/* link_timer_hdl() for an aborted join */
static void fire(struct world *w)
{
	w->timer_due = 0;
	if (!rtw_join_aborted(w->mark) || !w->under_way)
		return;
	w->under_way = 0;
	if (rtw_join_abort_report(&w->mark))
		w->reports++;
}

/*
 * A step of the join that looked at the mark before the abort and moves
 * the join's state now (start_clnt_auth(), start_clnt_assoc()): it looks
 * again after the move and arms the timer at once when the mark is set.
 * Returns whether it sends its frame.
 */
static int step(struct world *w)
{
	w->under_way = 1;
	if (rtw_join_aborted(w->mark)) {
		w->timer_due = 1;
		return 0;
	}
	return 1;
}

/* the AP accepts: the frame handlers take no answer to an aborted join */
static int accept(struct world *w)
{
	if (!w->under_way || rtw_join_aborted(w->mark))
		return 0;
	w->under_way = 0;
	w->linked = 1;
	return 1;
}

static void fixed_cases(void)
{
	struct world w = { 0 };

	/* no abort: nothing is aborted, the join links */
	issue(&w);
	CHECK(!rtw_join_aborted(w.mark));
	CHECK(step(&w));
	CHECK(accept(&w));
	CHECK(w.linked && w.reports == 0);

	/* an abort of a join under way: one report, no frame, no link */
	issue(&w);
	abort_begin(&w);
	CHECK(rtw_join_aborted(w.mark));
	fire(&w);
	CHECK(!w.under_way && w.reports == 1);
	CHECK(!accept(&w));

	/* the mark is kept after the end, until the next join is issued */
	CHECK(rtw_join_aborted(w.mark));
	issue(&w);
	CHECK(!rtw_join_aborted(w.mark));

	/* a step past its look when the timer ended the join: no frame, no second report */
	issue(&w);
	abort_begin(&w);
	fire(&w);
	CHECK(w.reports == 1);
	CHECK(!step(&w));
	CHECK(w.timer_due);
	fire(&w);
	CHECK(!w.under_way && w.reports == 1);

	/* a step that moves the state before the timer fires: no frame, one report */
	issue(&w);
	abort_begin(&w);
	CHECK(!step(&w));
	fire(&w);
	CHECK(!w.under_way && w.reports == 1);

	/* a second abort before the next join ends nothing new */
	issue(&w);
	abort_begin(&w);
	fire(&w);
	abort_begin(&w);
	CHECK(!step(&w));
	fire(&w);
	CHECK(w.reports == 1);

	/* an abort while linked leaves the link: nothing under way, nothing reported */
	issue(&w);
	CHECK(step(&w));
	CHECK(accept(&w));
	abort_begin(&w);
	fire(&w);
	CHECK(w.linked && w.reports == 0);
	CHECK(rtw_join_aborted(w.mark));

	/* the next join after that abort is not aborted by it */
	issue(&w);
	fire(&w);
	CHECK(w.under_way && w.reports == 0);
	CHECK(step(&w));
	CHECK(accept(&w));

	/* every value: issued clears, begin keeps a reported end, report only from due */
	for (int v = 0; v <= 2; v++) {
		u8 m = (u8)v;

		rtw_join_abort_issued(&m);
		CHECK(m == RTW_JOIN_ABORT_NONE);
		m = (u8)v;
		rtw_join_abort_begin(&m);
		CHECK(m == (v == RTW_JOIN_ABORT_DONE ? RTW_JOIN_ABORT_DONE : RTW_JOIN_ABORT_DUE));
		m = (u8)v;
		CHECK(rtw_join_abort_report(&m) == (v == RTW_JOIN_ABORT_DUE));
		CHECK(m == (v == RTW_JOIN_ABORT_NONE ? RTW_JOIN_ABORT_NONE : RTW_JOIN_ABORT_DONE));
		CHECK(rtw_join_aborted((u8)v) == (v != RTW_JOIN_ABORT_NONE));
	}
}

/*
 * Random histories against a model that knows only which join the aborts
 * came after: a join with an abort since it was issued is ended, reported
 * once, and links never; a join with none is left alone.
 */
static void random_histories(void)
{
	srand(8814);
	for (int run = 0; run < 20000; run++) {
		struct world w = { 0 };
		/* owed: an abort met this join under way, so its end is reported once */
		int aborted_since_issue = 0, issued = 0, owed = 0;

		for (int ev = 0; ev < 40; ev++) {
			switch (rand() % 6) {
			case 0:
				if (w.under_way)
					break;	/* a join is issued only when none is under way */
				issue(&w);
				issued = 1;
				aborted_since_issue = 0;
				owed = 0;
				break;
			case 1:
				if (w.under_way)
					owed = 1;
				abort_begin(&w);
				aborted_since_issue = 1;
				break;
			case 2:
				if (w.timer_due)
					fire(&w);
				break;
			case 3:
				if (issued && !w.linked && (w.under_way || aborted_since_issue)) {
					int sent = step(&w);

					CHECK(sent == !aborted_since_issue);
					if (aborted_since_issue)
						owed = 1;
				}
				break;
			case 4:
				if (accept(&w))
					CHECK(!aborted_since_issue);
				break;
			case 5:
				CHECK(rtw_join_aborted(w.mark) == aborted_since_issue);
				break;
			}
			CHECK(w.reports <= 1);
			CHECK(!(w.linked && w.reports));
			if (issued && aborted_since_issue && !w.linked && !w.timer_due)
				CHECK(!w.under_way);
		}
		/* the abort's timer runs out: every aborted join has ended, with one report if it was under way */
		if (w.timer_due)
			fire(&w);
		if (issued && aborted_since_issue && !w.linked)
			CHECK(!w.under_way);
		if (owed)
			CHECK(w.reports == 1);
	}
}

int main(void)
{
	fixed_cases();
	random_histories();
	printf("%lu checks, %lu failures\n", t_checks, t_failures);
	return t_failures != 0;
}
