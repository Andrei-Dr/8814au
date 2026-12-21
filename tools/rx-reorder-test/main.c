// SPDX-License-Identifier: GPL-2.0
/*
 * Tests of include/rtw_rx_reorder.h: what a frame does at the reorder window
 * of its TID's block ack session. See the Makefile.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint64_t u64;

#include "rtw_rx_reorder.h"

static unsigned long t_checks, t_failures;

#define CHECK(cond) \
	do { \
		t_checks++; \
		if (!(cond)) { \
			if (t_failures++ < 20) \
				fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
		} \
	} while (0)

/*
 * The window as IEEE 802.11 describes it, written apart from the header: the
 * numbers are compared as distances in the 12-bit space.
 */
enum { M_OLD, M_BEFORE, M_IN, M_SHIFT, M_LATE };

static int model(unsigned *start, int *started, unsigned size, unsigned seq, int late, int next)
{
	unsigned ahead;

	if (*start > 0xfff)
		*start = seq;
	ahead = (seq + 4096 - *start) % 4096;
	if (ahead >= 2048)
		return *started ? (late ? M_LATE : M_OLD) : M_BEFORE;
	*started = 1;
	if (next && ahead < size) {
		*start = seq;
		ahead = 0;
	}
	if (ahead == 0) {
		*start = (*start + 1) % 4096;
		return M_IN;
	}
	if (ahead < size)
		return M_IN;
	*start = (seq + 4096 + 1 - size) % 4096;
	return M_SHIFT;
}

/* a frame that is not stale (no key, OK, FIRST or NEXT): every start (and none yet), every number, against the model */
static void test_fresh_every_state(unsigned size, int was_started, enum rtw_rx_pn_verdict pnv)
{
	unsigned s, q;

	for (s = 0; s <= 4096; s++) {
		for (q = 0; q < 4096; q++) {
			unsigned ms = s == 4096 ? RTW_RX_WIN_UNPLACED : s;
			u16 start = (u16)ms;
			int mstarted = was_started;
			u8 started = (u8)was_started;
			int m = model(&ms, &mstarted, size, q, pnv == RTW_RX_PN_FIRST || pnv == RTW_RX_PN_NEXT, pnv == RTW_RX_PN_NEXT);
			enum rtw_rx_win_act a = rtw_rx_win_frame(&start, &started, (u16)size, pnv, (u16)q);

			CHECK(start == ms);
			CHECK(started == mstarted);
			CHECK((m == M_OLD) == (a == RTW_RX_WIN_OLD));
			CHECK((m == M_BEFORE) == (a == RTW_RX_WIN_BEFORE));
			CHECK((m == M_IN) == (a == RTW_RX_WIN_IN));
			CHECK((m == M_SHIFT) == (a == RTW_RX_WIN_SHIFT));
			CHECK((m == M_LATE) == (a == RTW_RX_WIN_LATE));
		}
	}
}

/*
 * A stale frame: the window is never touched, and it is not the session's
 * first frame. Behind the window it is what any other frame there is (old,
 * or from before the session); anywhere else it is refused as stale, and a
 * window that has no start yet does not get one from it.
 */
static void test_stale_every_state(unsigned size, int was_started)
{
	unsigned s, q;

	for (s = 0; s <= 4096; s++) {
		for (q = 0; q < 4096; q++) {
			u16 was = s == 4096 ? RTW_RX_WIN_UNPLACED : (u16)s;
			u16 start = was;
			u8 started = (u8)was_started;
			enum rtw_rx_win_act a = rtw_rx_win_frame(&start, &started, (u16)size, RTW_RX_PN_BAD, (u16)q);
			int behind = s != 4096 && (q + 4096 - s) % 4096 >= 2048;

			CHECK(start == was);
			CHECK(started == was_started);
			CHECK(a == (!behind ? RTW_RX_WIN_STALE : was_started ? RTW_RX_WIN_OLD : RTW_RX_WIN_BEFORE));
		}
	}
}

/*
 * A link as the driver runs it, small: the frames of one TID arrive, the
 * numbers owed go up in order (the queue is the set of numbers that wait).
 * "next" is the packet number the key's slot expects, as rtw_rx_pn.h keeps
 * it: a frame is stale when its number is below it. Key 1 is the link's
 * key, key 2 another one (its own "next2"), key 0 a frame without one.
 */
struct link {
	u16 start;
	u8 started;
	u16 size;
	u64 next;
	u64 next2;
	u8 waits[4096];
	u64 pn_of[4096];
	u16 span_of[4096];
	u8 key_of[4096];
	unsigned delivered, old, stale, dup, before, evicted, late;
	u8 old_rule;		/* the rule before the copy test and late delivery: only stale frames refused */
	u64 log;		/* what was delivered, in order */
	u8 got[1 << 16];	/* which packet numbers were delivered (the low 16 bits) */
};

static void link_init(struct link *l, u16 size)
{
	memset(l, 0, sizeof(*l));
	l->start = RTW_RX_WIN_UNPLACED;
	l->size = size;
	l->next = 1;
	l->next2 = 1;
}

/* the delivery's replay check, then up */
static void link_deliver(struct link *l, u8 key, u64 pn, u16 span)
{
	if (key) {
		u64 *next = key == 2 ? &l->next2 : &l->next;

		if (pn < *next)
			return;
		*next = pn + span + 1;
	}
	l->delivered++;
	l->log = l->log * 1000003u + pn * 4 + key;
	l->got[pn & 0xffff] = 1;
}

static void link_release(struct link *l)
{
	/* what the driver's in-order release does: everything behind the start goes up, then the run at it */
	unsigned i;

	for (i = 0; i < 2048; i++) {
		u16 seq = (u16)((l->start + 4096 - 2048 + i) & 0xfff);

		if (l->waits[seq]) {
			l->waits[seq] = 0;
			link_deliver(l, l->key_of[seq], l->pn_of[seq], l->span_of[seq]);
		}
	}
	while (l->waits[l->start]) {
		l->waits[l->start] = 0;
		link_deliver(l, l->key_of[l->start], l->pn_of[l->start], l->span_of[l->start]);
		l->start = (l->start + 1) & 0xfff;
	}
}

/* the hole timer, when it gives up: the start goes to the first frame that waits */
static void link_give_up(struct link *l)
{
	unsigned i;

	if (l->start > 0xfff)
		return;
	for (i = 0; i < 4096; i++) {
		u16 seq = (u16)((l->start + i) & 0xfff);

		if (l->waits[seq]) {
			l->start = seq;
			link_release(l);
			return;
		}
	}
}

/*
 * The driver's verdict on a frame's packet number (rtw_rx_frame_pn()):
 * its walk through the header's rule, every frame that waits, twice, here
 * in the order of the numbers 0 .. 4095 rather than the window's, which the
 * rule must not depend on. An evicted twin leaves the queue.
 */
static enum rtw_rx_pn_verdict link_pn(struct link *l, u16 seq, u8 key, u64 pn, u16 span)
{
	enum rtw_rx_copy copy = RTW_RX_COPY_NONE;
	/* the walk's neighbor payloads are only meaningful when its has_below and
	 * has_above say so; the zeroing gives the ones that stay unused a defined value */
	struct rtw_rx_copy_walk w = { 0 };
	u16 twin = 0;
	int found = 0;
	unsigned q;

	if (!key)
		return RTW_RX_PN_NONE;
	if (pn < (key == 2 ? l->next2 : l->next))
		return RTW_RX_PN_BAD;
	if (l->old_rule)
		return RTW_RX_PN_OK;
	rtw_rx_copy_begin(&w, seq, pn, pn + span);
	for (q = 0; q < 4096; q++)
		if (l->waits[q] && rtw_rx_copy_scan(&w, (u16)q, l->key_of[q] == key, l->pn_of[q], l->pn_of[q] + l->span_of[q])) {
			twin = (u16)q;
			found = 1;
		}
	if (found) {
		for (q = 0; q < 4096; q++)
			if (l->waits[q])
				rtw_rx_copy_place(&w, (u16)q, l->key_of[q] == key, l->pn_of[q], l->pn_of[q] + l->span_of[q]);
		copy = rtw_rx_copy_verdict(&w);
	}
	if (copy == RTW_RX_COPY_EVICT) {
		l->waits[twin] = 0;
		l->evicted++;
	}
	return rtw_rx_pn_judge(&w, copy, key == 2 ? l->next2 : l->next);
}

static enum rtw_rx_win_act link_rx_key(struct link *l, u16 seq, u8 key, u64 pn, u16 span)
{
	enum rtw_rx_win_act a;

	seq &= 0xfff;
	a = rtw_rx_win_frame(&l->start, &l->started, l->size, link_pn(l, seq, key, pn, span), seq);
	switch (a) {
	case RTW_RX_WIN_STALE:
		l->stale++;
		break;
	case RTW_RX_WIN_BEFORE:
		/* past the window, to the delivery and its replay check */
		l->before++;
		link_deliver(l, key, pn, span);
		break;
	case RTW_RX_WIN_LATE:
		/* behind the window, delivered at once */
		l->late++;
		link_deliver(l, key, pn, span);
		break;
	case RTW_RX_WIN_OLD:
		l->old++;
		break;
	default:
		if (l->waits[seq]) {
			l->dup++;
			break;
		}
		l->waits[seq] = 1;
		l->pn_of[seq] = pn;
		l->span_of[seq] = span;
		l->key_of[seq] = key;
		link_release(l);
		break;
	}
	return a;
}


static enum rtw_rx_win_act link_rx(struct link *l, u16 seq, u64 pn)
{
	return link_rx_key(l, seq, 1, pn, 0);
}

/* the download the replay is aimed at: n frames in order, numbers and packet numbers rising together */
static void link_run(struct link *l, u16 from, u64 pn, unsigned n)
{
	unsigned i;

	for (i = 0; i < n; i++)
		link_rx(l, (u16)((from + i) & 0xfff), pn + i);
}

static void test_replay_far_ahead(void)
{
	struct link l;
	u16 was;

	/*
	 * Frames 100 .. 2399 were delivered. Someone replays frame 100: its
	 * number is 1797 ahead of the start, beyond the window. Refused, and
	 * the window stays: the frames that follow are delivered as before.
	 */
	link_init(&l, 64);
	link_run(&l, 100, 1, 2300);
	CHECK(l.delivered == 2300 && l.start == 2400);
	was = l.start;
	CHECK(link_rx(&l, 100, 1) == RTW_RX_WIN_STALE);
	CHECK(l.start == was);
	link_run(&l, 2400, 2301, 500);
	CHECK(l.delivered == 2800);
	CHECK(l.old == 0 && l.stale == 1 && l.dup == 0);
}

static void test_replay_just_ahead(void)
{
	struct link l;

	/*
	 * The sequence numbers have gone round once: frame 100 of the first
	 * round is replayed when the start is back at 95. It would sit in the
	 * window at 100 and the real frame 100 would be a duplicate of it.
	 * Refused: the real one is delivered.
	 */
	link_init(&l, 64);
	link_run(&l, 100, 1, 4096 - 5);
	CHECK(l.start == 95);
	CHECK(link_rx(&l, 100, 1) == RTW_RX_WIN_STALE);
	CHECK(!l.waits[100]);
	link_run(&l, 95, 4092, 20);
	CHECK(l.delivered == 4096 - 5 + 20);
	CHECK(l.dup == 0 && l.old == 0 && l.stale == 1);
}

static void test_replay_before_the_first_frame(void)
{
	struct link l;

	/* a session's window has no start yet: a stale frame does not give it one */
	link_init(&l, 64);
	l.next = 500;
	CHECK(link_rx(&l, 3000, 7) == RTW_RX_WIN_STALE);
	CHECK(l.start == RTW_RX_WIN_UNPLACED);
	link_run(&l, 10, 500, 5);
	CHECK(l.delivered == 5 && l.start == 15);
}

static void test_retransmissions(void)
{
	struct link l;

	/*
	 * What a real link sends is not refused as stale: a hole filled late,
	 * a copy of a frame that still waits, a copy of a delivered frame
	 * (behind the window: old, as before).
	 */
	link_init(&l, 64);
	link_run(&l, 10, 1, 3);				/* 10 11 12 */
	CHECK(link_rx(&l, 14, 5) == RTW_RX_WIN_IN);	/* 13 is missing */
	CHECK(link_rx(&l, 15, 6) == RTW_RX_WIN_IN);
	CHECK(l.delivered == 3);
	CHECK(link_rx(&l, 14, 5) == RTW_RX_WIN_IN);	/* again while it waits: the queue knows it */
	CHECK(l.dup == 1);
	CHECK(link_rx(&l, 13, 4) == RTW_RX_WIN_IN);	/* the hole is filled */
	CHECK(l.delivered == 6 && l.start == 16);
	CHECK(link_rx(&l, 12, 3) == RTW_RX_WIN_OLD);	/* a copy of a delivered frame */
	CHECK(link_rx(&l, 90, 80) == RTW_RX_WIN_SHIFT);	/* far ahead and fresh: the window moves */
	CHECK(l.start == 27);
	CHECK(l.stale == 0 && l.old == 1);
}

/* ---- where a session's window starts */

static void test_begin_head_lost(void)
{
	struct link l;

	/*
	 * The session begins at 100. The first aggregate loses its first two
	 * frames: 102 and 103 arrive, then 100 and 101 again. All four go up,
	 * in order. (A window placed by the first frame seen would start at
	 * 102 and lose 100 and 101.)
	 */
	link_init(&l, 64);
	rtw_rx_win_begin(&l.start, &l.started, 100);
	CHECK(l.start == 100 && !l.started);
	CHECK(link_rx(&l, 102, 3) == RTW_RX_WIN_IN);
	CHECK(link_rx(&l, 103, 4) == RTW_RX_WIN_IN);
	CHECK(l.delivered == 0 && l.started);
	CHECK(link_rx(&l, 100, 1) == RTW_RX_WIN_IN);
	CHECK(l.delivered == 1 && l.start == 101);
	CHECK(link_rx(&l, 101, 2) == RTW_RX_WIN_IN);
	CHECK(l.delivered == 4 && l.start == 104);
	CHECK(l.old == 0 && l.before == 0 && l.stale == 0);
}

static void test_begin_frames_before(void)
{
	struct link l;
	u16 was;

	/*
	 * Frames the peer sent before the session are still on their way
	 * when the window is placed: they are below its start. They go
	 * straight up and leave the window alone. Once a frame of the
	 * session has come, a frame below the start is old.
	 */
	link_init(&l, 64);
	rtw_rx_win_begin(&l.start, &l.started, 100);
	was = l.start;
	CHECK(link_rx(&l, 98, 1) == RTW_RX_WIN_BEFORE);
	CHECK(link_rx(&l, 99, 2) == RTW_RX_WIN_BEFORE);
	CHECK(l.start == was && !l.started && l.delivered == 2);
	CHECK(link_rx(&l, 100, 3) == RTW_RX_WIN_IN);
	CHECK(l.started && l.delivered == 3);
	CHECK(link_rx(&l, 97, 0) == RTW_RX_WIN_OLD);
	CHECK(link_rx(&l, 99, 2) == RTW_RX_WIN_OLD);
	CHECK(l.old == 2 && l.before == 2 && l.start == 101);
}

static void test_begin_again(void)
{
	struct link l;
	u16 start;
	u8 started;

	/* a later session on the TID begins like the first: at its own number, nothing through the window yet */
	link_init(&l, 64);
	rtw_rx_win_begin(&l.start, &l.started, 4090);
	link_run(&l, 4090, 1, 20);
	CHECK(l.start == 14 && l.started && l.delivered == 20);
	rtw_rx_win_begin(&l.start, &l.started, 300);
	CHECK(l.start == 300 && !l.started);
	CHECK(link_rx(&l, 299, 21) == RTW_RX_WIN_BEFORE);
	link_run(&l, 300, 22, 5);
	CHECK(l.delivered == 26 && l.start == 305);

	/* the number is 12 bits of what the request holds */
	start = 7;
	started = 1;
	rtw_rx_win_begin(&start, &started, 0x1000 | 55);
	CHECK(start == 55 && !started);
	/* and a window that begins is not one without a start */
	rtw_rx_win_begin(&start, &started, 0xfff);
	CHECK(start == 0xfff && start != RTW_RX_WIN_UNPLACED);
}

/*
 * Where a session begins, against a model: the numbers of the request's
 * stream are ssn and the 2047 after it; a trusted number among them is the
 * start, any other (or none) leaves it at ssn.
 */
static void test_place_every_number(void)
{
	static const unsigned none[] = { 0x1000, 0x1001, 0x7fff, 0x8000, 0xfffe, 0xffff };
	static const unsigned high[] = { 0, 0x1000, 0x8000, 0xf000 };
	static unsigned char ours[4096];
	unsigned ssn, t, h, i;

	for (ssn = 0; ssn < 4096; ssn++) {
		memset(ours, 0, sizeof(ours));
		for (i = 0; i < 2048; i++)
			ours[(ssn + i) % 4096] = 1;
		for (h = 0; h < sizeof(high) / sizeof(high[0]); h++) {
			for (t = 0; t < 4096; t++)
				CHECK(rtw_rx_win_place((u16)(ssn | high[h]), (u16)t) == (ours[t] ? t : ssn));
			for (i = 0; i < sizeof(none) / sizeof(none[0]); i++)
				CHECK(rtw_rx_win_place((u16)(ssn | high[h]), (u16)none[i]) == ssn);
		}
	}
	/* the edges, by hand */
	CHECK(rtw_rx_win_place(100, 100) == 100);
	CHECK(rtw_rx_win_place(100, 101) == 101);
	CHECK(rtw_rx_win_place(100, 100 + 0x7ff) == 100 + 0x7ff);
	CHECK(rtw_rx_win_place(100, 100 + 0x800) == 100);
	CHECK(rtw_rx_win_place(100, 99) == 100);
	CHECK(rtw_rx_win_place(4090, 5) == 5);
	CHECK(rtw_rx_win_place(5, 4090) == 5);
	CHECK(rtw_rx_win_place(100, 0xffff) == 100);
}

static void test_begin_after_frames_went_up(void)
{
	struct link l, b;

	/*
	 * The peer asks for a session at 100 and goes on sending while the
	 * request waits for the command thread: 100 .. 104 go up without a
	 * session, the last trusted number after them is 105. The window
	 * begins there and 105 goes up at once. Placed at the request's
	 * number, it waits for 100 .. 104, which do not come again (rule
	 * before: b).
	 */
	link_init(&l, 64);
	rtw_rx_win_begin(&l.start, &l.started, rtw_rx_win_place(100, 105));
	link_init(&b, 64);
	rtw_rx_win_begin(&b.start, &b.started, 100);
	CHECK(l.start == 105 && !l.started);
	CHECK(link_rx(&l, 105, 106) == RTW_RX_WIN_IN && l.delivered == 1 && l.start == 106);
	CHECK(link_rx(&b, 105, 106) == RTW_RX_WIN_IN && b.delivered == 0 && b.start == 100 && b.waits[105]);
	/* a frame of the peer still on its way from before goes up past the window */
	CHECK(link_rx(&l, 104, 105) == RTW_RX_WIN_OLD);
	link_init(&l, 64);
	rtw_rx_win_begin(&l.start, &l.started, rtw_rx_win_place(100, 105));
	CHECK(link_rx(&l, 103, 104) == RTW_RX_WIN_BEFORE && l.delivered == 1 && l.start == 105);

	/* nothing went up past the request: its number */
	CHECK(rtw_rx_win_place(100, 100) == 100 && rtw_rx_win_place(100, 90) == 100);
	CHECK(rtw_rx_win_place(100, RTW_RX_WIN_UNPLACED) == 100);
	/* across the wrap */
	link_init(&l, 64);
	rtw_rx_win_begin(&l.start, &l.started, rtw_rx_win_place(4094, 3));
	CHECK(l.start == 3);
	CHECK(link_rx(&l, 3, 50) == RTW_RX_WIN_IN && l.delivered == 1 && l.start == 4);
}

/* ---- how long a hole is waited for */

static void test_hole_wait_every_state(void)
{
	static const unsigned long timeouts[] = { 1, 5, 13, 100 };
	static const unsigned long bases[] = { 0, 1, 1000, (unsigned long)-1 - 3, (unsigned long)-1 };
	unsigned i, j;
	unsigned long w;

	for (i = 0; i < sizeof(timeouts) / sizeof(timeouts[0]); i++) {
		unsigned long t = timeouts[i];

		for (j = 0; j < sizeof(bases) / sizeof(bases[0]); j++) {
			unsigned long since = bases[j];	/* the clock may wrap between a frame's arrival and now */

			for (w = 0; w <= 3 * t + 2; w++) {
				unsigned long left = rtw_rx_hole_wait_left(since + w, since, t);

				/* given up only when the oldest frame has waited longer than the time, as mac80211's time_after() */
				CHECK((left == 0) == (w > t));
				/* and otherwise the answer is the first moment at which it is given up */
				if (left) {
					CHECK(rtw_rx_hole_wait_left(since + w + left, since, t) == 0);
					CHECK(rtw_rx_hole_wait_left(since + w + left - 1, since, t) != 0);
				}
			}
		}
	}
}

/*
 * A link with loss, as the driver runs the timer: frames arrive in order,
 * some are lost on the air and come again later, some never. The timer is
 * armed when frames begin to wait and runs the rule; a hole is skipped only
 * by it.
 */
#define SIM_N 4096

struct sim {
	u16 start;
	u8 started;
	unsigned long timeout;
	unsigned long timer_at;
	int armed;
	u8 waits[SIM_N];
	unsigned long since[SIM_N];
	u8 skipped[SIM_N];		/* the number was given up by the timer */
	unsigned nwait;
	unsigned delivered, lost_late, skips;
};

static unsigned long sim_oldest(const struct sim *s, unsigned long now)
{
	unsigned long oldest = now, age = 0;
	unsigned q;

	for (q = 0; q < SIM_N; q++) {
		if (s->waits[q] && now - s->since[q] >= age) {
			age = now - s->since[q];
			oldest = s->since[q];
		}
	}
	return oldest;
}

static void sim_deliver(struct sim *s, u16 seq, unsigned long now)
{
	s->waits[seq] = 0;
	s->nwait--;
	s->delivered++;
	/* no frame is held longer than the time and the tick the comparison takes */
	CHECK(now - s->since[seq] <= s->timeout + 1);
}

static void sim_run(struct sim *s, unsigned long now)
{
	while (s->waits[s->start]) {
		sim_deliver(s, s->start, now);
		s->start = (s->start + 1) & 0xfff;
	}
}

static void sim_timer(struct sim *s, unsigned long now)
{
	s->armed = 0;
	while (s->nwait) {
		unsigned long oldest = sim_oldest(s, now);
		unsigned long left = rtw_rx_hole_wait_left(now, oldest, s->timeout);

		if (left) {
			s->timer_at = now + left;
			s->armed = 1;
			return;
		}
		/* the hole at the start is given up: only because a frame has waited the whole time behind it */
		CHECK(now - oldest > s->timeout);
		while (!s->waits[s->start]) {
			s->skipped[s->start] = 1;
			s->skips++;
			s->start = (s->start + 1) & 0xfff;
		}
		sim_run(s, now);
	}
}

static void sim_rx(struct sim *s, u16 seq, unsigned long now)
{
	enum rtw_rx_win_act a = rtw_rx_win_frame(&s->start, &s->started, 64, RTW_RX_PN_NONE, seq);

	if (a == RTW_RX_WIN_OLD) {
		if (s->skipped[seq])
			s->lost_late++;
		return;
	}
	if (s->waits[seq])
		return;
	/* the driver's in-order release also takes what a moved window left behind it */
	if (a == RTW_RX_WIN_SHIFT) {
		unsigned q;

		for (q = 0; q < SIM_N; q++)
			if (s->waits[q] && ((q - s->start) & 0xfff) >= 0x800)
				sim_deliver(s, (u16)q, now);
		sim_run(s, now);
	}
	if (seq == ((s->start - 1) & 0xfff)) {	/* it was the start: the next owed */
		s->delivered++;
		sim_run(s, now);
	} else {
		s->waits[seq] = 1;
		s->since[seq] = now;
		s->nwait++;
	}
	if (s->nwait && !s->armed) {
		s->timer_at = now + rtw_rx_hole_wait_left(now, sim_oldest(s, now), s->timeout);
		s->armed = 1;
	}
	if (!s->nwait)
		s->armed = 0;
}

static unsigned sim_rand(unsigned *x)
{
	*x = *x * 1664525u + 1013904223u;
	return *x >> 8;
}

/*
 * frames per tick, loss in 1/256, and how late a lost frame comes again (in
 * ticks, up to); the clock starts just before it wraps.
 */
static void test_hole_timer_link(unsigned per_tick, unsigned loss, unsigned late_max, unsigned long timeout, unsigned seed)
{
	static struct sim s;
	static unsigned long again_at[SIM_N];
	unsigned long t0 = (unsigned long)-1 - 50, t;
	unsigned sent = 0, q, r = seed, in_time = 0, in_time_lost = 0;
	static unsigned long first_wait[SIM_N];

	memset(&s, 0, sizeof(s));
	memset(again_at, 0, sizeof(again_at));
	memset(first_wait, 0, sizeof(first_wait));
	s.start = RTW_RX_WIN_UNPLACED;
	s.timeout = timeout;

	for (t = 1; sent < 3000 || t < 3000 / per_tick + 4 * late_max + 4 * timeout; t++) {
		unsigned long now = t0 + t;
		unsigned k;

		if (s.armed && now - s.timer_at < (unsigned long)-1 / 2)
			sim_timer(&s, now);
		/* frames that come again */
		for (q = 0; q < SIM_N; q++) {
			if (again_at[q] == t) {
				unsigned lost_before = s.lost_late;

				/* in time: no frame behind it has waited the whole time yet */
				if (first_wait[q] && t - first_wait[q] <= timeout) {
					in_time++;
					sim_rx(&s, (u16)q, now);
					in_time_lost += s.lost_late - lost_before;
				} else {
					sim_rx(&s, (u16)q, now);
				}
				again_at[q] = 0;
			}
		}
		for (k = 0; k < per_tick && sent < 3000; k++, sent++) {
			u16 seq = (u16)(sent & 0xfff);

			if (sent > 2 && sim_rand(&r) % 256 < loss) {
				if (sim_rand(&r) % 16)	/* one lost frame in 16 never comes again */
					again_at[seq] = t + 1 + sim_rand(&r) % late_max;
				continue;
			}
			/* the first frame that arrives behind a missing one starts the wait for it */
			for (q = 1; q < 64; q++) {
				u16 below = (u16)((seq - q) & 0xfff);

				if (again_at[below] && !first_wait[below])
					first_wait[below] = t;
			}
			sim_rx(&s, seq, now);
		}
	}
	/* a frame that came again while nothing behind it had waited the whole time was never given up */
	CHECK(in_time_lost == 0);
	CHECK(in_time > 0 || loss == 0);
	CHECK(s.nwait == 0);
	CHECK(s.delivered > 2000);
}
/*
 * The copy test's small rules against models of their own, over every case
 * in small ranges: the order of sequence numbers as distances, and packet
 * numbers one at a time.
 */
static void test_copy_rules_every_case(void)
{
	unsigned a, b, a_end, b_end, hb, ha, be, ap, pn, pn_end, k;

	for (a = 0; a < 4096; a++)
		for (b = 0; b < 4096; b++) {
			unsigned d = (b + 4096 - a) & 0xfff;	/* how far b is ahead of a */

			CHECK(rtw_rx_sn_before((u16)a, (u16)b) == (d >= 1 && d <= 2048));
		}
	for (a = 0; a < 8; a++)
		for (a_end = a; a_end < 8; a_end++)
			for (b = 0; b < 8; b++)
				for (b_end = b; b_end < 8; b_end++) {
					int common = 0;

					for (k = a; k <= a_end; k++)
						common |= k >= b && k <= b_end;
					CHECK(rtw_rx_pn_overlap(a, a_end, b, b_end) == common);
				}
	for (hb = 0; hb < 2; hb++)
		for (ha = 0; ha < 2; ha++)
			for (be = 0; be < 8; be++)
				for (ap = 0; ap < 8; ap++)
					for (pn = 0; pn < 8; pn++)
						for (pn_end = pn; pn_end < 8; pn_end++) {
							int fits = 1;

							for (k = pn; k <= pn_end; k++)
								fits &= (!hb || k > be) && (!ha || k < ap);
							CHECK(rtw_rx_pn_fits(hb, be, ha, ap, pn, pn_end) == fits);
						}
}

/*
 * The walk and the verdict on the packet number against the definition,
 * written apart from the header: random
 * queues of a window (two keys, spans, wrap), frames arriving in it, behind
 * it and far ahead, the queue walked in a random order.
 */
struct m_frame {
	u16 seq;
	u8 key;
	u64 pn, end;
};

/* whether pn .. end fits at seq among q[] of key 1, leaving out the frame at index skip */
static int m_fits(const struct m_frame *q, unsigned n, unsigned skip, u16 seq, u64 pn, u64 end)
{
	unsigned i, best_b = 4096, best_a = 4096;
	int hb = 0, ha = 0;
	u64 be = 0, ap = 0, k;

	for (i = 0; i < n; i++) {
		unsigned back = (seq + 4096 - q[i].seq) & 0xfff, ahead = (q[i].seq + 4096 - seq) & 0xfff;

		if (i == skip || q[i].key != 1 || q[i].seq == seq)
			continue;
		if (back >= 1 && back <= 2048) {
			if (back < best_b) {
				best_b = back;
				hb = 1;
				be = q[i].end;
			}
		} else if (ahead < best_a) {
			best_a = ahead;
			ha = 1;
			ap = q[i].pn;
		}
	}
	for (k = pn; k <= end; k++)
		if ((hb && k <= be) || (ha && k >= ap))
			return 0;
	return 1;
}

/* xorshift32: the low bits of successive draws are not tied to each other (state never 0) */
static unsigned t_rand(unsigned *x)
{
	*x ^= *x << 13;
	*x ^= *x >> 17;
	*x ^= *x << 5;
	return *x;
}

static void test_copy_walk_model(void)
{
	unsigned seed = 7, run, counts[3] = { 0, 0, 0 };

	for (run = 0; run < 400000; run++) {
		struct m_frame q[8], f;
		unsigned n = t_rand(&seed) % 8, order[8], i, j, twins = 0, twin = 0, where;
		u16 start = (u16)(t_rand(&seed) & 0xfff), twin_seq = 0xffff;
		/* the walk's neighbor payloads are only meaningful when its has_below and
		 * has_above say so; the zeroing gives the ones that stay unused a defined value */
		struct rtw_rx_copy_walk w = { 0 };
		enum rtw_rx_copy want, got;
		enum rtw_rx_pn_verdict want_pnv;
		int below = 0;
		int taken = 0;
		u64 next = t_rand(&seed) % 16;
		int found = 0;

		for (i = 0; i < n; i++) {
			int again;

			do {
				q[i].seq = (u16)((start + t_rand(&seed) % 64) & 0xfff);
				again = 0;
				for (j = 0; j < i; j++)
					again |= q[j].seq == q[i].seq;
			} while (again);
			q[i].key = t_rand(&seed) % 5 ? 1 : 2;
			q[i].pn = t_rand(&seed) % 16;
			q[i].end = q[i].pn + (t_rand(&seed) % 4 ? 0 : t_rand(&seed) % 3);
			order[i] = i;
		}
		where = t_rand(&seed) % 8;
		f.seq = (u16)((start + (where < 5 ? t_rand(&seed) % 64 : where == 5 ? 4096 - 1 - t_rand(&seed) % 8 : where == 6 ? 100 : 2000)) & 0xfff);
		f.key = 1;
		f.pn = t_rand(&seed) % 16;
		f.end = f.pn + (t_rand(&seed) % 4 ? 0 : t_rand(&seed) % 3);
		for (i = n; i > 1; i--) {
			unsigned r = t_rand(&seed) % i, x = order[i - 1];

			order[i - 1] = order[r];
			order[r] = x;
		}

		/* the definition */
		for (i = 0; i < n; i++)
			if (q[i].key == 1 && q[i].seq != f.seq && q[i].pn <= f.end && f.pn <= q[i].end) {
				twins++;
				twin = i;
			}
		if (!twins)
			want = RTW_RX_COPY_NONE;
		else if (twins == 1 && m_fits(q, n, twin, f.seq, f.pn, f.end) && !m_fits(q, n, twin, q[twin].seq, q[twin].pn, q[twin].end))
			want = RTW_RX_COPY_EVICT;
		else
			want = RTW_RX_COPY_REFUSE;
		for (i = 0; i < n; i++)
			if (q[i].key == 1 && !(want == RTW_RX_COPY_EVICT && i == twin) && q[i].pn <= f.end)
				below = 1;
		for (i = 0; i < n; i++)
			taken |= q[i].seq == f.seq;
		want_pnv = want == RTW_RX_COPY_REFUSE ? RTW_RX_PN_BAD : f.pn == next && !taken ? RTW_RX_PN_NEXT :
			   below ? RTW_RX_PN_OK : RTW_RX_PN_FIRST;

		/* the header, as the driver walks it */
		/* a number of more than 12 bits is taken as its 12 bits, as the window takes it */
		rtw_rx_copy_begin(&w, (u16)(f.seq | (run & 1 ? 0x1000 : 0)), f.pn, f.end);
		for (i = 0; i < n; i++) {
			const struct m_frame *p = &q[order[i]];

			if (rtw_rx_copy_scan(&w, p->seq, p->key == f.key, p->pn, p->end)) {
				twin_seq = p->seq;
				found = 1;
			}
		}
		CHECK(found == (twins > 0));
		if (twins == 1)
			CHECK(twin_seq == q[twin].seq);
		if (found)
			for (i = 0; i < n; i++) {
				const struct m_frame *p = &q[order[i]];

				rtw_rx_copy_place(&w, p->seq, p->key == f.key, p->pn, p->end);
			}
		got = rtw_rx_copy_verdict(&w);
		CHECK(got == want);
		CHECK(rtw_rx_pn_judge(&w, got, next) == want_pnv);
		counts[want]++;
	}
	/* the cases the run must have reached */
	CHECK(counts[RTW_RX_COPY_NONE] > 1000 && counts[RTW_RX_COPY_REFUSE] > 1000 && counts[RTW_RX_COPY_EVICT] > 1000);
}

/* frames 0 .. 8 delivered (packet numbers 1 .. 9), 9 lost, 10 .. 20 waiting (11 .. 21), lost ones left out */
static void link_hole_scene(struct link *l, unsigned lost_too)
{
	unsigned i;

	link_init(l, 64);
	for (i = 0; i <= 20; i++)
		if (i != 9 && i != lost_too)
			link_rx(l, (u16)i, i + 1);
}

static void test_copy_of_a_waiting_frame(void)
{
	struct link l, b;
	unsigned i;

	/*
	 * The review's proof of concept: a copy of the waiting frame 15
	 * (packet number 16) sent as 2015. It would move the window past
	 * every frame that waits. Refused: the window stays at the hole, and
	 * when 9 comes everything is delivered.
	 */
	link_hole_scene(&l, 99);
	CHECK(l.delivered == 9 && l.start == 9);
	CHECK(link_rx(&l, 2015, 16) == RTW_RX_WIN_STALE);
	CHECK(l.start == 9 && l.waits[15] && l.evicted == 0);
	CHECK(link_rx(&l, 21, 22) == RTW_RX_WIN_IN);
	CHECK(link_rx(&l, 9, 10) == RTW_RX_WIN_IN);
	CHECK(l.delivered == 22 && l.start == 22 && l.stale == 1);
	/* the rule before: the same copy costs every frame that waited */
	link_hole_scene(&b, 99);
	b.old_rule = 1;
	CHECK(link_rx(&b, 2015, 16) == RTW_RX_WIN_SHIFT);
	link_rx(&b, 21, 22);
	link_rx(&b, 9, 10);
	CHECK(b.delivered < 22);

	/* a copy of the newest waiting frame (21) at the hole: it would be delivered at once and make 10 .. 20 replays */
	link_hole_scene(&l, 99);
	CHECK(link_rx(&l, 9, 21) == RTW_RX_WIN_STALE);
	CHECK(l.start == 9 && l.waits[20] && l.pn_of[20] == 21);
	link_rx(&l, 9, 10);
	CHECK(l.delivered == 21);

	/* a copy of 12 (13) in an empty place inside the window: it would take 30's place */
	link_hole_scene(&l, 99);
	CHECK(link_rx(&l, 30, 13) == RTW_RX_WIN_STALE);
	CHECK(!l.waits[30] && l.waits[12]);
	link_rx(&l, 9, 10);
	for (i = 21; i <= 30; i++)
		link_rx(&l, (u16)i, i + 1);
	CHECK(l.delivered == 31 && l.start == 31 && l.evicted == 0);

	/* the same frame again with its own number (a block ack retransmission): a duplicate, not a copy */
	link_hole_scene(&l, 99);
	CHECK(link_rx(&l, 12, 13) == RTW_RX_WIN_IN);
	CHECK(l.dup == 1 && l.stale == 0 && l.waits[12]);

	/*
	 * Neither side can be told apart: 12 (13) waits alone, its copy comes
	 * as 11. Both fit where they are; the frame that waits stays.
	 */
	link_init(&l, 64);
	link_run(&l, 0, 1, 9);
	link_rx(&l, 12, 13);
	CHECK(link_rx(&l, 11, 13) == RTW_RX_WIN_STALE);
	CHECK(l.waits[12] && !l.waits[11] && l.evicted == 0);
}

static void test_copy_evicted(void)
{
	struct link l;

	/*
	 * 15 (16) was lost too, and a copy of it heard on the air was planted
	 * at 30 before the peer sent 15 again: nothing waits with its number,
	 * it takes 30's place. When the real 15 comes, it fits between 14 and
	 * 16 and the copy does not fit after 20: the copy leaves the queue, 15
	 * takes its place, and 30 is free for the real 30.
	 */
	link_hole_scene(&l, 15);
	CHECK(link_rx(&l, 30, 16) == RTW_RX_WIN_IN);
	CHECK(l.waits[30]);
	CHECK(link_rx(&l, 15, 16) == RTW_RX_WIN_IN);
	CHECK(l.evicted == 1 && !l.waits[30] && l.waits[15]);
	link_rx(&l, 9, 10);
	CHECK(l.delivered == 21 && l.start == 21);
	link_run(&l, 21, 22, 10);
	CHECK(l.delivered == 31 && l.start == 31 && l.dup == 0 && l.stale == 0);

	/* the copy planted far ahead first moved the window (nothing waited with its number): the real one comes late */
	link_hole_scene(&l, 15);
	CHECK(link_rx(&l, 2000, 16) == RTW_RX_WIN_SHIFT);
	CHECK(link_rx(&l, 15, 16) == RTW_RX_WIN_OLD);
	CHECK(l.evicted == 0);
}

static void test_copy_spans_and_keys(void)
{
	struct link l;

	/* an MSDU of three fragments (11 .. 13) waits at 10: any of its numbers elsewhere is a copy */
	link_init(&l, 64);
	link_run(&l, 0, 1, 9);
	link_rx_key(&l, 10, 1, 11, 2);
	CHECK(link_rx_key(&l, 25, 1, 13, 0) == RTW_RX_WIN_STALE);
	CHECK(link_rx_key(&l, 25, 1, 9 + 1, 1) == RTW_RX_WIN_STALE);	/* 10 .. 11 reaches into it */
	CHECK(link_rx_key(&l, 11, 1, 14, 0) == RTW_RX_WIN_IN);
	CHECK(l.stale == 2 && l.waits[10] && l.waits[11]);

	/* frames of another key are not compared: the same number under key 2 is its own frame */
	CHECK(link_rx_key(&l, 30, 2, 11, 0) == RTW_RX_WIN_IN);
	CHECK(l.waits[30] && l.stale == 2);

	/* numbers that reach into two frames that wait: refused, both stay */
	link_init(&l, 64);
	link_run(&l, 0, 1, 9);
	link_rx(&l, 10, 11);
	link_rx(&l, 11, 12);
	CHECK(link_rx_key(&l, 30, 1, 11, 1) == RTW_RX_WIN_STALE);
	CHECK(l.waits[10] && l.waits[11] && l.evicted == 0);

	/* a frame without a key is never a copy */
	link_init(&l, 64);
	link_run(&l, 0, 1, 9);
	link_rx(&l, 10, 11);
	CHECK(link_rx_key(&l, 30, 0, 11, 0) == RTW_RX_WIN_IN);
}

/* one frame to both links: the same verdict, or late where the rule before called it old */
static void link_rx_both(struct link *a, struct link *b, u16 seq, u64 pn, u16 span)
{
	enum rtw_rx_win_act x = link_rx_key(a, seq, 1, pn, span), y = link_rx_key(b, seq, 1, pn, span);

	CHECK(x == y || (x == RTW_RX_WIN_LATE && y == RTW_RX_WIN_OLD));
}

/*
 * What a real link sends, through the rule before the copy test and late
 * delivery and the rule now, side by side: after every frame both stand at
 * the same start, refuse the same frames, nothing is evicted, and the rule
 * now delivers what the rule before delivered and what it dropped as old
 * only when the packet numbers allow it. Packet numbers taken by other TIDs between frames, MSDUs of
 * several fragments, loss and retransmission with both numbers kept,
 * duplicates, holes given up by the timer, more than 4096 frames.
 */
static void test_copy_legit_streams(void)
{
	static struct link a, b;
	unsigned seed = 11, s;

	for (s = 0; s < 40; s++) {
		u16 lsn[64];
		u64 lpn[64];
		u16 lsp[64];
		unsigned nl = 0, due = 0, i, n = 6000;
		u64 pn = 1 + t_rand(&seed) % 1000;
		u16 sn = (u16)(t_rand(&seed) & 0xfff), psn = 0, psp = 0;
		u64 ppn = 0;
		int have_prev = 0;

		link_init(&a, 64);
		link_init(&b, 64);
		b.old_rule = 1;
		for (i = 0; i < n; i++) {
			u16 span = t_rand(&seed) % 10 ? 0 : (u16)(1 + t_rand(&seed) % 2);
			unsigned r = t_rand(&seed) % 100;

			pn += t_rand(&seed) % 4;			/* other TIDs' frames */
			if (r < 8 && nl < 64) {				/* lost, sent again later */
				lsn[nl] = sn;
				lpn[nl] = pn;
				lsp[nl] = span;
				nl++;
				if (!due)
					due = i + 1 + t_rand(&seed) % 12;
			} else if (r < 10) {
				/* lost for good */
			} else {
				link_rx_both(&a, &b, sn, pn, span);
				psn = sn;
				ppn = pn;
				psp = span;
				have_prev = 1;
			}
			sn = (sn + 1) & 0xfff;
			pn += span + 1;
			if (have_prev && t_rand(&seed) % 20 == 0)	/* a duplicate */
				link_rx_both(&a, &b, psn, ppn, psp);
			if (due && i >= due) {
				unsigned j;

				for (j = 0; j < nl; j++)
					link_rx_both(&a, &b, lsn[j], lpn[j], lsp[j]);
				nl = 0;
				due = 0;
			}
			if (t_rand(&seed) % 25 == 0) {			/* the hole timer */
				link_give_up(&a);
				link_give_up(&b);
			}
			CHECK(a.start == b.start && a.delivered >= b.delivered);
			CHECK(a.stale == b.stale && a.dup == b.dup && a.old + a.late == b.old && a.evicted == 0);
		}
		CHECK(a.delivered > n / 2);
		for (i = 0; i < (1u << 16); i++)
			CHECK(!b.got[i] || a.got[i]);
	}
}


static void test_late(void)
{
	struct link l, b;
	unsigned i;

	/*
	 * 0 .. 8 delivered; 9 (packet number 10) never came, a copy of it heard
	 * on the air is sent as 2009: nothing waits, nothing tells it apart,
	 * the window moves to it. While it waits, the real frames behind the
	 * window come before it in packet numbers no more: old. Once its hole is
	 * given up, every real frame behind the window is the first of its key
	 * and goes up at once, where the rule before dropped them all until the
	 * peer's numbers reached 2009.
	 */
	link_init(&l, 64);
	link_run(&l, 0, 1, 9);
	link_init(&b, 64);
	link_run(&b, 0, 1, 9);
	b.old_rule = 1;
	CHECK(link_rx(&l, 2009, 10) == RTW_RX_WIN_SHIFT);
	CHECK(link_rx(&b, 2009, 10) == RTW_RX_WIN_SHIFT);
	CHECK(link_rx(&l, 10, 11) == RTW_RX_WIN_OLD);		/* 10 waits at 2009 */
	link_rx(&b, 10, 11);
	link_give_up(&l);
	link_give_up(&b);
	CHECK(l.delivered == 10 && l.start == 2010);
	for (i = 11; i < 211; i++) {
		link_rx(&l, (u16)i, i + 1);
		link_rx(&b, (u16)i, i + 1);
	}
	CHECK(l.late == 200 && l.delivered == 210 && l.old == 1);
	CHECK(b.late == 0 && b.delivered == 10 && b.old == 201);
	/* a frame delivered late, sent again: behind on its key, old */
	CHECK(link_rx(&l, 100, 101) == RTW_RX_WIN_OLD);
	/* a frame without a key behind the window: old, as before */
	CHECK(link_rx_key(&l, 300, 0, 0, 0) == RTW_RX_WIN_OLD);
	CHECK(l.late == 200);

	/*
	 * A copy of the unreceived 30 (31) sent as 109 moves the window to 46.
	 * The real 9 .. 29 behind it come before 31 in packet numbers: each is
	 * delivered at once, in order, while the copy waits.
	 */
	link_init(&l, 64);
	link_run(&l, 0, 1, 9);
	CHECK(link_rx(&l, 109, 31) == RTW_RX_WIN_SHIFT);
	CHECK(l.start == 46 && l.waits[109]);
	for (i = 9; i <= 29; i++)
		CHECK(link_rx(&l, (u16)i, i + 1) == RTW_RX_WIN_LATE);
	CHECK(l.late == 21 && l.delivered == 30 && l.waits[109]);
	/* 31 (32) comes after the number that waits: old */
	CHECK(link_rx(&l, 31, 32) == RTW_RX_WIN_OLD);
	/* the copy of 31's numbers in the queue is still a copy: refused */
	CHECK(link_rx(&l, 60, 31) == RTW_RX_WIN_STALE);
}


static void test_next(void)
{
	struct link l, b;

	/*
	 * 0 .. 8 delivered (packet numbers 1 .. 9); the peer's 9 .. 11 carried
	 * no packet number of the key (the peer used the numbers and nothing
	 * protected came: a hole no frame can fill). 12 comes with 10, the very
	 * number the key expects: the start moves to it at once and it goes up,
	 * where the rule before let it wait the hole time.
	 */
	link_init(&l, 64);
	link_run(&l, 0, 1, 9);
	link_init(&b, 64);
	link_run(&b, 0, 1, 9);
	b.old_rule = 1;
	CHECK(link_rx(&l, 12, 10) == RTW_RX_WIN_IN);
	CHECK(l.delivered == 10 && l.start == 13);
	CHECK(link_rx(&b, 12, 10) == RTW_RX_WIN_IN);
	CHECK(b.delivered == 9 && b.start == 9 && b.waits[12]);
	/*
	 * behind the window after that: a frame with a number the key has
	 * taken is stale; one with the number it expects next is late and goes
	 * up (nothing of the key waits)
	 */
	CHECK(link_rx(&l, 10, 10) == RTW_RX_WIN_OLD);
	CHECK(l.delivered == 10 && l.start == 13);
	CHECK(link_rx(&l, 10, 11) == RTW_RX_WIN_LATE);
	CHECK(l.delivered == 11 && l.late == 1 && l.start == 13);

	/* the place is taken: no jump, the frame is a duplicate there */
	link_init(&l, 64);
	link_run(&l, 0, 1, 9);
	link_rx(&l, 12, 20);
	CHECK(link_rx(&l, 12, 10) == RTW_RX_WIN_IN);
	CHECK(l.dup == 1 && l.start == 9 && l.pn_of[12] == 20);

	/* beyond the window: the window moves as for any frame */
	link_init(&l, 64);
	link_run(&l, 0, 1, 9);
	CHECK(link_rx(&l, 109, 10) == RTW_RX_WIN_SHIFT);
	CHECK(l.start == 46 && l.waits[109] && l.delivered == 9);

	/* a frame of another key goes by that key's next number */
	link_init(&l, 64);
	link_run(&l, 0, 1, 9);
	CHECK(link_rx_key(&l, 12, 2, 1, 0) == RTW_RX_WIN_IN);
	CHECK(l.start == 13);
	CHECK(link_rx_key(&l, 20, 2, 5, 0) == RTW_RX_WIN_IN);
	CHECK(l.start == 13 && l.waits[20]);
}


static void test_session_before_the_handshake(void)
{
	struct link l, b;

	/*
	 * The AP opens a session on the TID of the key handshake before the
	 * handshake: the window begins at 0. Messages 1 and 3 (numbers 0 and
	 * 1) are not protected: they go past the window to the gate and do
	 * not move it (rtw_rx_in_session()). The first protected frame, 2,
	 * carries the first number of the new key (1, CCMP): the number the
	 * key expects. It goes up at once; the rule before let it wait the
	 * hole time behind 0 and 1, which never come into the window.
	 */
	link_init(&l, 64);
	rtw_rx_win_begin(&l.start, &l.started, 0);
	link_init(&b, 64);
	b.old_rule = 1;
	rtw_rx_win_begin(&b.start, &b.started, 0);
	CHECK(link_rx(&l, 2, 1) == RTW_RX_WIN_IN);
	CHECK(l.delivered == 1 && l.start == 3);
	link_run(&l, 3, 2, 10);
	CHECK(l.delivered == 11 && l.start == 13 && l.old == 0);
	CHECK(link_rx(&b, 2, 1) == RTW_RX_WIN_IN);
	CHECK(b.delivered == 0 && b.start == 0 && b.waits[2]);

	/*
	 * What it does not cover: the AP's first protected frames went to
	 * another TID (its packet numbers are one counter for all TIDs), so
	 * this TID's first frame carries a number above the one its slot
	 * expects. That frame waits the hole time, as before.
	 */
	link_init(&l, 64);
	rtw_rx_win_begin(&l.start, &l.started, 0);
	CHECK(link_rx(&l, 2, 4) == RTW_RX_WIN_IN);
	CHECK(l.delivered == 0 && l.start == 0 && l.waits[2]);
}

int main(void)
{
	test_fresh_every_state(64, 1, RTW_RX_PN_NONE);
	test_fresh_every_state(64, 0, RTW_RX_PN_NONE);
	test_fresh_every_state(1, 1, RTW_RX_PN_NONE);
	test_fresh_every_state(16, 0, RTW_RX_PN_NONE);
	test_fresh_every_state(255, 1, RTW_RX_PN_NONE);
	test_fresh_every_state(64, 1, RTW_RX_PN_OK);
	test_fresh_every_state(64, 0, RTW_RX_PN_OK);
	test_fresh_every_state(64, 1, RTW_RX_PN_FIRST);
	test_fresh_every_state(64, 0, RTW_RX_PN_FIRST);
	test_fresh_every_state(1, 1, RTW_RX_PN_FIRST);
	test_fresh_every_state(64, 1, RTW_RX_PN_NEXT);
	test_fresh_every_state(64, 0, RTW_RX_PN_NEXT);
	test_fresh_every_state(1, 1, RTW_RX_PN_NEXT);
	test_fresh_every_state(16, 0, RTW_RX_PN_NEXT);
	test_stale_every_state(64, 1);
	test_stale_every_state(64, 0);
	test_stale_every_state(1, 0);
	test_replay_far_ahead();
	test_replay_just_ahead();
	test_replay_before_the_first_frame();
	test_retransmissions();
	test_begin_head_lost();
	test_begin_frames_before();
	test_begin_again();
	test_place_every_number();
	test_begin_after_frames_went_up();
	test_hole_wait_every_state();
	test_hole_timer_link(8, 0, 4, 5, 1);
	test_hole_timer_link(8, 12, 3, 5, 2);		/* loss, quick retransmission */
	test_hole_timer_link(8, 40, 12, 5, 3);		/* heavy loss, late ones too: holes all the time */
	test_hole_timer_link(1, 40, 30, 5, 4);
	test_hole_timer_link(16, 25, 8, 10, 5);
	test_copy_rules_every_case();
	test_copy_walk_model();
	test_copy_of_a_waiting_frame();
	test_copy_evicted();
	test_copy_spans_and_keys();
	test_copy_legit_streams();
	test_late();
	test_next();
	test_session_before_the_handshake();
	printf("rx-reorder-test: %lu checks, %lu failed\n", t_checks, t_failures);
	return t_failures ? 1 : 0;
}
