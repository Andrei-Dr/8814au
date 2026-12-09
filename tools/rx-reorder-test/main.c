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
enum { M_OLD, M_BEFORE, M_IN, M_SHIFT };

static int model(unsigned *start, int *started, unsigned size, unsigned seq)
{
	unsigned ahead;

	if (*start > 0xfff)
		*start = seq;
	ahead = (seq + 4096 - *start) % 4096;
	if (ahead >= 2048)
		return *started ? M_OLD : M_BEFORE;
	*started = 1;
	if (ahead == 0) {
		*start = (*start + 1) % 4096;
		return M_IN;
	}
	if (ahead < size)
		return M_IN;
	*start = (seq + 4096 + 1 - size) % 4096;
	return M_SHIFT;
}

/* a frame that is not stale: every start (and none yet), every number, against the model */
static void test_fresh_every_state(unsigned size, int was_started)
{
	unsigned s, q;

	for (s = 0; s <= 4096; s++) {
		for (q = 0; q < 4096; q++) {
			unsigned ms = s == 4096 ? RTW_RX_WIN_UNPLACED : s;
			u16 start = (u16)ms;
			int mstarted = was_started;
			u8 started = (u8)was_started;
			int m = model(&ms, &mstarted, size, q);
			enum rtw_rx_win_act a = rtw_rx_win_frame(&start, &started, (u16)size, 0, (u16)q);

			CHECK(start == ms);
			CHECK(started == mstarted);
			CHECK((m == M_OLD) == (a == RTW_RX_WIN_OLD));
			CHECK((m == M_BEFORE) == (a == RTW_RX_WIN_BEFORE));
			CHECK((m == M_IN) == (a == RTW_RX_WIN_IN));
			CHECK((m == M_SHIFT) == (a == RTW_RX_WIN_SHIFT));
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
			enum rtw_rx_win_act a = rtw_rx_win_frame(&start, &started, (u16)size, 1, (u16)q);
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
 * it: a frame is stale when its number is below it.
 */
struct link {
	u16 start;
	u8 started;
	u16 size;
	u64 next;
	u8 waits[4096];
	u64 pn_of[4096];
	unsigned delivered, old, stale, dup, before;
};

static void link_init(struct link *l, u16 size)
{
	memset(l, 0, sizeof(*l));
	l->start = RTW_RX_WIN_UNPLACED;
	l->size = size;
	l->next = 1;
}

static void link_release(struct link *l)
{
	/* what the driver's in-order release does: everything behind the start goes up, then the run at it */
	unsigned i;

	for (i = 0; i < 4096; i++) {
		u16 seq = (u16)((l->start + 4096 - 2048 + i) & 0xfff);

		if (i == 2048)
			break;
		if (l->waits[seq]) {
			l->waits[seq] = 0;
			if (l->pn_of[seq] >= l->next) {
				l->next = l->pn_of[seq] + 1;
				l->delivered++;
			}
		}
	}
	while (l->waits[l->start]) {
		l->waits[l->start] = 0;
		if (l->pn_of[l->start] >= l->next) {
			l->next = l->pn_of[l->start] + 1;
			l->delivered++;
		}
		l->start = (l->start + 1) & 0xfff;
	}
}

static enum rtw_rx_win_act link_rx(struct link *l, u16 seq, u64 pn)
{
	enum rtw_rx_win_act a = rtw_rx_win_frame(&l->start, &l->started, l->size, pn < l->next, seq);

	switch (a) {
	case RTW_RX_WIN_STALE:
		l->stale++;
		break;
	case RTW_RX_WIN_BEFORE:
		/* past the window, to the delivery and its replay check */
		l->before++;
		if (pn >= l->next) {
			l->next = pn + 1;
			l->delivered++;
		}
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
		link_release(l);
		break;
	}
	return a;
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
	enum rtw_rx_win_act a = rtw_rx_win_frame(&s->start, &s->started, 64, 0, seq);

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

int main(void)
{
	test_fresh_every_state(64, 1);
	test_fresh_every_state(64, 0);
	test_fresh_every_state(1, 1);
	test_fresh_every_state(16, 0);
	test_fresh_every_state(255, 1);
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
	test_hole_wait_every_state();
	test_hole_timer_link(8, 0, 4, 5, 1);
	test_hole_timer_link(8, 12, 3, 5, 2);		/* loss, quick retransmission */
	test_hole_timer_link(8, 40, 12, 5, 3);		/* heavy loss, late ones too: holes all the time */
	test_hole_timer_link(1, 40, 30, 5, 4);
	test_hole_timer_link(16, 25, 8, 10, 5);
	printf("rx-reorder-test: %lu checks, %lu failed\n", t_checks, t_failures);
	return t_failures ? 1 : 0;
}
