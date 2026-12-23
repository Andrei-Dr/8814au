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

	/* the watchdog alone, when the count-1 beacon is lost: acts once the time is one interval away */
	memset(&p, 0, sizeof(p));
	CHECK(step(&p, EL, 149, 5, 0, 100) == 0);
	CHECK(step(&p, TK, 0, 0, 300, 100) == 0);
	CHECK(step(&p, TK, 0, 0, 409, 100) == 0);
	CHECK(step(&p, TK, 0, 0, 410, 100) == 149);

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

	/* two frames inside one interval: the second does not act */
	memset(&p, 0, sizeof(p));
	CHECK(step(&p, EL, 36, 0, 0, 100) == 0);
	CHECK(step(&p, EL, 36, 0, 1, 100) == 0);
	CHECK(step(&p, EL, 36, 0, BI100 - 1, 100) == 0);
	CHECK(step(&p, EL, 36, 0, BI100, 100) == 36);

	/* count 0 and the AP gone: the watchdog acts after one full interval, not before */
	memset(&p, 0, sizeof(p));
	CHECK(step(&p, EL, 52, 0, 7, 100) == 0);
	CHECK(step(&p, TK, 0, 0, 7 + BI100 - 1, 100) == 0);
	CHECK(step(&p, TK, 0, 0, 7 + BI100, 100) == 52);
	CHECK(step(&p, TK, 0, 0, 7 + 4000, 100) == 0);

	/* another target cancels the first and is a first sight of its own */
	memset(&p, 0, sizeof(p));
	CHECK(step(&p, EL, 36, 0, 0, 100) == 0);
	CHECK(step(&p, EL, 40, 0, 102, 100) == 0);
	CHECK(p.ch == 40 && p.first_ms == 102);
	CHECK(step(&p, TK, 0, 0, 150, 100) == 0);
	CHECK(step(&p, TK, 0, 0, 204, 100) == 40);

	/* the same target again takes the earlier time, never a later one */
	memset(&p, 0, sizeof(p));
	CHECK(step(&p, EL, 36, 10, 0, 100) == 0);
	CHECK(step(&p, EL, 36, 1, 102, 100) == 36);
	memset(&p, 0, sizeof(p));
	CHECK(step(&p, EL, 36, 1, 0, 100) == 0);
	CHECK(step(&p, EL, 36, 200, 102, 100) == 36);

	/* the target may be the channel in use: it is a switch like any other */
	memset(&p, 0, sizeof(p));
	CHECK(step(&p, EL, 6, 0, 0, 100) == 0);
	CHECK(step(&p, TK, 0, 0, BI100, 100) == 6);

	/* no interval on the link: the floor is 100 TU, never 0 */
	memset(&p, 0, sizeof(p));
	CHECK(step(&p, EL, 36, 0, 0, 0) == 0);
	CHECK(step(&p, TK, 0, 0, 0, 0) == 0);
	CHECK(step(&p, TK, 0, 0, BI100 - 1, 0) == 0);
	CHECK(step(&p, TK, 0, 0, BI100, 0) == 36);

	/* the largest count and interval: no overflow, the time is far */
	memset(&p, 0, sizeof(p));
	CHECK(step(&p, EL, 36, 255, 0, 65535) == 0);
	CHECK(p.due_ms == (u32)((uint64_t)255 * 65535 * 128 / 125));
	CHECK(step(&p, TK, 0, 0, 70000, 65535) == 0);
	CHECK(step(&p, TK, 0, 0, p.due_ms - 67108, 65535) == 0);
	CHECK(step(&p, TK, 0, 0, p.due_ms - 67107, 65535) == 36);

	/* the clock wraps */
	memset(&p, 0, sizeof(p));
	t0 = 0xfffffff0u;
	CHECK(step(&p, EL, 36, 0, t0, 100) == 0);
	CHECK(step(&p, TK, 0, 0, t0 + BI100 - 1, 100) == 0);
	CHECK(step(&p, TK, 0, 0, t0 + BI100, 100) == 36);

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
	if (now - m->first < bims)
		return 0;
	if (m->due > now && m->due - now > bims)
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

int main(void)
{
	fixed_cases();
	random_histories();
	printf("bcn-confirm-test: %lu checks, %lu failures\n", t_checks, t_failures);
	return t_failures ? 1 : 0;
}
