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
enum { M_OLD, M_IN, M_SHIFT };

static int model(unsigned *start, unsigned size, unsigned seq)
{
	unsigned ahead;

	if (*start > 0xfff)
		*start = seq;
	ahead = (seq + 4096 - *start) % 4096;
	if (ahead >= 2048)
		return M_OLD;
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
static void test_fresh_every_state(unsigned size)
{
	unsigned s, q;

	for (s = 0; s <= 4096; s++) {
		for (q = 0; q < 4096; q++) {
			unsigned ms = s == 4096 ? RTW_RX_WIN_UNPLACED : s;
			u16 start = (u16)ms;
			int m = model(&ms, size, q);
			enum rtw_rx_win_act a = rtw_rx_win_frame(&start, (u16)size, 0, (u16)q);

			CHECK(start == ms);
			CHECK((m == M_OLD) == (a == RTW_RX_WIN_OLD));
			CHECK((m == M_IN) == (a == RTW_RX_WIN_IN));
			CHECK((m == M_SHIFT) == (a == RTW_RX_WIN_SHIFT));
		}
	}
}

/*
 * A stale frame: the window is never touched. Behind the window it is old
 * like any other frame there; anywhere else it is refused as stale, and a
 * window that has no start yet does not get one from it.
 */
static void test_stale_every_state(unsigned size)
{
	unsigned s, q;

	for (s = 0; s <= 4096; s++) {
		for (q = 0; q < 4096; q++) {
			u16 was = s == 4096 ? RTW_RX_WIN_UNPLACED : (u16)s;
			u16 start = was;
			enum rtw_rx_win_act a = rtw_rx_win_frame(&start, (u16)size, 1, (u16)q);
			int behind = s != 4096 && (q + 4096 - s) % 4096 >= 2048;

			CHECK(start == was);
			CHECK(a == (behind ? RTW_RX_WIN_OLD : RTW_RX_WIN_STALE));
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
	u16 size;
	u64 next;
	u8 waits[4096];
	u64 pn_of[4096];
	unsigned delivered, old, stale, dup;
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
	enum rtw_rx_win_act a = rtw_rx_win_frame(&l->start, l->size, pn < l->next, seq);

	switch (a) {
	case RTW_RX_WIN_STALE:
		l->stale++;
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

int main(void)
{
	test_fresh_every_state(64);
	test_fresh_every_state(1);
	test_fresh_every_state(16);
	test_fresh_every_state(255);
	test_stale_every_state(64);
	test_stale_every_state(1);
	test_replay_far_ahead();
	test_replay_just_ahead();
	test_replay_before_the_first_frame();
	test_retransmissions();
	printf("rx-reorder-test: %lu checks, %lu failed\n", t_checks, t_failures);
	return t_failures ? 1 : 0;
}
