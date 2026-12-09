// SPDX-License-Identifier: GPL-2.0
/*
 * Host test of the rules a change of the channel plan goes by
 * (include/rtw_chplan_rules.h, compiled here as the module compiles it):
 *
 *   - what the driver's channel set says of one channel of the wiphy
 *     (rtw_regd_ch_rule());
 *   - when the work that makes the wiphy's flags follow the set may write
 *     them (rtw_regd_flags_may_follow()), over sessions with a model of the
 *     command thread, the work and the teardown: an unload, with a change of
 *     the plan in every gap of it, and a suspend;
 *   - what a step of a scan does with its channel when the plan changed
 *     since the scan started (rtw_scan_step()).
 *
 * audit.sh holds the places that must use the rules, and the lock of the
 * channel set.
 */
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>

#include "rtw_chplan_rules.h"

static int failures;
static int checks;

#define CHECK(cond, ...) do { \
	checks++; \
	if (!(cond)) { \
		failures++; \
		printf("FAIL %s:%d: ", __FILE__, __LINE__); \
		printf(__VA_ARGS__); \
		printf("\n"); \
	} \
} while (0)

/* ---- the flags of a channel ---- */
static void test_ch_rule(void)
{
	int in_set, passive, dfs;

	for (in_set = 0; in_set < 2; in_set++) {
		for (passive = 0; passive < 2; passive++) {
			for (dfs = 0; dfs < 2; dfs++) {
				unsigned int r = rtw_regd_ch_rule(in_set, passive, dfs);

				/* a channel the set does not have is disabled, and nothing else is said of it */
				CHECK(!!(r & RTW_REGD_CH_DISABLED) == !in_set, "disabled: in_set=%d passive=%d dfs=%d -> 0x%x", in_set, passive, dfs, r);
				if (!in_set) {
					CHECK(r == RTW_REGD_CH_DISABLED, "a channel outside the set carries more than DISABLED: 0x%x", r);
					continue;
				}
				/* no transmission first on a passive channel and on a DFS channel */
				CHECK(!!(r & RTW_REGD_CH_NO_IR) == (passive || dfs), "no-IR: passive=%d dfs=%d -> 0x%x", passive, dfs, r);
				/* radar detection on a DFS channel only */
				CHECK(!!(r & RTW_REGD_CH_RADAR) == !!dfs, "radar: passive=%d dfs=%d -> 0x%x", passive, dfs, r);
				CHECK(!(r & ~(RTW_REGD_CH_NO_IR | RTW_REGD_CH_RADAR)), "unknown bits: 0x%x", r);
			}
		}
	}
	/* the three bits are three bits */
	CHECK((RTW_REGD_CH_DISABLED & RTW_REGD_CH_NO_IR) == 0 && (RTW_REGD_CH_DISABLED & RTW_REGD_CH_RADAR) == 0 &&
	      (RTW_REGD_CH_NO_IR & RTW_REGD_CH_RADAR) == 0, "the rule's bits overlap");
}

/* ---- the work that writes the flags, against the teardown ---- */
struct model {
	bool thread;		/* the command thread runs */
	bool registered;	/* cfg80211 has the wiphy */
	bool off;		/* regd_flags_off */
	bool queued;		/* the work is queued */
	bool freed;		/* the adapter's state is gone */
	int applied;		/* times the work wrote the flags */
	int bad;		/* writes to a wiphy cfg80211 does not have, or one that is going away; runs after the free */
};

/* set_chplan_hdl() in the command thread: publishes the set, schedules the work */
static void m_change(struct model *m)
{
	if (m->thread)
		m->queued = true;
}

/* the workqueue runs the work, if it is queued */
static void m_work(struct model *m)
{
	if (!m->queued)
		return;
	m->queued = false;
	if (m->freed) {
		m->bad++;
		return;
	}
	if (rtw_regd_flags_may_follow(m->off, m->registered)) {
		m->applied++;
		if (!m->registered || m->off)
			m->bad++;
	}
}

/* rtw_regd_flags_stop(): cancel_work_sync() leaves nothing queued or running */
static void m_stop(struct model *m)
{
	m->off = true;
	m->queued = false;
}

static void m_free(struct model *m)
{
	if (m->queued)
		m->bad++;	/* a queued work would run on freed memory */
	m->freed = true;
}

static const struct model up = { .thread = true, .registered = true };

static void test_work(void)
{
	struct model m;
	int gap;

	/* a change of the plan while the adapter is up: the flags follow, once per run of the work */
	m = up;
	m_change(&m);
	m_work(&m);
	CHECK(m.applied == 1 && !m.bad, "a change while up: applied %d, bad %d", m.applied, m.bad);
	m_change(&m);
	m_change(&m);
	m_work(&m);
	CHECK(m.applied == 2 && !m.bad, "two changes, one run: applied %d, bad %d", m.applied, m.bad);

	/* a wiphy cfg80211 does not have yet is left alone */
	m = up;
	m.registered = false;
	m_change(&m);
	m_work(&m);
	CHECK(m.applied == 0 && !m.bad, "before the wiphy is registered: applied %d, bad %d", m.applied, m.bad);

	/*
	 * An unload: stop, wiphy_unregister(), the command thread stops, stop
	 * again, free. A change of the plan, and a run of the work, in every
	 * gap; the thread schedules for as long as it runs.
	 */
	for (gap = 0; gap < 5; gap++) {
		int before;

		m = up;
		m_change(&m);			/* one is queued when the unload starts */
		if (gap == 0) { m_change(&m); m_work(&m); }
		before = m.applied;
		m_stop(&m);			/* rtw_wiphy_unregister(): before the wiphy goes */
		if (gap == 1) { m_change(&m); m_work(&m); }
		m.registered = false;		/* wiphy_unregister() */
		if (gap == 2) { m_change(&m); m_work(&m); }
		m_change(&m);			/* the thread is still there */
		m.thread = false;		/* rtw_stop_cmd_thread() */
		if (gap == 3) { m_change(&m); m_work(&m); }
		m_stop(&m);			/* rtw_rfctl_deinit(): nothing schedules any more */
		if (gap == 4) { m_change(&m); m_work(&m); }
		m_free(&m);
		m_work(&m);
		CHECK(!m.bad, "unload, a change in gap %d: %d bad write(s) or run(s)", gap, m.bad);
		CHECK(m.applied == before, "unload, a change in gap %d: the flags were written %d time(s) after the stop", gap, m.applied - before);
	}

	/* a suspend stops the thread and nothing else: a work that was queued still writes the flags, the wiphy is there */
	m = up;
	m_change(&m);
	m.thread = false;
	m_work(&m);
	CHECK(m.applied == 1 && !m.bad, "a suspend with the work queued: applied %d, bad %d", m.applied, m.bad);
	m_change(&m);				/* no thread: nothing changes the plan, nothing is scheduled */
	m_work(&m);
	CHECK(m.applied == 1, "a suspended adapter scheduled the work");
	m.thread = true;			/* resume */
	m_change(&m);
	m_work(&m);
	CHECK(m.applied == 2 && !m.bad, "after the resume: applied %d, bad %d", m.applied, m.bad);
}

/* ---- a step of a scan ---- */
static void test_scan_step(void)
{
	int in_set, set_passive, req_passive;

	for (in_set = 0; in_set < 2; in_set++) {
		for (set_passive = 0; set_passive < 2; set_passive++) {
			for (req_passive = 0; req_passive < 2; req_passive++) {
				enum rtw_scan_step s = rtw_scan_step(in_set, set_passive, req_passive);

				/* no step on a channel the plan in force does not have */
				CHECK((s == RTW_SCAN_STEP_SKIP) == !in_set, "skip: in_set=%d -> %d", in_set, (int)s);
				if (!in_set)
					continue;
				/* a probe request only where the plan in force and the request both allow one */
				CHECK((s == RTW_SCAN_STEP_ACTIVE) == (!set_passive && !req_passive),
				      "active: set_passive=%d req_passive=%d -> %d", set_passive, req_passive, (int)s);
				CHECK(s == RTW_SCAN_STEP_ACTIVE || s == RTW_SCAN_STEP_PASSIVE, "a channel of the set is not scanned: %d", (int)s);
			}
		}
	}
	CHECK(RTW_SCAN_STEP_SKIP != RTW_SCAN_STEP_PASSIVE && RTW_SCAN_STEP_PASSIVE != RTW_SCAN_STEP_ACTIVE &&
	      RTW_SCAN_STEP_SKIP != RTW_SCAN_STEP_ACTIVE, "the steps are not three");
}

int main(void)
{
	test_ch_rule();
	test_work();
	test_scan_step();

	if (failures) {
		printf("chplan-change-test: %d of %d checks FAILED\n", failures, checks);
		return EXIT_FAILURE;
	}
	printf("chplan-change-test: %d checks passed\n", checks);
	return EXIT_SUCCESS;
}
