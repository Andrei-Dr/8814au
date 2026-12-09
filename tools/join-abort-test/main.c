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

/*
 * The abort's wait and the connect request (rtw_join_wait_over()). The
 * driver as far as the wait sees it: requests numbered from 1, the one in
 * place (0: none), the join a request asked for, before its scan ends
 * (to_join) and under way (linking), and the answer the join's timer owes
 * after the join ended. The asynchronous parts (the scan's end, the join's
 * end, the timer) run between the steps of a disconnect or a connect, and in
 * a wait as long as one of them is due.
 */
struct req_world {
	u8 called_off;
	int next_id;
	int requested;		/* the request in place */
	int to_join;		/* its join is asked for, the scan still runs */
	int scan_owner;		/* the request whose scan runs, 0: none */
	int linking;		/* a join is under way */
	int join_owner;		/* the request the join under way or owed an answer is of */
	int answer_due;		/* the join ended, the timer answers it */
	int spins;		/* waits that ran to their limit */
	int wrong_answers;	/* answers to a request of another join */
	int answers;		/* answers to the request in place */
};

/* the owner of a join with no request in place (a driver roam, wireless extensions) */
#define REQ_NONE (-1)

static void req_answer(struct req_world *w, int owner)
{
	if (!w->requested)
		return;		/* nothing in place: cfg80211 is told no connect result */
	/*
	 * The failure of a join with no request lands on a request put in
	 * place after the join ended: its timer is not one the wait can see
	 * (the wait looks at the request in place, and there is none). Not
	 * what this rule is about: the wait does wait for the join itself.
	 */
	if (owner != w->requested && owner != REQ_NONE)
		w->wrong_answers++;
	w->answers++;
	w->requested = 0;
}

/* rtw_surveydone_event_callback(): with a BSS, the join goes; without, the request fails */
static void req_scan_end(struct req_world *w, int bss)
{
	int owner = w->scan_owner;

	w->scan_owner = 0;
	if (!w->to_join)
		return;
	w->to_join = 0;
	if (bss) {
		w->linking = 1;
		w->join_owner = owner;
	} else
		req_answer(w, owner);
}

/* the join ends with no link (the abort's -4, or the AP's refusal) */
static void req_join_end(struct req_world *w)
{
	w->linking = 0;
	w->answer_due = 1;
}

/* the join's timer, 1 ms after the join ended: rtw_indicate_disconnect() */
static void req_timer(struct req_world *w)
{
	w->answer_due = 0;
	req_answer(w, w->join_owner);
}

/*
 * One asynchronous step that is due, in its order; whether there was one.
 * The timer runs 1 ms after the join ended, before anything else ends.
 */
static int req_async(struct req_world *w, int pick)
{
	if (w->answer_due) {
		req_timer(w);
		return 1;
	}
	if (w->scan_owner && (pick % 3 == 0 || !w->linking)) {
		req_scan_end(w, pick & 1);
		return 1;
	}
	if (w->linking) {
		req_join_end(w);
		return 1;
	}
	if (w->scan_owner) {
		req_scan_end(w, pick & 1);
		return 1;
	}
	return 0;
}

static void req_call_off(struct req_world *w)
{
	rtw_join_called_off(&w->called_off, w->to_join);
	w->to_join = 0;
}

/*
 * The abort's wait: the scan is aborted, so it ends; the join is aborted,
 * so it ends; the timer runs. When none of them is due and the wait is not
 * over, nothing will end it: it runs to its limit.
 */
static void req_wait(struct req_world *w, int pick)
{
	while (!rtw_join_wait_over(w->linking, w->requested != 0, w->called_off)) {
		if (!req_async(w, pick++)) {
			w->spins++;
			return;
		}
	}
}

/* the MLME takes a request on (rtw_set_802_11_*()): a scan first */
static void req_take_on(struct req_world *w, int id)
{
	rtw_join_taken_on(&w->called_off);
	w->to_join = 1;
	w->scan_owner = id;
}

/* cfg80211_rtw_connect(): call-off, the old link's end, the wait, the take-on, the request put in place */
static void req_connect(struct req_world *w, int pick)
{
	int id = ++w->next_id;

	req_call_off(w);
	req_wait(w, pick);
	/* no join goes on, and nothing owed to an earlier request may still come: it would land on this one */
	CHECK(!w->linking);
	CHECK(!w->answer_due || w->join_owner == REQ_NONE);
	req_take_on(w, id);
	w->requested = id;	/* an earlier request still in place is dropped: cfg80211 forgot it */
}

/* cfg80211_rtw_disconnect(): call-off, the wait, then rtw_indicate_disconnect() answers what is left */
static void req_disconnect(struct req_world *w, int pick)
{
	int owner = w->requested;

	req_call_off(w);
	req_wait(w, pick);
	CHECK(!w->linking);
	if (w->requested)
		req_answer(w, owner);
}

/* a join with no request in place: issued while nothing else is going on */
static void req_join_unrequested(struct req_world *w)
{
	if (w->scan_owner || w->linking || w->answer_due)
		return;
	w->linking = 1;
	w->join_owner = REQ_NONE;
}

static void request_cases(void)
{
	struct req_world w = { 0 };

	/* a disconnect while the connect's scan runs: no wait to the limit, one answer */
	req_connect(&w, 0);
	req_disconnect(&w, 0);
	CHECK(w.spins == 0);
	CHECK(w.answers == 1 && w.wrong_answers == 0 && !w.requested);

	/* a connect that takes the place of one whose scan runs: no wait to the limit */
	w = (struct req_world){ 0 };
	req_connect(&w, 0);
	req_connect(&w, 0);
	CHECK(w.spins == 0);
	CHECK(w.requested == 2 && w.answers == 0);

	/* the connect's join ended (-4): the next connect waits for the timer's answer to the old one */
	w = (struct req_world){ 0 };
	req_connect(&w, 0);
	req_scan_end(&w, 1);
	req_join_end(&w);
	req_connect(&w, 0);
	CHECK(w.spins == 0);
	CHECK(w.answers == 1 && w.wrong_answers == 0 && w.requested == 2);
	req_scan_end(&w, 1);
	req_join_end(&w);
	req_timer(&w);
	CHECK(w.answers == 2 && w.wrong_answers == 0 && !w.requested);

	/* a mark left by a disconnect does not cover the join of a later request */
	w = (struct req_world){ 0 };
	req_connect(&w, 0);
	req_disconnect(&w, 0);
	req_connect(&w, 0);
	req_scan_end(&w, 1);
	req_join_end(&w);
	req_connect(&w, 0);
	CHECK(w.answers == 2 && w.wrong_answers == 0 && w.requested == 3);

	/* a join with no request in place (a driver roam) is waited for to its end */
	w = (struct req_world){ 0 };
	req_join_unrequested(&w);
	req_connect(&w, 0);
	CHECK(w.spins == 0 && !w.linking && w.requested == 1);
}

static void request_histories(void)
{
	srand(8815);
	for (int run = 0; run < 20000; run++) {
		struct req_world w = { 0 };

		for (int ev = 0; ev < 30; ev++) {
			int pick = rand();

			switch (pick % 5) {
			case 0:
				req_connect(&w, pick >> 3);
				break;
			case 1:
				req_disconnect(&w, pick >> 3);
				CHECK(!w.requested);
				break;
			default:
				req_async(&w, pick >> 3);
				break;
			}
			CHECK(w.spins == 0);
			CHECK(w.wrong_answers == 0);
		}
	}
}

int main(void)
{
	fixed_cases();
	random_histories();
	request_cases();
	request_histories();
	printf("%lu checks, %lu failures\n", t_checks, t_failures);
	return t_failures != 0;
}
