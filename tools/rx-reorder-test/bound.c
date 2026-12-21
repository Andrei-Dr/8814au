// SPDX-License-Identifier: GPL-2.0
/*
 * The bound of what forged and copied frames can cost a TID's reorder
 * window, and what real links lose, under the rules of
 * include/rtw_rx_reorder.h and include/rtw_rx_bar.h as the driver calls
 * them: the verdict on the packet number (stale; the copy walk,
 * rtw_rx_copy_scan(), rtw_rx_copy_place(), rtw_rx_copy_verdict(), with the
 * eviction; rtw_rx_pn_judge()), the window (rtw_rx_win_frame()), and the
 * reach of a block ack request (rtw_rx_bar_reach(), rtw_rx_bar_ssn(),
 * rtw_rx_bar_moves_window()). Around them a model of the rest of the
 * driver: the queue, the in-order release, the replay check at delivery,
 * and the hole timer, which gives a hole up once the frame in front of the
 * queue has waited HOLE arrivals (about one REORDER_WAIT_TIME).
 *
 * Each case runs twice: under the rules now, and under the rule of
 * 83eb8d2d (only a stale frame refused; no copy test, no late delivery, no
 * jump to the key's next number), on the same frames. Lost: real frames
 * sent and not delivered.
 *
 * The attacker of the bound: frames 0 .. 8 delivered, 9 and 10 never
 * received, 11 .. 20 waiting; copies of any frame not yet delivered (packet
 * numbers 10 .. 21) sent with any sequence number 9 .. 45, +100 or +2000;
 * one and two copies every way, three sampled; with and without the block
 * ack retransmission of 9 and 10; then 120 real frames. Required: no run
 * loses more than 40; none loses more than 38 more than the rule of
 * 83eb8d2d on the same frames, and none that evicts a real frame more than
 * 15 more.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint64_t u64;

#include "rtw_rx_reorder.h"
#include "rtw_rx_bar.h"

static unsigned long t_checks, t_failures;

#define CHECK(cond) \
	do { \
		t_checks++; \
		if (!(cond)) { \
			if (t_failures++ < 40) \
				fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
		} \
	} while (0)

#define SZ	64
#define HOLE	40
#define NOW	1		/* the rules now */
#define BASE	0		/* the rule of 83eb8d2d */

struct fr {
	u16 sn;
	u64 pn;
	u8 prot, real;
	int age;
};

static struct fr q[4096];
static int nq;
static u16 start, reach;
static u8 started;
static u64 next;
static int rule, clamp;
static long dlv_real, dlv_fake, ref_real, drop_old, late, evicted, evreal, wait_sum, wait_n;

static u16 dist(u16 s)
{
	return (u16)(s - start) & 0xfff;
}

/* the replay check at delivery, then up */
static void deliver(const struct fr *f)
{
	if (f->prot) {
		if (f->pn < next)
			return;
		next = f->pn + 1;
	}
	if (f->real) {
		dlv_real++;
		wait_sum += f->age;
		wait_n++;
	} else {
		dlv_fake++;
	}
}

static void rm(int i)
{
	q[i] = q[--nq];
}

/* the in-order release: what is behind the start, in order, then the run at it */
static void in_order(void)
{
	for (;;) {
		int b = -1, i;
		struct fr f;

		for (i = 0; i < nq; i++)
			if (dist(q[i].sn) >= 0x800 && (b < 0 || dist(q[i].sn) < dist(q[b].sn)))
				b = i;
		if (b >= 0) {
			f = q[b];
			rm(b);
			deliver(&f);
			continue;
		}
		for (i = 0; i < nq; i++)
			if (q[i].sn == start) {
				b = i;
				break;
			}
		if (b < 0)
			break;
		f = q[b];
		rm(b);
		start = (start + 1) & 0xfff;
		deliver(&f);
	}
}

/* one arrival's time: the hole in front of the queue is given up once its first frame has waited HOLE */
static void tick(void)
{
	int b = -1, i;

	for (i = 0; i < nq; i++) {
		q[i].age++;
		if (b < 0 || dist(q[i].sn) < dist(q[b].sn))
			b = i;
	}
	if (b >= 0 && q[b].age >= HOLE) {
		start = q[b].sn;
		in_order();
	}
}

/* rtw_rx_frame_pn(): the verdict on the packet number, with the eviction */
static enum rtw_rx_pn_verdict frame_pn(const struct fr *f)
{
	enum rtw_rx_copy copy = RTW_RX_COPY_NONE;
	/* the walk's neighbor payloads are only meaningful when its has_below and
	 * has_above say so; the zeroing gives the ones that stay unused a defined value */
	struct rtw_rx_copy_walk w = { 0 };
	int twin = -1, i;

	if (!f->prot)
		return RTW_RX_PN_NONE;
	if (f->pn < next)
		return RTW_RX_PN_BAD;
	if (rule == BASE)
		return RTW_RX_PN_OK;
	rtw_rx_copy_begin(&w, f->sn, f->pn, f->pn);
	for (i = 0; i < nq; i++)
		if (rtw_rx_copy_scan(&w, q[i].sn, q[i].prot, q[i].pn, q[i].pn))
			twin = i;
	if (twin >= 0) {
		for (i = 0; i < nq; i++)
			rtw_rx_copy_place(&w, q[i].sn, q[i].prot, q[i].pn, q[i].pn);
		copy = rtw_rx_copy_verdict(&w);
	}
	if (copy == RTW_RX_COPY_EVICT) {
		evicted++;
		if (q[twin].real)
			evreal++;
		rm(twin);
	}
	return rtw_rx_pn_judge(&w, copy, next);
}

/* recv_indicatepkt_reorder() */
static void rx(u16 sn, u64 pn, int prot, int real)
{
	struct fr f = { (u16)(sn & 0xfff), pn, (u8)prot, (u8)real, 0 };
	enum rtw_rx_win_act a = rtw_rx_win_frame(&start, &started, SZ, frame_pn(&f), f.sn);
	int i, taken = 0;

	switch (a) {
	case RTW_RX_WIN_OLD:
		drop_old++;
		break;
	case RTW_RX_WIN_LATE:
		late++;
		deliver(&f);
		break;
	case RTW_RX_WIN_STALE:
		if (real)
			ref_real++;
		break;
	case RTW_RX_WIN_BEFORE:
		deliver(&f);
		break;
	default:
		reach = rtw_rx_bar_reach(start, reach, f.sn);
		for (i = 0; i < nq; i++)
			taken |= q[i].sn == f.sn;
		if (!taken)
			q[nq++] = f;
		in_order();
		break;
	}
	tick();
}

/* rtw_rx_reorder_bar() */
static void bar(u16 ssn)
{
	ssn &= 0xfff;
	if (clamp)
		ssn = rtw_rx_bar_ssn(start, reach, ssn);
	if (!rtw_rx_bar_moves_window(1, start, ssn))
		return;
	start = ssn;
	in_order();
}

/* a session begins at ssn, its key's next number nx */
static void reset(int r, u16 ssn, u64 nx)
{
	rule = r;
	nq = 0;
	rtw_rx_win_begin(&start, &started, ssn);
	reach = 0xffff;
	next = nx;
	dlv_real = dlv_fake = ref_real = drop_old = late = evicted = evreal = wait_sum = wait_n = 0;
}

static void flush(void)
{
	int i;

	for (i = 0; i < 3 * HOLE; i++)
		tick();
}

/*
 * The peer: n frames from psn/ppn on; frames loss_from .. +loss_len lost,
 * sent again (same numbers) retx frames later when retx >= 0; other: the
 * packet numbers other TIDs take before each frame.
 */
static u16 psn;
static u64 ppn;

static void peer_r(int n, int loss_from, int loss_len, int other, int retx, long *sent)
{
	u16 lsn[256];
	u64 lpn[256];
	int nl = 0, since = -1, i, j;

	for (i = 0; i < n; i++, psn++, ppn++) {
		ppn += other;
		if (i >= loss_from && i < loss_from + loss_len) {
			if (nl < 256) {
				lsn[nl] = psn;
				lpn[nl] = ppn;
				nl++;
			}
			since = 0;
			continue;
		}
		rx(psn, ppn, 1, 1);
		(*sent)++;
		if (retx >= 0 && since >= 0 && ++since > retx) {
			for (j = 0; j < nl; j++) {
				rx(lsn[j], lpn[j], 1, 1);
				(*sent)++;
			}
			nl = 0;
			since = -1;
		}
	}
}

static void peer(int n, int loss_from, int loss_len, int other, long *sent)
{
	peer_r(n, loss_from, loss_len, other, -1, sent);
}

/* frames 0 .. 8 delivered (1 .. 9), the next frame's numbers left out (lost on the air) */
static void head9(long *s)
{
	psn = 0;
	ppn = 1;
	peer(9, 1000, 0, 0, s);
	psn++;
	ppn++;
}

typedef void (*scene)(long *s);
static int K;

/* the attacker cases E1 .. E6 and E5b .. E5e */
static void sE1(long *s)
{
	head9(s);
	peer(11, 1000, 0, 0, s);
	rx(15 + 2000, 16, 1, 0);
	rx(9, 10, 1, 1);
	(*s)++;
	peer(200, 1000, 0, 0, s);
}

static void sE2(long *s)
{
	head9(s);
	peer(11, 1000, 0, 0, s);
	rx(9, 21, 1, 0);
	rx(9, 10, 1, 1);
	(*s)++;
	peer(200, 1000, 0, 0, s);
}

static void sE2b(long *s)
{
	head9(s);
	peer(11, 5, 1, 0, s);
	rx(15, 21, 1, 0);
	rx(9, 10, 1, 1);
	(*s)++;
	peer(200, 1000, 0, 0, s);
}

static void sE3(long *s)
{
	head9(s);
	rx(9 + 2000, 10, 1, 0);
	peer(200, 1000, 0, 0, s);
}

static void sE4x(long *s, int at)
{
	u64 cp;

	psn = 0;
	ppn = 1;
	peer(9, 1000, 0, 0, s);
	ppn += 1000;
	cp = ppn;
	psn++;
	ppn++;
	rx((u16)(9 + at), cp, 1, 0);
	peer(1200, 1000, 0, 0, s);
}

static void sE4(long *s)
{
	sE4x(s, 1100);
}

static void sE4b(long *s)
{
	sE4x(s, 1050);
}

static void sE5(long *s)
{
	head9(s);
	rx(9 + 30, 10, 1, 0);
	peer(200, 1000, 0, 0, s);
}

/* 9 and 10 never received; the copy of 10 (11, not the key's next) planted at +at */
static void sE5bx(long *s, int at, int retx)
{
	psn = 0;
	ppn = 1;
	peer(9, 1000, 0, 0, s);
	psn += 2;
	ppn += 2;
	rx((u16)(9 + at), 11, 1, 0);
	if (retx) {
		peer(5, 1000, 0, 0, s);
		rx(9, 10, 1, 1);
		rx(10, 11, 1, 1);
		*s += 2;
		peer(195, 1000, 0, 0, s);
	} else {
		peer(200, 1000, 0, 0, s);
	}
}

static void sE5b(long *s)
{
	sE5bx(s, 30, 0);
}

static void sE5c(long *s)
{
	sE5bx(s, 30, 1);
}

static void sE5e(long *s)
{
	sE5bx(s, 63, 0);
}

static void sE5d(long *s)
{
	head9(s);
	rx(9 + 30, 10, 1, 0);
	peer(5, 1000, 0, 0, s);
	rx(9, 10, 1, 1);
	(*s)++;
	peer(195, 1000, 0, 0, s);
}

static void sE6(long *s)
{
	u64 cp;

	head9(s);
	peer(11, 1000, 0, 0, s);
	cp = ppn;
	psn++;
	ppn++;
	rx(21 + 2000, cp, 1, 0);
	rx(9, 10, 1, 1);
	(*s)++;
	peer(200, 1000, 0, 0, s);
}

/* legit: loss runs, rekey, prelude, two TIDs */
static void sA(long *s)
{
	psn = 0;
	ppn = 1;
	peer(400, 50, K, 0, s);
}

static void sAr(long *s)
{
	psn = 0;
	ppn = 1;
	peer_r(400, 50, K, 0, 5, s);
}

static void sD(long *s)
{
	psn = 0;
	ppn = 1;
	peer(400, 50, K, 3, s);
}

static void sDr(long *s)
{
	psn = 0;
	ppn = 1;
	peer_r(400, 50, K, 3, 5, s);
}

static void sB(long *s)
{
	psn = (u16)K;
	ppn = 1;
	peer(200, 1000, 0, 0, s);
}

/*
 * A key replaced after 100 frames, K numbers of the old key lost: the
 * driver keeps one rx_key per key slot, so the new key is the same key to
 * the walk, and its packet numbers start over (rtw_rx_pn_reset()) at 1, or
 * at 6 when the peer used 5 before the switch.
 */
static void sCx(long *s, u64 first)
{
	psn = 0;
	ppn = 1;
	peer(100, 1000, 0, 0, s);
	next = 1;
	ppn = first;
	psn = (u16)(psn + K);
	peer(300, 1000, 0, 0, s);
}

static void sC(long *s)
{
	sCx(s, 1);
}

static void sC2(long *s)
{
	sCx(s, 6);
}

/* lost under each rule, the case run from a new session */
static long run(int r, scene f)
{
	long s = 0;

	reset(r, 0, 1);
	clamp = 1;
	f(&s);
	flush();
	return s - dlv_real;
}

static void test_cases(void)
{
	static const struct { scene f; const char *name; long base, now; } atk[] = {
		{ sE1, "E1 queued copy at +2000", 201, 0 },
		{ sE2, "E2 newest queued copy at the hole", 12, 0 },
		{ sE2b, "E2b newest queued copy at an inner hole", 5, 0 },
		{ sE3, "E3 unreceived copy, empty queue, +2000", 200, 39 },
		{ sE4, "E4 lead 1000 (other TID), copy +1100", 1100, 39 },
		{ sE4b, "E4b lead 1000 (other TID), copy +1050", 1050, 39 },
		{ sE5, "E5 unreceived next copy, empty queue, +30", 1, 0 },
		{ sE5b, "E5b unreceived copy planted +30", 1, 1 },
		{ sE5c, "E5c = E5b + retransmission of 9, 10", 1, 0 },
		{ sE5d, "E5d = E5 + retransmission of 9", 1, 1 },
		{ sE5e, "E5e = E5b planted at +63", 21, 0 },
		{ sE6, "E6 unreceived tail copy, queue full, +2000", 201, 39 },
	};
	static const int kc[] = { 1, 32, 63, 64, 65, 100 };
	unsigned i;

	for (i = 0; i < sizeof(atk) / sizeof(atk[0]); i++) {
		long b = run(BASE, atk[i].f), n = run(NOW, atk[i].f);

		printf("  %-46s base %5ld  now %3ld\n", atk[i].name, b, n);
		CHECK(b == atk[i].base && n == atk[i].now);
	}
	for (i = 0; i < sizeof(kc) / sizeof(kc[0]); i++) {
		K = kc[i];
		CHECK(run(BASE, sC) == 0 && run(NOW, sC) == 0);
		CHECK(run(BASE, sC2) == 0 && run(NOW, sC2) == 0);
	}
	printf("  C, C2 rekey, old-key numbers lost 1 .. 100: 0 lost\n");
	for (K = 1; K <= 4; K += 3)
		CHECK(run(BASE, sB) == 0 && run(NOW, sB) == 0);
	K = 70;
	CHECK(run(BASE, sD) == 0 && run(NOW, sD) == 0);
	printf("  B prelude, D two TIDs (loss run 70): 0 lost\n");
}

/* loss runs 1 .. 200, with and without retransmission, one TID and two: never more lost than the rule before, no real frame refused */
static void test_sweeps(void)
{
	static const struct { scene f; const char *name; long sum; } sw[] = {
		{ sA, "A loss run", 0 }, { sAr, "Ar loss run, retransmitted after 5", 13861 },
		{ sD, "D two TIDs, loss run", 0 }, { sDr, "Dr two TIDs, loss run, retransmitted", 13861 },
		{ sC, "C rekey", 0 }, { sC2, "C2 rekey, lead 5", 0 },
	};
	unsigned i;

	for (i = 0; i < sizeof(sw) / sizeof(sw[0]); i++) {
		long sum_b = 0, sum_n = 0, refs = 0, worse = 0;

		for (K = 1; K <= 200; K++) {
			long b = run(BASE, sw[i].f), n = run(NOW, sw[i].f);

			refs += ref_real;
			sum_b += b;
			sum_n += n;
			worse += n > b;
		}
		printf("  %-38s k 1..200: lost base %6ld now %6ld, now worse in %ld, real frames refused %ld\n",
		       sw[i].name, sum_b, sum_n, worse, refs);
		CHECK(sum_n == sw[i].sum && worse == 0 && refs == 0);
	}
}

/* block ack requests: a real one after the peer gave frames up, and forged ones */
static void test_bar(void)
{
	static const int give_up[] = { 1, 2, 5, 19, 63, 64, 100, 200 };
	static const int forged[] = { 63, 64, 1000, 2047 };
	unsigned j;
	long s;

	for (j = 0; j < sizeof(give_up) / sizeof(give_up[0]); j++) {
		int t = give_up[j];

		s = 0;
		reset(NOW, 0, 1);
		clamp = 1;
		psn = 0;
		ppn = 1;
		peer(t + 20, 20, t, 0, &s);
		bar(psn);
		peer(100, 1000, 0, 0, &s);
		flush();
		CHECK(s - dlv_real == 0);
	}
	s = 0;
	reset(NOW, 0, 1);
	clamp = 1;
	psn = 0;
	ppn = 1;
	peer(25, 20, 5, 0, &s);
	bar(psn);
	flush();
	flush();
	peer(100, 1000, 0, 0, &s);
	flush();
	CHECK(s - dlv_real == 0);
	printf("  G real request after 1 .. 200 frames given up, Gi then idle: 0 lost\n");
	for (j = 0; j < sizeof(forged) / sizeof(forged[0]); j++) {
		int r;

		for (r = 0; r < 2; r++) {
			long lost;

			s = 0;
			reset(NOW, 0, 1);
			clamp = 1;
			psn = 0;
			ppn = 1;
			peer(20, 1000, 0, 0, &s);
			bar((u16)(psn + forged[j]));
			if (r)
				peer_r(2200, 50, 3, 0, 5, &s);
			else
				peer(2200, 1000, 0, 0, &s);
			flush();
			lost = s - dlv_real;
			CHECK(lost == 0);
		}
	}
	printf("  F forged request +63 .. +2047, F2 with loss retransmitted: 0 lost\n");
}

/* the attacker of the bound */
#define NPOS 39
static u16 posv[NPOS];

static long mrun(int r, int retx, int n, const int *pi, const int *pp)
{
	long s = 0;
	int i;

	reset(r, 0, 1);
	clamp = 1;
	psn = 0;
	ppn = 1;
	peer(9, 1000, 0, 0, &s);
	psn += 2;
	ppn += 2;
	peer(10, 1000, 0, 0, &s);
	for (i = 0; i < n; i++)
		rx(posv[pi[i]], (u64)(10 + pp[i]), 1, 0);
	if (retx) {
		rx(9, 10, 1, 1);
		rx(10, 11, 1, 1);
		s += 2;
	}
	peer(120, 1000, 0, 0, &s);
	flush();
	return s - dlv_real;
}

static void test_bound(void)
{
	int retx, n, i;

	for (i = 0; i < 37; i++)
		posv[i] = (u16)(9 + i);
	posv[37] = 9 + 100;
	posv[38] = 9 + 2000;
	for (retx = 0; retx < 2; retx++)
		for (n = 1; n <= 3; n++) {
			long iters = 1, it, worst = 0, worst_b = 0, excess = -99999, ev_runs = 0, ev_excess = -99999;
			unsigned seed = 12345;
			int pi[3], pp[3];

			for (i = 0; i < n; i++)
				iters *= NPOS * 12;
			if (n == 3)
				iters = 300000;
			for (it = 0; it < iters; it++) {
				long l0, l1, ev;

				if (n <= 2) {
					long x = it;

					for (i = 0; i < n; i++) {
						pi[i] = (int)(x % NPOS);
						x /= NPOS;
						pp[i] = (int)(x % 12);
						x /= 12;
					}
				} else {
					for (i = 0; i < n; i++) {
						seed = seed * 1103515245u + 12345u;
						pi[i] = (int)((seed >> 8) % NPOS);
						seed = seed * 1103515245u + 12345u;
						pp[i] = (int)((seed >> 8) % 12);
					}
				}
				l0 = mrun(BASE, retx, n, pi, pp);
				l1 = mrun(NOW, retx, n, pi, pp);
				ev = evreal;
				if (l1 > worst)
					worst = l1;
				if (l0 > worst_b)
					worst_b = l0;
				if (l1 - l0 > excess)
					excess = l1 - l0;
				if (ev) {
					ev_runs++;
					if (l1 - l0 > ev_excess)
						ev_excess = l1 - l0;
				}
			}
			printf("  %s, %d cop%s (%6ld runs): worst lost %ld (83eb8d2d %ld), most more than 83eb8d2d %+ld; runs evicting a real frame %ld, most more %+ld\n",
			       retx ? "retransmission of 9, 10" : "no retransmission      ", n, n > 1 ? "ies" : "y ", iters,
			       worst, worst_b, excess, ev_runs, ev_runs ? ev_excess : 0);
			CHECK(worst <= 40);
			CHECK(excess <= 38);
			CHECK(!ev_runs || ev_excess <= 15);
		}
}

int main(void)
{
	printf("rx-reorder-bound: cases (lost real frames)\n");
	test_cases();
	test_sweeps();
	test_bar();
	printf("rx-reorder-bound: the attacker of the bound (worst <= 40, more than 83eb8d2d <= 38, evicting <= 15)\n");
	test_bound();
	printf("rx-reorder-bound: %lu checks, %lu failed\n", t_checks, t_failures);
	return t_failures ? 1 : 0;
}
