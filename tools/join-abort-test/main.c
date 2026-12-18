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

/*
 * OnAssocRsp() for this join: it looks at the state and the mark, cancels
 * the link timer, looks at the mark again before it does anything else, and
 * only then ends the join with the AP's answer. abort_in_window: the abort
 * comes after the first look and before the cancel, which takes the abort's
 * timer; the re-check puts it back and the response is not acted on. The
 * refusal ends the join too, with the AP's own -4; that is not the abort's
 * report the world counts, which only rtw_join_abort_report() gives.
 * Returns whether the AP accepted.
 */
static int assoc_rsp(struct world *w, int accepted, int abort_in_window)
{
	if (!w->under_way || rtw_join_aborted(w->mark))
		return 0;
	if (abort_in_window) {
		rtw_join_abort_begin(&w->mark);
		w->timer_due = 1;	/* the abort arms the timer to fire at once */
	}
	w->timer_due = 0;		/* _cancel_timer_ex(&pmlmeext->link_timer) */
	if (rtw_join_aborted(w->mark)) {
		w->timer_due = 1;	/* set_link_timer(pmlmeext, 1): the timer ends it */
		return 0;
	}
	w->under_way = 0;
	if (accepted) {
		w->linked = 1;
		return 1;
	}
	return 0;			/* refused: the join ends, the AP's -4 answers it */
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

	/*
	 * The abort lands between OnAssocRsp's look at the mark and its cancel
	 * of the link timer: the cancel takes the abort's timer, the re-check
	 * after the cancel puts it back, the response is not acted on, and the
	 * join ends once and is reported once (the abort's -4), on the accept.
	 */
	issue(&w);
	CHECK(!rtw_join_aborted(w.mark));	/* the handler's first look passes */
	CHECK(!assoc_rsp(&w, 1, 1));		/* accepted, but the abort came in the window */
	CHECK(w.timer_due);			/* the re-check armed the abort's timer again */
	CHECK(w.under_way && !w.linked && w.reports == 0);
	fire(&w);
	CHECK(!w.under_way && w.reports == 1 && !w.linked);
	CHECK(!assoc_rsp(&w, 1, 0));		/* a late repeat of that response does nothing */
	CHECK(w.reports == 1);

	/* the same window on the refusal: the abort's end wins over the AP's, once */
	issue(&w);
	CHECK(!assoc_rsp(&w, 0, 1));
	CHECK(w.timer_due && w.under_way && w.reports == 0);
	fire(&w);
	CHECK(!w.under_way && w.reports == 1 && !w.linked);
	CHECK(w.mark == RTW_JOIN_ABORT_DONE);

	/* no abort in the window: the response ends the join, accepted or refused */
	issue(&w);
	CHECK(assoc_rsp(&w, 1, 0));		/* accepted: the link is up, no -4 report */
	CHECK(w.linked && w.reports == 0 && !w.under_way);
	issue(&w);
	CHECK(!assoc_rsp(&w, 0, 0));		/* refused: the join ends with the AP's -4 */
	CHECK(!w.linked && !w.under_way && w.reports == 0);

	/* the abort came before the look: the handler takes none of the response */
	issue(&w);
	abort_begin(&w);
	CHECK(!assoc_rsp(&w, 1, 0));
	CHECK(w.under_way && !w.linked && w.reports == 0);
	fire(&w);
	CHECK(!w.under_way && w.reports == 1 && !w.linked);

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
			int pick = rand();

			switch (pick % 7) {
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
			case 6: {
				/* OnAssocRsp(); the abort may come inside its window */
				int accepted = (pick / 7) & 1, win = (pick / 49) & 1;
				int was_clean = w.under_way && !rtw_join_aborted(w.mark);

				if (win && !was_clean) {
					abort_begin(&w);	/* it arrives outside the handler */
					aborted_since_issue = 1;
					if (w.under_way)
						owed = 1;
				} else if (win) {
					/* it arrives after the handler's look: it met the join under way */
					aborted_since_issue = 1;
					owed = 1;
				}
				if (assoc_rsp(&w, accepted, win && was_clean))
					CHECK(!aborted_since_issue);
				break;
			}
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
 * The abort's wait and the answers of joins (rtw_join_wait_over()). The
 * driver as far as the wait sees it: requests of cfg80211 numbered from 1,
 * the one in place (0: none); the join asked for, before its scan ends
 * (to_join) and under way (linking); and assoc_timer, armed by a join that
 * starts (its timeout) and again by a join that ended without a link (its
 * answer, 1 ms later). When it fires it ends the join and answers it:
 * rtw_indicate_disconnect() fails whatever request is in place. A join
 * without a request of its own (a driver roam, a request of wireless
 * extensions) is answered the same way. The asynchronous parts (the scan's
 * end, the join's end, the timer) run between the steps of a disconnect or
 * a connect, and in a wait as long as one of them is due.
 */
#define REQ_NONE (-1)	/* the owner of a join with no request of cfg80211 */

struct req_world {
	u8 owed;		/* mlme_priv.join_answer_owed */
	int next_id;
	int requested;		/* the request in place */
	int to_join;		/* a join is asked for, the scan still runs */
	int scan_owner;		/* the request whose scan runs, 0: none */
	int linking;		/* a join is under way */
	int join_owner;		/* the request of the join the timer is armed for */
	int timer_armed;	/* assoc_timer is armed */
	int spins;		/* waits that ran to their limit */
	int wrong_answers;	/* answers to a request of another join */
	int answers;		/* answers to the request in place */
};

static void req_answer(struct req_world *w, int owner)
{
	if (!w->requested)
		return;		/* nothing in place: cfg80211 is told no connect result */
	if (owner != w->requested)
		w->wrong_answers++;
	w->answers++;
	w->requested = 0;
}

static void req_timer_set(struct req_world *w)
{
	w->timer_armed = 1;
	rtw_join_answer_armed(&w->owed);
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
		req_timer_set(w);	/* MAX_JOIN_TIMEOUT */
	} else
		req_answer(w, owner);
}

/* the join ends with no link (the abort's -4, or the AP's refusal): its answer goes on the timer */
static void req_join_end(struct req_world *w)
{
	w->linking = 0;
	req_timer_set(w);	/* 1 ms */
}

/* rtw_join_timeout_handler(): the join is over, rtw_indicate_disconnect() answers it */
static void req_timer(struct req_world *w)
{
	w->timer_armed = 0;
	rtw_join_answer_given(&w->owed);
	w->linking = 0;
	req_answer(w, w->join_owner);
}

/*
 * One asynchronous step that is due, in its order; whether there was one.
 * The answer's timer runs 1 ms after the join ended, before anything else
 * ends; an aborted join ends before its timeout.
 */
static int req_async(struct req_world *w, int pick)
{
	if (w->timer_armed && !w->linking) {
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

/* rtw_join_call_off() */
static void req_call_off(struct req_world *w)
{
	w->to_join = 0;
}

/*
 * The abort's wait: the scan is aborted, so it ends; the join is aborted,
 * so it ends; the timer runs. When none of them is due and the wait is not
 * over, nothing will end it: it runs to its limit.
 */
static void req_wait(struct req_world *w, int pick)
{
	while (!rtw_join_wait_over(w->linking, w->owed)) {
		if (!req_async(w, pick++)) {
			w->spins++;
			return;
		}
	}
}

/* the MLME takes a request on (rtw_set_802_11_*()): a scan first */
static void req_take_on(struct req_world *w, int owner)
{
	w->to_join = 1;
	w->scan_owner = owner;
}

/* cfg80211_rtw_connect(): call-off, the old link's end, the wait, the take-on, the request put in place */
static void req_connect(struct req_world *w, int pick)
{
	int id = ++w->next_id;

	req_call_off(w);
	req_wait(w, pick);
	/* no join goes on, and no answer may still come: it would land on this request */
	CHECK(!w->linking && !w->timer_armed);
	req_take_on(w, id);
	w->requested = id;	/* an earlier request still in place is dropped: cfg80211 forgot it */
}

/* cfg80211_rtw_disconnect(): call-off, the wait, then rtw_indicate_disconnect() answers what is left */
static void req_disconnect(struct req_world *w, int pick)
{
	int owner = w->requested;

	req_call_off(w);
	req_wait(w, pick);
	CHECK(!w->linking && !w->timer_armed);
	if (w->requested)
		req_answer(w, owner);
}

/*
 * A request of wireless extensions while nothing else goes on and no request
 * of cfg80211 waits (one that takes over the join of such a request is not
 * about the wait): taken on, nothing put in place.
 */
static void req_wext(struct req_world *w)
{
	if (w->requested || w->scan_owner || w->linking || w->timer_armed)
		return;
	req_take_on(w, REQ_NONE);
}

/* a driver roam: a join with no request in place (a link is up), while nothing else goes on */
static void req_roam(struct req_world *w)
{
	if (w->requested || w->scan_owner || w->linking || w->timer_armed)
		return;
	w->linking = 1;
	w->join_owner = REQ_NONE;
	req_timer_set(w);
}

/* a stop of the adapter (rtw_join_timer_stop()): the timer goes, a join under way stays */
static void req_stop(struct req_world *w)
{
	w->timer_armed = 0;
	rtw_join_answer_given(&w->owed);
}

/* rtw_join_timeout_handler() with the driver stopped: it answers nothing, and nothing is owed */
static void req_timer_stopped(struct req_world *w)
{
	w->timer_armed = 0;
	rtw_join_answer_given(&w->owed);
	w->linking = 0;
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

	/* a request of wireless extensions failed (-4): a connect in its timer's 1 ms waits for that answer */
	w = (struct req_world){ 0 };
	req_wext(&w);
	req_scan_end(&w, 1);
	req_join_end(&w);
	req_connect(&w, 0);
	if (w.timer_armed)
		req_timer(&w);
	CHECK(w.spins == 0 && w.wrong_answers == 0 && w.requested == 1);

	/*
	 * The cascade: a roam's failure would answer the connect that did not
	 * wait for it, and that connect's own failure the next one.
	 */
	w = (struct req_world){ 0 };
	req_roam(&w);
	req_join_end(&w);
	req_connect(&w, 0);
	if (w.timer_armed)
		req_timer(&w);
	req_scan_end(&w, 1);
	req_join_end(&w);
	req_connect(&w, 0);
	if (w.timer_armed)
		req_timer(&w);
	CHECK(w.spins == 0 && w.wrong_answers == 0);

	/* a join under way with no request in place is waited for to its end and its answer */
	w = (struct req_world){ 0 };
	req_roam(&w);
	req_connect(&w, 0);
	CHECK(w.spins == 0 && !w.linking && !w.timer_armed && w.requested == 1);

	/* a join under way whose timer a stop took: waited for to its end and its answer */
	w = (struct req_world){ 0 };
	req_connect(&w, 0);
	req_scan_end(&w, 1);
	req_stop(&w);
	req_connect(&w, 0);
	CHECK(w.spins == 0 && w.wrong_answers == 0 && w.answers == 1 && w.requested == 2);

	/*
	 * A join's end armed after the stop (the command thread outlives it), its
	 * run with the driver stopped: nothing answered, nothing left owed, so the
	 * next connect does not wait to the limit.
	 */
	w = (struct req_world){ 0 };
	req_connect(&w, 0);
	req_scan_end(&w, 1);
	req_stop(&w);
	req_join_end(&w);
	req_timer_stopped(&w);
	CHECK(!w.owed && !w.timer_armed && w.answers == 0);
	req_connect(&w, 0);
	CHECK(w.spins == 0 && w.wrong_answers == 0 && w.requested == 2);
}

static void request_histories(void)
{
	srand(8815);
	for (int run = 0; run < 20000; run++) {
		struct req_world w = { 0 };

		for (int ev = 0; ev < 30; ev++) {
			int pick = rand();

			switch (pick % 8) {
			case 0:
				req_connect(&w, pick >> 3);
				break;
			case 1:
				req_disconnect(&w, pick >> 3);
				CHECK(!w.requested);
				break;
			case 2:
				req_wext(&w);
				break;
			case 3:
				req_roam(&w);
				break;
			case 4:
				req_stop(&w);
				break;
			default:
				req_async(&w, pick >> 3);
				break;
			}
			CHECK(w.spins == 0);
			CHECK(w.wrong_answers == 0);
			CHECK(w.owed == w.timer_armed);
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
