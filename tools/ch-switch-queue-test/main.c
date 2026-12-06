// SPDX-License-Identifier: GPL-2.0
/*
 * Channel switch event queue tests: usage ch_switch_queue_test [iterations [seed]]
 * Runs the fixed cases, then that many random puts, takes, stops and starts
 * against a model of the queue.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;

#include "rtw_ch_switch_queue.h"

static unsigned long t_checks, t_failures;

#define CHECK(cond) \
	do { \
		t_checks++; \
		if (!(cond)) { \
			t_failures++; \
			fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond); \
		} \
	} while (0)

static u64 rnd_state;

static u32 rnd(void)
{
	rnd_state = rnd_state * 6364136223846793005ULL + 1442695040888963407ULL;
	return (u32)(rnd_state >> 33);
}

static struct rtw_ch_sw_ev ev_of(u8 ch, bool started)
{
	struct rtw_ch_sw_ev ev;

	memset(&ev, 0, sizeof(ev));
	ev.ch = ch;
	ev.bw = ch % 3;
	ev.offset = ch % 2 + 1;
	ev.ht = 1;
	ev.started = started;
	return ev;
}

static bool ev_eq(const struct rtw_ch_sw_ev *a, const struct rtw_ch_sw_ev *b)
{
	return a->ch == b->ch && a->bw == b->bw && a->offset == b->offset
		&& a->ht == b->ht && a->started == b->started;
}

static void test_fixed(void)
{
	struct rtw_ch_sw_queue q;
	struct rtw_ch_sw_ev ev, out;
	bool dropped;
	int i;

	/* a new queue takes nothing until it is started */
	memset(&q, 0x5a, sizeof(q));
	rtw_ch_sw_queue_init(&q);
	ev = ev_of(36, true);
	dropped = true;
	CHECK(!rtw_ch_sw_queue_put(&q, &ev, &dropped));
	CHECK(!dropped);
	CHECK(!rtw_ch_sw_queue_take(&q, &out));

	/* events come out in the order they went in, started and done kept apart */
	rtw_ch_sw_queue_start(&q);
	ev = ev_of(36, true);
	CHECK(rtw_ch_sw_queue_put(&q, &ev, &dropped));
	CHECK(!dropped);
	ev = ev_of(36, false);
	CHECK(rtw_ch_sw_queue_put(&q, &ev, &dropped));
	ev = ev_of(149, true);
	CHECK(rtw_ch_sw_queue_put(&q, &ev, &dropped));
	ev = ev_of(36, true);
	CHECK(rtw_ch_sw_queue_take(&q, &out) && ev_eq(&out, &ev));
	ev = ev_of(36, false);
	CHECK(rtw_ch_sw_queue_take(&q, &out) && ev_eq(&out, &ev));
	ev = ev_of(149, true);
	CHECK(rtw_ch_sw_queue_take(&q, &out) && ev_eq(&out, &ev));
	CHECK(!rtw_ch_sw_queue_take(&q, &out));

	/* a full queue drops its oldest event and keeps the newest, in order */
	for (i = 0; i < RTW_CH_SW_EV_NUM; i++) {
		ev = ev_of(1 + i, false);
		CHECK(rtw_ch_sw_queue_put(&q, &ev, &dropped));
		CHECK(!dropped);
	}
	ev = ev_of(100, true);
	CHECK(rtw_ch_sw_queue_put(&q, &ev, &dropped));
	CHECK(dropped);
	for (i = 1; i < RTW_CH_SW_EV_NUM; i++) {
		ev = ev_of(1 + i, false);
		CHECK(rtw_ch_sw_queue_take(&q, &out) && ev_eq(&out, &ev));
	}
	ev = ev_of(100, true);
	CHECK(rtw_ch_sw_queue_take(&q, &out) && ev_eq(&out, &ev));
	CHECK(!rtw_ch_sw_queue_take(&q, &out));

	/* stopping empties the queue and refuses every later event */
	ev = ev_of(52, true);
	CHECK(rtw_ch_sw_queue_put(&q, &ev, &dropped));
	rtw_ch_sw_queue_stop(&q);
	CHECK(!rtw_ch_sw_queue_take(&q, &out));
	CHECK(!rtw_ch_sw_queue_put(&q, &ev, &dropped));
	CHECK(!dropped);
	CHECK(!rtw_ch_sw_queue_take(&q, &out));
	rtw_ch_sw_queue_stop(&q);
	CHECK(!rtw_ch_sw_queue_take(&q, &out));

	/* starting again takes events again, from an empty queue */
	rtw_ch_sw_queue_start(&q);
	CHECK(!rtw_ch_sw_queue_take(&q, &out));
	CHECK(rtw_ch_sw_queue_put(&q, &ev, &dropped));
	/* a second start keeps what is queued */
	rtw_ch_sw_queue_start(&q);
	CHECK(rtw_ch_sw_queue_take(&q, &out) && ev_eq(&out, &ev));
	CHECK(!rtw_ch_sw_queue_take(&q, &out));
}

/* the model: an unbounded list of which only the newest RTW_CH_SW_EV_NUM survive */
#define MODEL_MAX 4096

static void test_random(unsigned long iters)
{
	static struct rtw_ch_sw_ev model[MODEL_MAX];
	struct rtw_ch_sw_queue q;
	struct rtw_ch_sw_ev ev, out;
	unsigned long it;
	int first = 0, last = 0; /* model[first..last) */
	bool open = false, dropped, ok;

	rtw_ch_sw_queue_init(&q);
	for (it = 0; it < iters; it++) {
		u32 op = rnd() % 16;

		if (last == MODEL_MAX) {
			memmove(model, model + first, (last - first) * sizeof(model[0]));
			last -= first;
			first = 0;
		}

		if (op < 8) {
			ev = ev_of(rnd() % 200, rnd() & 1);
			ok = rtw_ch_sw_queue_put(&q, &ev, &dropped);
			CHECK(ok == open);
			if (!open) {
				CHECK(!dropped);
				continue;
			}
			model[last++] = ev;
			CHECK(dropped == (last - first > RTW_CH_SW_EV_NUM));
			if (last - first > RTW_CH_SW_EV_NUM)
				first++;
		} else if (op < 14) {
			ok = rtw_ch_sw_queue_take(&q, &out);
			CHECK(ok == (last > first));
			if (ok && last > first)
				CHECK(ev_eq(&out, &model[first++]));
		} else if (op == 14) {
			rtw_ch_sw_queue_stop(&q);
			open = false;
			first = last = 0;
		} else {
			rtw_ch_sw_queue_start(&q);
			if (!open)
				first = last = 0;
			open = true;
		}
	}
}

int main(int argc, char **argv)
{
	unsigned long iters = argc > 1 ? strtoul(argv[1], NULL, 0) : 200000;

	rnd_state = argc > 2 ? strtoull(argv[2], NULL, 0) : 0;

	test_fixed();
	test_random(iters);

	printf("%lu checks, %lu failures (%lu random operations)\n", t_checks, t_failures, iters);
	return t_failures ? 1 : 0;
}
