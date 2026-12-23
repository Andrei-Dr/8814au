// SPDX-License-Identifier: GPL-2.0
/*
 * User-space test of include/rtw_bcn_confirm.h: when a channel switch that a
 * keyless frame announces acts, and what cancels it.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;

#include "rtw_bcn_confirm.h"

static unsigned long t_checks, t_failures;

#define CHECK(cond) \
	do { \
		t_checks++; \
		if (!(cond)) { \
			t_failures++; \
			fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
		} \
	} while (0)

#define NO RTW_CSA_EV_NO_ELEM
#define EL RTW_CSA_EV_ELEM
#define TK RTW_CSA_EV_TICK

/* 100 TU in ms, as the header counts it */
#define BI100 102u

/* the floor at 100 TU: the interval rounded up plus one clock step (rtw_csa_floor_ms()) */
#define FL100 (103u + RTW_CSA_CLOCK_STEP_MS)

static u8 step(struct rtw_csa_pend *p, enum rtw_csa_ev ev, u8 ch, u8 count, u32 now, u16 bi)
{
	return rtw_csa_pend_step(p, ev, ch, count, now, bi);
}

static void fixed_cases(void)
{
	struct rtw_csa_pend p;
	u32 t0;
	int i;

	/* first sight never acts, whatever the count */
	for (i = 0; i < 256; i++) {
		memset(&p, 0, sizeof(p));
		CHECK(step(&p, EL, 36, (u8)i, 1000, 100) == 0);
		CHECK(p.active && p.ch == 36);
	}

	/* an honest switch with count 5: followed at its count-1 beacon */
	memset(&p, 0, sizeof(p));
	CHECK(step(&p, EL, 149, 5, 0, 100) == 0);
	CHECK(step(&p, EL, 149, 4, 102, 100) == 0);
	CHECK(step(&p, EL, 149, 3, 205, 100) == 0);
	CHECK(step(&p, EL, 149, 2, 307, 100) == 0);
	CHECK(step(&p, EL, 149, 1, 410, 100) == 149);
	CHECK(!p.active);

	/* the watchdog alone, when the count-1 beacon is lost: acts once the time is one interval (and a clock step) away */
	memset(&p, 0, sizeof(p));
	CHECK(step(&p, EL, 149, 5, 0, 100) == 0);
	CHECK(step(&p, TK, 0, 0, 300, 100) == 0);
	CHECK(step(&p, TK, 0, 0, 399, 100) == 0);
	CHECK(step(&p, TK, 0, 0, 400, 100) == 149);

	/* a beacon without the element cancels; the watchdog then does nothing */
	memset(&p, 0, sizeof(p));
	CHECK(step(&p, EL, 36, 1, 0, 100) == 0);
	CHECK(step(&p, NO, 0, 0, 102, 100) == 0);
	CHECK(!p.active);
	CHECK(step(&p, TK, 0, 0, 5000, 100) == 0);

	/* an element naming channel 0 announces nothing: it cancels too */
	memset(&p, 0, sizeof(p));
	CHECK(step(&p, EL, 36, 1, 0, 100) == 0);
	CHECK(step(&p, EL, 0, 1, 50, 100) == 0);
	CHECK(!p.active);
	CHECK(step(&p, TK, 0, 0, 5000, 100) == 0);

	/* two frames inside one interval, or the floor: the second does not act */
	memset(&p, 0, sizeof(p));
	CHECK(step(&p, EL, 36, 0, 0, 100) == 0);
	CHECK(step(&p, EL, 36, 0, 1, 100) == 0);
	CHECK(step(&p, EL, 36, 0, BI100, 100) == 0);
	CHECK(step(&p, EL, 36, 0, FL100 - 1, 100) == 0);
	CHECK(step(&p, EL, 36, 0, FL100, 100) == 36);

	/*
	 * A coarse clock (HZ 100) reads 110 ms between two frames sent 100.1 ms
	 * apart, inside one 102.4 ms interval with no real beacon between them:
	 * the second does not act
	 */
	memset(&p, 0, sizeof(p));
	CHECK(step(&p, EL, 36, 0, 0, 100) == 0);
	CHECK(step(&p, EL, 36, 0, 110, 100) == 0);
	CHECK(step(&p, EL, 36, 0, 112, 100) == 0);

	/*
	 * A stranger's pair one tick short of the interval: two frames 102.3 ms
	 * apart (no real beacon between them) read one 10 ms tick long, 112 ms:
	 * the second does not act
	 */
	memset(&p, 0, sizeof(p));
	CHECK(step(&p, EL, 36, 0, 0, 100) == 0);
	CHECK(step(&p, EL, 36, 0, 112, 100) == 0);
	CHECK(p.active);

	/*
	 * An honest count-3 announcement read one tick early: first sight read a
	 * tick late, the count-2 beacon on time, the count-1 beacon (204.8 ms
	 * after first sight) read as 195 ms: it acts at that count-1 beacon
	 */
	memset(&p, 0, sizeof(p));
	CHECK(step(&p, EL, 36, 3, 10, 100) == 0);
	CHECK(step(&p, EL, 36, 2, 112, 100) == 0);
	CHECK(step(&p, EL, 36, 1, 205, 100) == 36);
	CHECK(!p.active);

	/*
	 * An honest count-2 announcement: its count-1 beacon, 102.4 ms after
	 * first sight and read a tick long (110 ms), is under the floor and does
	 * not act; a count-0 beacon acts
	 */
	memset(&p, 0, sizeof(p));
	CHECK(step(&p, EL, 36, 2, 0, 100) == 0);
	CHECK(step(&p, EL, 36, 1, 110, 100) == 0);
	CHECK(p.active);
	CHECK(step(&p, EL, 36, 0, 205, 100) == 36);
	CHECK(!p.active);
	/* without a count-0 beacon: the watchdog acts once past the floor, inside floor + one watchdog period */
	memset(&p, 0, sizeof(p));
	CHECK(step(&p, EL, 36, 2, 0, 100) == 0);
	CHECK(step(&p, EL, 36, 1, 110, 100) == 0);
	CHECK(step(&p, TK, 0, 0, FL100 - 1, 100) == 0);
	CHECK(step(&p, TK, 0, 0, FL100, 100) == 36);
	CHECK(!p.active);
	/* the watchdog's own period: a tick 2 s after the floor still finds it pending if none came before */
	memset(&p, 0, sizeof(p));
	CHECK(step(&p, EL, 36, 2, 0, 100) == 0);
	CHECK(step(&p, EL, 36, 1, 110, 100) == 0);
	CHECK(step(&p, TK, 0, 0, FL100 + 2000, 100) == 36);

	/* count 0 and the AP gone: the watchdog acts after the floor, not before */
	memset(&p, 0, sizeof(p));
	CHECK(step(&p, EL, 52, 0, 7, 100) == 0);
	CHECK(step(&p, TK, 0, 0, 7 + FL100 - 1, 100) == 0);
	CHECK(step(&p, TK, 0, 0, 7 + FL100, 100) == 52);
	CHECK(step(&p, TK, 0, 0, 7 + 4000, 100) == 0);

	/* another target cancels the first and is a first sight of its own */
	memset(&p, 0, sizeof(p));
	CHECK(step(&p, EL, 36, 0, 0, 100) == 0);
	CHECK(step(&p, EL, 40, 0, 102, 100) == 0);
	CHECK(p.ch == 40 && p.first_ms == 102);
	CHECK(step(&p, TK, 0, 0, 150, 100) == 0);
	CHECK(step(&p, TK, 0, 0, 102 + FL100 - 1, 100) == 0);
	CHECK(step(&p, TK, 0, 0, 102 + FL100, 100) == 40);

	/* the same target again takes the earlier time, never a later one */
	memset(&p, 0, sizeof(p));
	CHECK(step(&p, EL, 36, 10, 0, 100) == 0);
	CHECK(step(&p, EL, 36, 1, FL100, 100) == 36);
	memset(&p, 0, sizeof(p));
	CHECK(step(&p, EL, 36, 1, 0, 100) == 0);
	CHECK(step(&p, EL, 36, 200, FL100, 100) == 36);

	/* the target may be the channel in use: it is a switch like any other */
	memset(&p, 0, sizeof(p));
	CHECK(step(&p, EL, 6, 0, 0, 100) == 0);
	CHECK(step(&p, TK, 0, 0, FL100, 100) == 6);

	/* no interval on the link: the floor is 100 TU, never 0 */
	memset(&p, 0, sizeof(p));
	CHECK(step(&p, EL, 36, 0, 0, 0) == 0);
	CHECK(step(&p, TK, 0, 0, 0, 0) == 0);
	CHECK(step(&p, TK, 0, 0, FL100 - 1, 0) == 0);
	CHECK(step(&p, TK, 0, 0, FL100, 0) == 36);

	/* the largest count and interval: no overflow, the time is far */
	memset(&p, 0, sizeof(p));
	CHECK(step(&p, EL, 36, 255, 0, 65535) == 0);
	CHECK(p.due_ms == (u32)((uint64_t)255 * 65535 * 128 / 125));
	CHECK(step(&p, TK, 0, 0, 70000, 65535) == 0);
	CHECK(step(&p, TK, 0, 0, p.due_ms - 67118, 65535) == 0);
	CHECK(step(&p, TK, 0, 0, p.due_ms - 67117, 65535) == 36);

	/* the clock wraps */
	memset(&p, 0, sizeof(p));
	t0 = 0xfffffff0u;
	CHECK(step(&p, EL, 36, 0, t0, 100) == 0);
	CHECK(step(&p, TK, 0, 0, t0 + FL100 - 1, 100) == 0);
	CHECK(step(&p, TK, 0, 0, t0 + FL100, 100) == 36);

	/* nothing pending: the watchdog and a beacon without the element do nothing */
	memset(&p, 0, sizeof(p));
	CHECK(step(&p, TK, 0, 0, 1000, 100) == 0);
	CHECK(step(&p, NO, 0, 0, 1000, 100) == 0);
	CHECK(!p.active);
}

/* an independent model, in 64-bit time that never wraps */
struct model {
	int active;
	u8 ch;
	uint64_t first, due;	/* absolute */
};

static uint64_t m_ms(uint64_t tu)
{
	return tu * 128 / 125;
}

static u8 model_step(struct model *m, enum rtw_csa_ev ev, u8 ch, u8 count, uint64_t now, u16 bi)
{
	uint64_t b = bi ? bi : 100, bims = m_ms(b);

	if (ev == EL && !ch)
		ev = NO;
	if (ev == NO) {
		m->active = 0;
		return 0;
	}
	if (ev == EL) {
		uint64_t due = now + m_ms((uint64_t)count * b);

		if (!m->active || m->ch != ch) {
			m->active = 1;
			m->ch = ch;
			m->first = now;
			m->due = m->first + m_ms((uint64_t)count * b);
			return 0;
		}
		if (due < m->due)
			m->due = due;
	}
	if (!m->active)
		return 0;
	if (now - m->first < (b * 128 + 124) / 125 + RTW_CSA_CLOCK_STEP_MS)
		return 0;
	if (m->due > now && m->due - now > bims + RTW_CSA_CLOCK_STEP_MS)
		return 0;
	m->active = 0;
	return m->ch;
}

static void random_histories(void)
{
	unsigned int seed;
	int h, i;

	for (seed = 1; seed <= 2000; seed++) {
		struct rtw_csa_pend p;
		struct model m;
		uint64_t now;
		u32 base;
		u16 bi;

		srand(seed);
		memset(&p, 0, sizeof(p));
		memset(&m, 0, sizeof(m));
		bi = (rand() % 4 == 0) ? 0 : (u16)(1 + rand() % 1000);
		base = (u32)rand() * 2654435761u;	/* any start, wraps included */
		now = 0;
		h = 50 + rand() % 150;
		for (i = 0; i < h; i++) {
			enum rtw_csa_ev ev = (enum rtw_csa_ev)(rand() % 3);
			u8 ch = (u8)((rand() % 4) ? 36 + 4 * (rand() % 2) : rand() % 3);
			u8 count = (u8)((rand() % 3) ? rand() % 6 : rand() % 256);
			u8 a, b;

			now += rand() % 300;
			a = rtw_csa_pend_step(&p, ev, ch, count, base + (u32)now, bi);
			b = model_step(&m, ev, ch, count, now, bi);
			CHECK(a == b);
			CHECK(!!p.active == !!m.active);
			if (a != b)
				return;
		}
	}
}

/*
 * The transmission hold of a mode-1 announcement: taken at first sight for a
 * target the plan has, and let go on every way out of the pending state.
 */
static struct rtw_csa_hold_op ev1(struct rtw_csa_pend *p, enum rtw_csa_ev ev, u8 ch, u8 count, u8 mode,
				  u8 plan_has, u32 now)
{
	return rtw_csa_pend_event(p, ev, ch, count, mode, plan_has, now, 100);
}

static int op_is(struct rtw_csa_hold_op op, u8 release, u8 take, u8 act, u8 act_owned)
{
	return op.release == release && op.take == take && op.act == act && op.act_owned == act_owned;
}

static void hold_cases(void)
{
	struct rtw_csa_pend p;
	int i;

	/* mode 1 on a channel the plan has: held from first sight */
	memset(&p, 0, sizeof(p));
	CHECK(op_is(ev1(&p, EL, 36, 5, 1, 1, 0), 0, 36, 0, 0));
	CHECK(p.held == 36);
	/* the same announcement again: nothing new */
	CHECK(op_is(ev1(&p, EL, 36, 4, 1, 1, 102), 0, 0, 0, 0));
	/* way out 1, cancel: a beacon of the network without the element lets it go */
	CHECK(op_is(ev1(&p, NO, 0, 0, 0, 0, 150), 36, 0, 0, 0));
	CHECK(!p.held && !p.active);
	/* nothing pending: a beacon without the element lets nothing go */
	CHECK(op_is(ev1(&p, NO, 0, 0, 0, 0, 160), 0, 0, 0, 0));

	/*
	 * An element arriving after the link ended is fed as a cancel with its
	 * channel, mode and plan still given (rtw_csa_pend_feed()): it lets the
	 * hold go and takes none
	 */
	memset(&p, 0, sizeof(p));
	CHECK(op_is(ev1(&p, EL, 149, 5, 1, 1, 0), 0, 149, 0, 0));
	CHECK(op_is(ev1(&p, NO, 149, 5, 1, 1, 50), 149, 0, 0, 0));
	CHECK(!p.held && !p.active && !p.quiet);
	CHECK(op_is(ev1(&p, NO, 149, 5, 1, 1, 5000), 0, 0, 0, 0));
	CHECK(!p.held && !p.active);

	/* way out 1b, cancel by another target: the old one goes, the new one is held */
	memset(&p, 0, sizeof(p));
	CHECK(op_is(ev1(&p, EL, 36, 5, 1, 1, 0), 0, 36, 0, 0));
	CHECK(op_is(ev1(&p, EL, 40, 5, 1, 1, 50), 36, 40, 0, 0));
	CHECK(p.held == 40);
	/* another target in mode 0: the hold goes and none is taken */
	CHECK(op_is(ev1(&p, EL, 44, 5, 0, 1, 60), 40, 0, 0, 0));
	CHECK(!p.held && p.active && p.ch == 44);
	/* an element naming no channel cancels, in any mode */
	CHECK(op_is(ev1(&p, EL, 48, 5, 1, 1, 70), 0, 48, 0, 0));
	CHECK(op_is(ev1(&p, EL, 0, 5, 1, 1, 80), 48, 0, 0, 0));
	CHECK(!p.held && !p.active);

	/* way out 2, confirm on a beacon: the hold goes with the switch */
	memset(&p, 0, sizeof(p));
	CHECK(op_is(ev1(&p, EL, 149, 2, 1, 1, 0), 0, 149, 0, 0));
	CHECK(op_is(ev1(&p, EL, 149, 1, 1, 1, FL100), 0, 0, 149, 149));
	CHECK(!p.held && !p.active);
	/* way out 2b, confirm on the watchdog (the AP left with count 1) */
	memset(&p, 0, sizeof(p));
	CHECK(op_is(ev1(&p, EL, 149, 1, 1, 1, 0), 0, 149, 0, 0));
	CHECK(op_is(ev1(&p, TK, 0, 0, 0, 0, 50), 0, 0, 0, 0));
	CHECK(p.held == 149);
	CHECK(op_is(ev1(&p, TK, 0, 0, 0, 0, 2000), 0, 0, 149, 149));
	CHECK(!p.held);
	/* way out 2c, the announced time on the watchdog with a long count */
	memset(&p, 0, sizeof(p));
	CHECK(op_is(ev1(&p, EL, 149, 255, 1, 1, 0), 0, 149, 0, 0));
	CHECK(op_is(ev1(&p, TK, 0, 0, 0, 0, 254u * BI100 - 1), 0, 0, 0, 0));
	CHECK(p.held == 149);
	CHECK(op_is(ev1(&p, TK, 0, 0, 0, 0, 255u * BI100), 0, 0, 149, 149));

	/* ways out 3-5, reset (a join, the link lost, the interface down) and a
	 * protected announcement acting instead: the hold is returned once
	 */
	memset(&p, 0, sizeof(p));
	CHECK(op_is(ev1(&p, EL, 52, 9, 1, 1, 0), 0, 52, 0, 0));
	CHECK(rtw_csa_pend_reset(&p) == 52);
	CHECK(!p.held && !p.active && !p.quiet);
	CHECK(rtw_csa_pend_reset(&p) == 0);
	/* reset with nothing held returns nothing */
	memset(&p, 0, sizeof(p));
	CHECK(op_is(ev1(&p, EL, 52, 9, 0, 1, 0), 0, 0, 0, 0));
	CHECK(rtw_csa_pend_reset(&p) == 0);
	CHECK(!p.active);

	/* mode 0: nothing is held, and the switch acts with no hold of its own */
	memset(&p, 0, sizeof(p));
	CHECK(op_is(ev1(&p, EL, 149, 2, 0, 1, 0), 0, 0, 0, 0));
	CHECK(op_is(ev1(&p, EL, 149, 1, 0, 1, FL100), 0, 0, 149, 0));
	/* mode 0 first, mode 1 later for the same target: held from the mode-1 frame */
	memset(&p, 0, sizeof(p));
	CHECK(op_is(ev1(&p, EL, 149, 9, 0, 1, 0), 0, 0, 0, 0));
	CHECK(op_is(ev1(&p, EL, 149, 8, 1, 1, 20), 0, 149, 0, 0));
	/* and a later mode-0 frame for it keeps the hold */
	CHECK(op_is(ev1(&p, EL, 149, 7, 0, 1, 40), 0, 0, 0, 0));
	CHECK(p.held == 149);

	/* a target the plan in force lacks: never held, in any mode */
	for (i = 0; i < 2; i++) {
		memset(&p, 0, sizeof(p));
		CHECK(op_is(ev1(&p, EL, 165, 2, 1, 0, 0), 0, 0, 0, 0));
		CHECK(!p.held);
		CHECK(op_is(ev1(&p, EL, 165, 1, 1, 0, FL100), 0, 0, 165, 0));
	}

	/* the hold could not be taken (another switch holds): never let go as ours */
	memset(&p, 0, sizeof(p));
	CHECK(op_is(ev1(&p, EL, 36, 5, 1, 1, 0), 0, 36, 0, 0));
	rtw_csa_pend_take_failed(&p, 36);
	CHECK(!p.held);
	CHECK(op_is(ev1(&p, NO, 0, 0, 0, 0, 50), 0, 0, 0, 0));
	/* a failure for another channel changes nothing */
	CHECK(op_is(ev1(&p, EL, 40, 5, 1, 1, 60), 0, 40, 0, 0));
	rtw_csa_pend_take_failed(&p, 36);
	CHECK(p.held == 40);
	CHECK(rtw_csa_pend_reset(&p) == 40);
}

/* an independent model of the hold, on top of the model of the pending switch */
struct hmodel {
	struct model m;
	int quiet;
	u8 held;
};

static void hold_histories(void)
{
	unsigned int seed;
	int i, h;

	for (seed = 1; seed <= 2000; seed++) {
		struct rtw_csa_pend p;
		struct hmodel hm;
		uint64_t now = 0;
		u32 base;
		u16 bi;

		srand(seed + 7919);
		memset(&p, 0, sizeof(p));
		memset(&hm, 0, sizeof(hm));
		bi = (rand() % 4 == 0) ? 0 : (u16)(1 + rand() % 1000);
		base = (u32)rand() * 2654435761u;
		h = 50 + rand() % 150;
		for (i = 0; i < h; i++) {
			enum rtw_csa_ev ev = (enum rtw_csa_ev)(rand() % 3);
			u8 ch = (u8)((rand() % 4) ? 36 + 4 * (rand() % 2) : rand() % 3);
			u8 count = (u8)((rand() % 3) ? rand() % 6 : rand() % 256);
			u8 mode = (u8)(rand() % 3);	/* 2: a reserved value, not silence */
			u8 plan = (u8)(rand() % 5 != 0);
			struct rtw_csa_hold_op op;
			u8 act, want, rel = 0, take = 0, owned = 0, had_active, had_ch;

			now += rand() % 300;
			if (rand() % 40 == 0) {
				/* a reset */
				CHECK(rtw_csa_pend_reset(&p) == hm.held);
				memset(&hm, 0, sizeof(hm));
				continue;
			}
			op = rtw_csa_pend_event(&p, ev, ch, count, mode, plan, base + (u32)now, bi);

			had_active = hm.m.active;
			had_ch = hm.m.ch;
			act = model_step(&hm.m, ev, ch, count, now, bi);
			if (!hm.m.active || (ev == EL && ch && (!had_active || had_ch != ch)))
				hm.quiet = 0;
			if (act)
				hm.quiet = 0;
			if (ev == EL && ch && hm.m.active && hm.m.ch == ch && mode == 1 && plan)
				hm.quiet = 1;
			want = (!act && hm.m.active && hm.quiet) ? hm.m.ch : 0;
			if (act && hm.held == act) {
				owned = act;
				hm.held = 0;
			} else if (hm.held && hm.held != want) {
				rel = hm.held;
				hm.held = 0;
			}
			if (want && want != hm.held) {
				take = want;
				hm.held = want;
			}

			CHECK(op.act == act && op.release == rel && op.take == take && op.act_owned == owned);
			if (op.take && rand() % 8 == 0) {
				rtw_csa_pend_take_failed(&p, op.take);
				hm.held = 0;
			}
			CHECK(p.held == hm.held);
			if (op.act != act || p.held != hm.held)
				return;
		}
	}
}

/* beacons on the link's primary with the secondary on the other side (rtw_bcn_chbw_step()) */
static void chbw_cases(void)
{
	struct rtw_bcn_chbw_pend p;
	const u32 base = 0xffffffc0u;	/* the clock wraps inside the cases below */
	unsigned long i;

	/* one such beacon, then the real AP's on the link's setting: the link holds */
	memset(&p, 0, sizeof(p));
	CHECK(rtw_bcn_chbw_step(&p, 1, base, 100) == 0);
	CHECK(rtw_bcn_chbw_step(&p, 0, base + BI100, 100) == 0);
	CHECK(!p.active);
	/* a new run starts over: one full interval from its own first sight */
	CHECK(rtw_bcn_chbw_step(&p, 1, base + 2 * BI100, 100) == 0);
	CHECK(rtw_bcn_chbw_step(&p, 1, base + 2 * BI100 + FL100 - 1, 100) == 0);
	CHECK(rtw_bcn_chbw_step(&p, 1, base + 2 * BI100 + FL100, 100) == 1);

	/* two forged beacons inside one interval end nothing, nor one interval apart; the real one cancels */
	memset(&p, 0, sizeof(p));
	CHECK(rtw_bcn_chbw_step(&p, 1, base, 100) == 0);
	CHECK(rtw_bcn_chbw_step(&p, 1, base + BI100 / 2, 100) == 0);
	CHECK(rtw_bcn_chbw_step(&p, 0, base + BI100 - 1, 100) == 0);
	CHECK(rtw_bcn_chbw_step(&p, 1, base + BI100 + 1, 100) == 0);

	/* the same coarse-clock pair of forged beacons ends nothing */
	memset(&p, 0, sizeof(p));
	CHECK(rtw_bcn_chbw_step(&p, 1, 0, 100) == 0);
	CHECK(rtw_bcn_chbw_step(&p, 1, 110, 100) == 0);
	CHECK(rtw_bcn_chbw_step(&p, 1, 112, 100) == 0);

	/* an AP that moved its secondary: its first beacon past the floor ends the link, once */
	memset(&p, 0, sizeof(p));
	CHECK(rtw_bcn_chbw_step(&p, 1, base, 100) == 0);
	CHECK(rtw_bcn_chbw_step(&p, 1, base + BI100, 100) == 0);
	CHECK(rtw_bcn_chbw_step(&p, 1, base + FL100 - 1, 100) == 0);
	CHECK(rtw_bcn_chbw_step(&p, 1, base + FL100, 100) == 1);
	CHECK(!p.active);
	CHECK(rtw_bcn_chbw_step(&p, 1, base + FL100 + 1, 100) == 0);

	/* the link's own interval counts; none known: 100 TU */
	memset(&p, 0, sizeof(p));
	CHECK(rtw_bcn_chbw_step(&p, 1, 0, 1000) == 0);
	CHECK(rtw_bcn_chbw_step(&p, 1, 1024 + RTW_CSA_CLOCK_STEP_MS - 1, 1000) == 0);
	CHECK(rtw_bcn_chbw_step(&p, 1, 1024 + RTW_CSA_CLOCK_STEP_MS, 1000) == 1);
	memset(&p, 0, sizeof(p));
	CHECK(rtw_bcn_chbw_step(&p, 1, 0, 0) == 0);
	CHECK(rtw_bcn_chbw_step(&p, 1, FL100 - 1, 0) == 0);
	CHECK(rtw_bcn_chbw_step(&p, 1, FL100, 0) == 1);

	/* random histories: it ends the link exactly at the first beacon of a run of such beacons as long as the floor */
	srand(7);
	for (i = 0; i < 20000; i++) {
		u32 now = base + (u32)(rand() % 64);
		u32 run_first = 0;
		int in_run = 0, n;
		u16 bi = (rand() % 4) ? 100 : (u16)(rand() % 300);
		u32 bi_ms = rtw_csa_floor_ms(bi);

		memset(&p, 0, sizeof(p));
		for (n = 0; n < 40; n++) {
			u8 changed = (rand() % 5) != 0;
			u8 want = 0;

			now += (u32)(rand() % (int)(bi_ms + 2)) + 1;
			if (!changed)
				in_run = 0;
			else if (!in_run) {
				in_run = 1;
				run_first = now;
			} else if (now - run_first >= bi_ms) {
				want = 1;
				in_run = 0;
			}
			CHECK(rtw_bcn_chbw_step(&p, changed, now, bi) == want);
		}
	}
}

int main(void)
{
	fixed_cases();
	random_histories();
	hold_cases();
	hold_histories();
	chbw_cases();
	printf("bcn-confirm-test: %lu checks, %lu failures\n", t_checks, t_failures);
	return t_failures ? 1 : 0;
}
