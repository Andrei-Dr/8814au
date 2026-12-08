// SPDX-License-Identifier: GPL-2.0
/*
 * Station link liveness tests: usage sta_liveness_test [iterations [seed]]
 * Runs the fixed cases, then that many random rounds of the TIM lookup
 * against a full 2008-bit bitmap.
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

#include "rtw_sta_liveness.h"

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

/* TIM body: DTIM count, DTIM period, bitmap control, partial virtual bitmap */
static void test_tim_fixed(void)
{
	const u8 aid1[] = { 0, 1, 0x00, 0x02 };
	const u8 none[] = { 0, 1, 0x00, 0x00 };
	const u8 group_only[] = { 0, 1, 0x01, 0x00 };
	/* bitmap offset 1: the bitmap starts at octet 2, AIDs 16..31 */
	const u8 offs[] = { 1, 3, 0x02, 0x01, 0x80 };
	/* the group bit of the control octet is not part of the offset */
	const u8 offs_group[] = { 1, 3, 0x03, 0x01, 0x80 };
	/* bit 0 of the bitmap itself: no station has AID 0 */
	const u8 bit0[] = { 0, 1, 0x00, 0x01 };
	/* the longest body an element can have, every bit set */
	u8 all[255];

	CHECK(rtw_tim_aid_is_set(aid1, sizeof(aid1), 1));
	CHECK(!rtw_tim_aid_is_set(aid1, sizeof(aid1), 2));
	CHECK(!rtw_tim_aid_is_set(aid1, sizeof(aid1), 9));
	CHECK(!rtw_tim_aid_is_set(none, sizeof(none), 1));
	/* AID 0 is the group traffic indication, never a station */
	CHECK(!rtw_tim_aid_is_set(group_only, sizeof(group_only), 0));
	CHECK(!rtw_tim_aid_is_set(aid1, sizeof(aid1), 0));

	CHECK(rtw_tim_aid_is_set(offs, sizeof(offs), 16));
	CHECK(rtw_tim_aid_is_set(offs, sizeof(offs), 31));
	CHECK(!rtw_tim_aid_is_set(offs, sizeof(offs), 17));
	/* below and above the octets that are present */
	CHECK(!rtw_tim_aid_is_set(offs, sizeof(offs), 1));
	CHECK(!rtw_tim_aid_is_set(offs, sizeof(offs), 15));
	CHECK(!rtw_tim_aid_is_set(offs, sizeof(offs), 32));
	CHECK(rtw_tim_aid_is_set(offs_group, sizeof(offs_group), 16));
	CHECK(rtw_tim_aid_is_set(offs_group, sizeof(offs_group), 31));

	/* too short to hold a bitmap octet, or no element at all */
	CHECK(!rtw_tim_aid_is_set(aid1, 3, 1));
	CHECK(!rtw_tim_aid_is_set(aid1, 0, 1));
	CHECK(!rtw_tim_aid_is_set(NULL, 0, 1));
	CHECK(!rtw_tim_aid_is_set(bit0, sizeof(bit0), 0));
	/* not an AID, even when the element has an octet for it */
	memset(all, 0xff, sizeof(all));
	all[2] = 0;
	CHECK(rtw_tim_aid_is_set(all, sizeof(all), 1));
	CHECK(rtw_tim_aid_is_set(all, sizeof(all), 2007));
	CHECK(!rtw_tim_aid_is_set(all, sizeof(all), 2008));
	CHECK(!rtw_tim_aid_is_set(all, sizeof(all), 2015));
	CHECK(!rtw_tim_aid_is_set(aid1, sizeof(aid1), 0xffff));
}

/* encode a full bitmap the way an AP does and look every AID up */
static void test_tim_random(unsigned long iters)
{
	u8 full[251], tim[3 + 251];
	unsigned long it;

	for (it = 0; it < iters; it++) {
		int n1 = 0, n2 = 0, i, nbits = rnd() % 6;
		u32 len;
		u16 aid;

		memset(full, 0, sizeof(full));
		for (i = 0; i < nbits; i++) {
			aid = 1 + rnd() % 2007;
			full[aid / 8] |= 1 << (aid % 8);
		}
		for (i = 250; i > 0 && !full[i]; i--)
			;
		n2 = i;
		for (i = 0; i < n2 && !full[i]; i++)
			;
		n1 = i & ~1;
		tim[0] = rnd() % 3;
		tim[1] = 3;
		tim[2] = n1 | (rnd() & 1);
		memcpy(tim + 3, full + n1, n2 - n1 + 1);
		len = 3 + n2 - n1 + 1;

		/* one AID that is set (if any), a few random ones, both edges */
		for (i = 0; i < 12; i++) {
			/* n1 and n2 are octet indexes, 0 to 250: the cast changes no value */
			aid = i < 10 ? 1 + rnd() % 2007 : (u32)(i == 10 ? n1 * 8 + (n1 == 0) : n2 * 8 + 7);
			if (aid > 2007)
				aid = 2007;
			CHECK(rtw_tim_aid_is_set(tim, len, aid) == !!(full[aid / 8] & (1 << (aid % 8))));
		}
	}
}

/*
 * A station that is awake and finds its AID in the TIM answers every such
 * beacon for the first 16 of a run (a null frame that arrived clears the bit
 * before the next beacon), then every 16th.
 */
/* beacons at the usual interval (102.4 TU), on a millisecond clock */
#define TW_BEACON_MS 102
#define TW_GAP RTW_TIM_ANSWER_GAP_MS
static unsigned long tw_now;

static void tw_reset(struct rtw_tim_watch *w)
{
	memset(w, 0, sizeof(*w));
}

static bool tw_beacon(struct rtw_tim_watch *w, bool held, bool awake)
{
	tw_now += TW_BEACON_MS;
	return rtw_tim_watch_beacon(w, held, awake, tw_now, TW_GAP);
}

static void test_tim_watch(void)
{
	struct rtw_tim_watch w;
	int i, fired = 0;

	tw_reset(&w);
	/* nothing held for us: nothing to answer */
	for (i = 0; i < 40; i++)
		CHECK(!tw_beacon(&w, false, true));

	for (i = 1; i <= 64; i++) {
		bool f = tw_beacon(&w, true, true);

		CHECK(f == (i <= 16 || i % 16 == 0));
		fired += f;
	}
	CHECK(fired == 19);

	/* the AP let go: the next time it holds frames the answers start over */
	CHECK(!tw_beacon(&w, false, true));
	for (i = 1; i <= 17; i++)
		CHECK(tw_beacon(&w, true, true) == (i <= 16));

	/* we announced power save ourselves (a scan): the AP is right to hold */
	tw_reset(&w);
	for (i = 0; i < 40; i++)
		CHECK(!tw_beacon(&w, true, false));
	/* back on the channel and awake, still held: answer at once */
	CHECK(tw_beacon(&w, true, true));

	/* it never stops answering, and the run counter cannot overflow */
	tw_reset(&w);
	fired = 0;
	for (i = 1; i <= 16 * 1000; i++)
		fired += tw_beacon(&w, true, true);
	CHECK(fired == 15 + 1000);
}

/*
 * Beacons do not set the pace of the answers: a TIM that alternates between
 * set and clear, or beacons forged at any rate, get at most one answer per
 * RTW_TIM_ANSWER_GAP_MS. At the usual interval the floor changes nothing.
 */
static void test_tim_floor(void)
{
	struct rtw_tim_watch w;
	unsigned long now;
	int i, fired;

	/*
	 * jiffies at HZ=100, beacons 102.4 ms apart, each handled 0 to 15 ms
	 * late: the floor never costs an answer (16 per run of held beacons)
	 */
	tw_reset(&w);
	fired = 0;
	for (i = 0; i < 20 * 500; i++) {
		unsigned long ms = (unsigned long)i * 1024 / 10 + rnd() % 16;

		fired += rtw_tim_watch_beacon(&w, i % 20 != 0, true, ms / 10, TW_GAP / 10);
	}
	CHECK(fired == 16 * 500);

	/* alternating at the usual interval: one answer per two beacons, as before */
	tw_reset(&w);
	fired = 0;
	for (i = 0; i < 1000; i++)
		fired += tw_beacon(&w, i % 2 == 0, true);
	CHECK(fired == 500);

	/* alternating, forged every 5 ms: one answer per gap, the first at once */
	tw_reset(&w);
	fired = 0;
	now = 7;
	for (i = 0; i < 2000; i++, now += 5)
		fired += rtw_tim_watch_beacon(&w, i % 2 == 0, true, now, TW_GAP);
	CHECK(fired == 2000 * 5 / TW_GAP);

	/*
	 * always set, forged every 5 ms: at most one answer per gap, and the
	 * station keeps answering, at least every 16th beacon as documented
	 * (16 beacons are farther apart than the gap here). A beacon held back
	 * by the gap does not move the time of the last answer, or the second
	 * answer would never come. Bounds, not a count: how the run counter
	 * gets to every 16th beacon is its own business.
	 */
	tw_reset(&w);
	fired = 0;
	now = 0;
	{
		unsigned long prev = 0;
		bool any = false;

		for (i = 0; i < 20000; i++, now += 5) {
			if (rtw_tim_watch_beacon(&w, true, true, now, TW_GAP)) {
				CHECK(!any || now - prev >= TW_GAP);
				prev = now;
				any = true;
				fired++;
			}
		}
	}
	CHECK(TW_GAP / 5 < 16 && 16 * 5 >= TW_GAP);
	CHECK(fired <= 20000 * 5 / TW_GAP + 1);
	CHECK(fired >= 20000 / 16 - 1);

	/* two answers never closer than the gap, wherever the run stands */
	tw_reset(&w);
	now = 0;
	{
		unsigned long prev = 0;
		bool any = false;

		for (i = 0; i < 20000; i++) {
			now += 1 + (unsigned long)(rnd() % 150);
			if (rtw_tim_watch_beacon(&w, rnd() % 4 != 0, rnd() % 8 != 0, now, TW_GAP)) {
				CHECK(!any || now - prev >= TW_GAP);
				prev = now;
				any = true;
			}
		}
		CHECK(any);
	}

	/* the clock wraps: the gap is measured across the wrap */
	tw_reset(&w);
	now = (unsigned long)-50;
	CHECK(rtw_tim_watch_beacon(&w, true, true, now, TW_GAP));
	CHECK(!rtw_tim_watch_beacon(&w, true, true, now + TW_GAP - 10, TW_GAP));
	CHECK(rtw_tim_watch_beacon(&w, true, true, now + TW_GAP, TW_GAP));

	/* an answer long ago (or a clock that went once around) never holds one back for long */
	tw_reset(&w);
	CHECK(rtw_tim_watch_beacon(&w, true, true, 1000, TW_GAP));
	CHECK(!rtw_tim_watch_beacon(&w, false, true, 1000 + 102, TW_GAP));
	CHECK(rtw_tim_watch_beacon(&w, true, true, 1000 + (unsigned long)-2000, TW_GAP));
}

/* run @n watchdog periods with the same traffic; a bit per period that asked for a null frame */
static u32 ka_run_as(struct rtw_ka_state *k, int n, u32 tx, u32 rx_uc, u8 limit, bool awake,
		     enum rtw_ka_action want)
{
	u32 mask = 0;
	int i;

	for (i = 0; i < n; i++) {
		enum rtw_ka_action a = rtw_ka_period(k, tx, rx_uc, limit, awake);

		if (a != RTW_KA_NONE) {
			CHECK(a == want);
			mask |= 1u << i;
		}
	}
	return mask;
}

static u32 ka_run(struct rtw_ka_state *k, int n, u32 tx, u32 rx_uc, u8 limit,
		  enum rtw_ka_action want)
{
	return ka_run_as(k, n, tx, rx_uc, limit, true, want);
}

static void test_keepalive(void)
{
	struct rtw_ka_state k;

	/* an idle link: one null after limit + 1 periods without a transmitted frame, as before */
	memset(&k, 0, sizeof(k));
	CHECK(ka_run(&k, 24, 0, 0, 7, RTW_KA_PERIODIC) == (1u << 7 | 1u << 15 | 1u << 23));
	memset(&k, 0, sizeof(k));
	CHECK(ka_run(&k, 12, 0, 0, 3, RTW_KA_PERIODIC) == (1u << 3 | 1u << 7 | 1u << 11));

	/* a period with a transmitted frame starts the count again */
	memset(&k, 0, sizeof(k));
	CHECK(ka_run(&k, 7, 0, 0, 7, RTW_KA_PERIODIC) == 0);
	CHECK(ka_run(&k, 1, 1, 0, 7, RTW_KA_PERIODIC) == 0);
	CHECK(ka_run(&k, 8, 0, 0, 7, RTW_KA_PERIODIC) == 1u << 7);

	/* a link that transmits never needs one */
	memset(&k, 0, sizeof(k));
	CHECK(ka_run(&k, 30, 5, 0, 7, RTW_KA_PERIODIC) == 0);
	CHECK(ka_run(&k, 30, 200, 9000, 7, RTW_KA_PERIODIC) == 0);

	/*
	 * A download (frames both ways) that goes silent both ways: say so in
	 * the first silent period and the two after it, then fall back to the
	 * idle cadence, counted from the last of them.
	 */
	memset(&k, 0, sizeof(k));
	CHECK(ka_run(&k, 5, 200, 9000, 7, RTW_KA_NONE) == 0);
	CHECK(ka_run(&k, 3, 0, 0, 7, RTW_KA_FLOW_STOPPED) == 7);
	CHECK(ka_run(&k, 16, 0, 0, 7, RTW_KA_PERIODIC) == (1u << 7 | 1u << 15));

	/* the first null brought the flow back: nothing more is owed, the next stop counts anew */
	memset(&k, 0, sizeof(k));
	CHECK(ka_run(&k, 5, 200, 9000, 7, RTW_KA_NONE) == 0);
	CHECK(ka_run(&k, 1, 0, 0, 7, RTW_KA_FLOW_STOPPED) == 1);
	CHECK(ka_run(&k, 4, 200, 9000, 7, RTW_KA_NONE) == 0);
	CHECK(ka_run(&k, 3, 0, 0, 7, RTW_KA_FLOW_STOPPED) == 7);
	CHECK(ka_run(&k, 7, 0, 0, 7, RTW_KA_PERIODIC) == 0);

	/* a flow we only receive (no frame of ours at all): alive, idle cadence; then it stops */
	memset(&k, 0, sizeof(k));
	CHECK(ka_run(&k, 20, 0, 500, 7, RTW_KA_PERIODIC) == (1u << 7 | 1u << 15));
	CHECK(ka_run(&k, 4, 0, 0, 7, RTW_KA_FLOW_STOPPED) == 7);
	/* the idle cadence counts from the last null frame of the stop */
	CHECK(ka_run(&k, 8, 0, 0, 7, RTW_KA_PERIODIC) == 1u << 6);

	/* the AP answered the first null with a few frames: it is in step again */
	memset(&k, 0, sizeof(k));
	CHECK(ka_run(&k, 5, 200, 9000, 7, RTW_KA_NONE) == 0);
	CHECK(ka_run(&k, 1, 0, 0, 7, RTW_KA_FLOW_STOPPED) == 1);
	CHECK(ka_run(&k, 1, 0, 3, 7, RTW_KA_NONE) == 0);
	CHECK(ka_run(&k, 3, 0, 0, 7, RTW_KA_NONE) == 0);
	/* the same when we transmitted in between */
	memset(&k, 0, sizeof(k));
	CHECK(ka_run(&k, 5, 200, 9000, 7, RTW_KA_NONE) == 0);
	CHECK(ka_run(&k, 1, 0, 0, 7, RTW_KA_FLOW_STOPPED) == 1);
	CHECK(ka_run(&k, 1, 2, 0, 7, RTW_KA_NONE) == 0);
	CHECK(ka_run(&k, 3, 0, 0, 7, RTW_KA_NONE) == 0);

	/* the stop falls inside a period: its remainder is no flow, the silence after it still counts */
	memset(&k, 0, sizeof(k));
	CHECK(ka_run(&k, 5, 200, 9000, 7, RTW_KA_NONE) == 0);
	CHECK(ka_run(&k, 1, 2, RTW_KA_FLOW_MIN - 1, 7, RTW_KA_NONE) == 0);
	CHECK(ka_run(&k, 3, 0, 0, 7, RTW_KA_FLOW_STOPPED) == 7);

	/* a trickle is not a flow: when it ends there is nothing to wake */
	memset(&k, 0, sizeof(k));
	CHECK(ka_run(&k, 6, 2, RTW_KA_FLOW_MIN - 1, 7, RTW_KA_NONE) == 0);
	CHECK(ka_run(&k, 8, 0, 0, 7, RTW_KA_PERIODIC) == 1u << 7);
	/* nor is a flow that thinned out to a trickle two periods ago */
	memset(&k, 0, sizeof(k));
	CHECK(ka_run(&k, 5, 200, 9000, 7, RTW_KA_NONE) == 0);
	CHECK(ka_run(&k, 2, 2, 3, 7, RTW_KA_NONE) == 0);
	CHECK(ka_run(&k, 8, 0, 0, 7, RTW_KA_PERIODIC) == 1u << 7);
	/* exactly the minimum is a flow */
	memset(&k, 0, sizeof(k));
	CHECK(ka_run(&k, 1, 1, RTW_KA_FLOW_MIN, 7, RTW_KA_NONE) == 0);
	CHECK(ka_run(&k, 1, 0, 0, 7, RTW_KA_FLOW_STOPPED) == 1);

	/*
	 * Silence while we are not awake (power save announced to the AP) is
	 * not a stopped flow. If the flow is still missing once we are, it is.
	 */
	memset(&k, 0, sizeof(k));
	CHECK(ka_run(&k, 5, 200, 9000, 7, RTW_KA_NONE) == 0);
	CHECK(ka_run_as(&k, 3, 0, 0, 7, false, RTW_KA_NONE) == 0);
	CHECK(ka_run(&k, 3, 0, 0, 7, RTW_KA_FLOW_STOPPED) == 7);
	/* awake again, the flow resumes: nothing is owed */
	memset(&k, 0, sizeof(k));
	CHECK(ka_run(&k, 5, 200, 9000, 7, RTW_KA_NONE) == 0);
	CHECK(ka_run_as(&k, 3, 0, 0, 7, false, RTW_KA_NONE) == 0);
	CHECK(ka_run(&k, 4, 200, 9000, 7, RTW_KA_NONE) == 0);
	/* going away in the middle of the null frames owed to a stopped flow drops the rest */
	memset(&k, 0, sizeof(k));
	CHECK(ka_run(&k, 5, 200, 9000, 7, RTW_KA_NONE) == 0);
	CHECK(ka_run(&k, 1, 0, 0, 7, RTW_KA_FLOW_STOPPED) == 1);
	CHECK(ka_run_as(&k, 2, 0, 0, 7, false, RTW_KA_NONE) == 0);
	CHECK(ka_run(&k, 3, 0, 0, 7, RTW_KA_NONE) == 0);
	/* the idle cadence does not care whether we are away */
	memset(&k, 0, sizeof(k));
	CHECK(ka_run_as(&k, 16, 0, 0, 7, false, RTW_KA_PERIODIC) == (1u << 7 | 1u << 15));
	memset(&k, 0, sizeof(k));
	CHECK(ka_run_as(&k, 4, 0, 0, 7, false, RTW_KA_PERIODIC) == 0);
	CHECK(ka_run(&k, 4, 0, 0, 7, RTW_KA_PERIODIC) == 1u << 3);

	/* a keep-alive that could not be sent is due again in the next silent period */
	memset(&k, 0, sizeof(k));
	CHECK(ka_run(&k, 8, 0, 0, 7, RTW_KA_PERIODIC) == 1u << 7);
	rtw_ka_not_sent(&k, RTW_KA_PERIODIC);
	CHECK(ka_run(&k, 9, 0, 0, 7, RTW_KA_PERIODIC) == (1u << 0 | 1u << 8));
	memset(&k, 0, sizeof(k));
	CHECK(ka_run(&k, 5, 200, 9000, 7, RTW_KA_NONE) == 0);
	CHECK(ka_run(&k, 1, 0, 0, 7, RTW_KA_FLOW_STOPPED) == 1);
	rtw_ka_not_sent(&k, RTW_KA_FLOW_STOPPED);
	CHECK(ka_run(&k, 4, 0, 0, 7, RTW_KA_FLOW_STOPPED) == 7);
	/* unless we transmitted in between */
	memset(&k, 0, sizeof(k));
	CHECK(ka_run(&k, 8, 0, 0, 7, RTW_KA_PERIODIC) == 1u << 7);
	rtw_ka_not_sent(&k, RTW_KA_PERIODIC);
	CHECK(ka_run(&k, 1, 3, 0, 7, RTW_KA_NONE) == 0);
	CHECK(ka_run(&k, 8, 0, 0, 7, RTW_KA_PERIODIC) == 1u << 7);
	/* nothing was decided: nothing to redo */
	memset(&k, 0, sizeof(k));
	CHECK(ka_run(&k, 3, 0, 0, 7, RTW_KA_NONE) == 0);
	rtw_ka_not_sent(&k, RTW_KA_NONE);
	CHECK(ka_run(&k, 5, 0, 0, 7, RTW_KA_PERIODIC) == 1u << 4);

	/* the limit shrinks while the count is past it (P2P comes up): the next period sends */
	memset(&k, 0, sizeof(k));
	CHECK(ka_run(&k, 6, 0, 0, 7, RTW_KA_PERIODIC) == 0);
	CHECK(ka_run(&k, 5, 0, 0, 3, RTW_KA_PERIODIC) == (1u << 0 | 1u << 4));
}

/* the device as the off-channel code keeps it: away or not, and who began the absence */
struct offch {
	bool away, by_rfk;
};

static bool offch_leave(struct offch *o, bool rfk)
{
	bool left = rtw_offch_leave(o->away, rfk, &o->by_rfk);

	if (left)
		o->away = true;
	return left;
}

static bool offch_back(struct offch *o, bool rfk)
{
	bool back = rtw_offch_back(o->away, rfk, &o->by_rfk);

	if (back)
		o->away = false;
	return back;
}

/*
 * An absence belongs to whoever asked for it last. An RF calibration ends
 * only an absence it began and that nobody took over.
 */
static void test_offch(void)
{
	struct offch o;

	/* the calibration alone: it leaves and comes back */
	memset(&o, 0, sizeof(o));
	CHECK(offch_leave(&o, true));
	CHECK(offch_back(&o, true));
	CHECK(!o.away && !o.by_rfk);

	/* an off-channel operation starts during the calibration and outlasts it */
	memset(&o, 0, sizeof(o));
	CHECK(offch_leave(&o, true));
	CHECK(!offch_leave(&o, false));
	CHECK(!offch_back(&o, true));
	CHECK(o.away);
	CHECK(offch_back(&o, false));
	CHECK(!o.away);

	/* it starts and ends during the calibration: the absence ends with it */
	memset(&o, 0, sizeof(o));
	CHECK(offch_leave(&o, true));
	CHECK(!offch_leave(&o, false));
	CHECK(offch_back(&o, false));
	CHECK(!offch_back(&o, true));
	CHECK(!o.away);

	/* the device is away already when the calibration starts: not its absence */
	memset(&o, 0, sizeof(o));
	CHECK(offch_leave(&o, false));
	CHECK(!offch_leave(&o, true));
	CHECK(!offch_back(&o, true));
	CHECK(o.away);
	CHECK(offch_back(&o, false));

	/* somebody ends the calibration's absence early: nothing is left to end */
	memset(&o, 0, sizeof(o));
	CHECK(offch_leave(&o, true));
	CHECK(offch_back(&o, false));
	CHECK(!offch_back(&o, true));
	CHECK(!o.away && !o.by_rfk);

	/* coming back without having left does nothing, for either */
	memset(&o, 0, sizeof(o));
	CHECK(!offch_back(&o, true));
	CHECK(!offch_back(&o, false));
	CHECK(!o.away);

	/* the other callers keep their old rule: leave when not away, come back when away */
	memset(&o, 0, sizeof(o));
	CHECK(offch_leave(&o, false));
	CHECK(!offch_leave(&o, false));
	CHECK(offch_back(&o, false));
	CHECK(!offch_back(&o, false));
}

int main(int argc, char **argv)
{
	unsigned long iters = argc > 1 ? strtoul(argv[1], NULL, 0) : 20000;

	rnd_state = argc > 2 ? strtoull(argv[2], NULL, 0) : 0;

	test_tim_fixed();
	test_tim_random(iters);
	test_tim_watch();
	test_tim_floor();
	test_keepalive();
	test_offch();

	printf("%lu checks, %lu failures (%lu random rounds)\n", t_checks, t_failures, iters);
	return t_failures ? 1 : 0;
}
