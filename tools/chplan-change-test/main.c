// SPDX-License-Identifier: GPL-2.0
/*
 * Host test of the rules a change of the channel plan goes by
 * (include/rtw_chplan_rules.h, compiled here as the module compiles it):
 *
 *   - what the driver's channel set says of one channel of the wiphy
 *     (rtw_regd_ch_rule());
 *   - what the kernel's domain says of it, for which request
 *     (rtw_regd_kernel_take(), rtw_regd_kernel_ch_rule()), and the two
 *     together: the set narrows the kernel, never widens it
 *     (rtw_regd_ch_narrow());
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

/* ---- what the kernel allows, narrowed by the set ---- */
#define RULE_ALL (RTW_REGD_CH_DISABLED | RTW_REGD_CH_NO_IR | RTW_REGD_CH_RADAR)

static void test_narrow(void)
{
	unsigned int k, s, f;
	int found, no_ir, dfs, kernel, cie, no_band, load_in, user_in, rule_found;

	/* the set only narrows the kernel, the kernel only narrows the set, and nothing is added */
	for (k = 0; k <= RULE_ALL; k++) {
		for (s = 0; s <= RULE_ALL; s++) {
			f = rtw_regd_ch_narrow(k, s);
			CHECK((f & k) == k, "the set widened the kernel: kernel 0x%x set 0x%x -> 0x%x", k, s, f);
			CHECK((f & s) == s, "the kernel widened the set: kernel 0x%x set 0x%x -> 0x%x", k, s, f);
			CHECK(!(f & ~(k | s)), "a bit neither says: kernel 0x%x set 0x%x -> 0x%x", k, s, f);
		}
	}

	/* the kernel's rule of a channel: none disables it; one says what it says, and never disables */
	for (found = 0; found < 2; found++) {
		for (no_ir = 0; no_ir < 2; no_ir++) {
			for (dfs = 0; dfs < 2; dfs++) {
				unsigned int r = rtw_regd_kernel_ch_rule(found, no_ir, dfs);

				if (!found) {
					CHECK(r == RTW_REGD_CH_DISABLED, "no rule: 0x%x, want DISABLED", r);
					continue;
				}
				CHECK(!(r & RTW_REGD_CH_DISABLED), "a rule disables: no_ir=%d dfs=%d -> 0x%x", no_ir, dfs, r);
				CHECK(!!(r & RTW_REGD_CH_NO_IR) == no_ir, "no-IR: no_ir=%d dfs=%d -> 0x%x", no_ir, dfs, r);
				CHECK(!!(r & RTW_REGD_CH_RADAR) == dfs, "radar: no_ir=%d dfs=%d -> 0x%x", no_ir, dfs, r);
			}
		}
	}

	/*
	 * Which word of the kernel's: none for the core's or a driver's request
	 * (cfg80211 applies this driver's custom table); for the user's, the
	 * rule (cfg80211 disables a channel without one); for a country IE's,
	 * the rule, unless the IE says nothing of the channel's band (cfg80211
	 * leaves it).
	 */
	for (kernel = 0; kernel < 2; kernel++) {
		for (cie = 0; cie < 2; cie++) {
			for (found = 0; found < 2; found++) {
				for (no_band = 0; no_band < 2; no_band++) {
					enum rtw_regd_kernel_take t = rtw_regd_kernel_take(kernel, cie, found, no_band);
					enum rtw_regd_kernel_take want = !kernel ? RTW_REGD_KERNEL_NONE :
						cie && !found && no_band ? RTW_REGD_KERNEL_KEEP : RTW_REGD_KERNEL_RULE;

					CHECK(t == want, "take: kernel=%d country_ie=%d found=%d no_band=%d -> %d, want %d",
					      kernel, cie, found, no_band, t, want);
				}
			}
		}
	}
	CHECK(RTW_REGD_KERNEL_NONE != RTW_REGD_KERNEL_RULE && RTW_REGD_KERNEL_RULE != RTW_REGD_KERNEL_KEEP &&
	      RTW_REGD_KERNEL_NONE != RTW_REGD_KERNEL_KEEP, "the answers are not three");

	/*
	 * The user names a country. cfg80211 shows the flags of registration
	 * (the plan of load time) plus the domain's rule; the driver takes the
	 * domain's rule itself, so the plan of load time decides nothing: a
	 * channel is disabled exactly when the domain or the user's set lacks it.
	 */
	for (load_in = 0; load_in < 2; load_in++) {
		for (user_in = 0; user_in < 2; user_in++) {
			for (rule_found = 0; rule_found < 2; rule_found++) {
				unsigned int kernel_rule = rtw_regd_kernel_ch_rule(rule_found, false, false);

				f = rtw_regd_ch_narrow(kernel_rule, rtw_regd_ch_rule(user_in, false, false));
				CHECK(!!(f & RTW_REGD_CH_DISABLED) == (!rule_found || !user_in),
				      "override: load_in=%d user_in=%d rule=%d -> 0x%x", load_in, user_in, rule_found, f);
			}
		}
	}
}

/* ---- the work that writes the flags, against the teardown ---- */
struct model {
	bool thread;		/* the command thread runs */
	bool registered;	/* cfg80211 has the wiphy */
	bool off;		/* regd_flags_off */
	bool queued;		/* the work is queued */
	bool freed;		/* the adapter's state is gone */
	bool published;		/* the adapter's slot has the wiphy (adapter->wiphy) */
	bool wfreed;		/* the wiphy is freed */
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
	/* under RTNL, while the work is on: the wiphy through its slot (rtw_regd_flags_work()) */
	if (!m->off) {
		if (!m->published)
			return;
		if (m->wfreed) {
			m->bad++;	/* a freed wiphy is still in its slot */
			return;
		}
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

/* rtw_cfg80211_wiphy_put(): the slot is emptied under RTNL, then the wiphy is freed */
static void m_put(struct model *m)
{
	m->published = false;
	m->wfreed = true;
}

static const struct model up = { .thread = true, .registered = true, .published = true };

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

	/*
	 * wiphy_register() fails late (its rfkill_register()) and unregisters the
	 * wiphy itself: the adapter frees it with no rtw_wiphy_unregister(), so
	 * nothing stopped the work. A change of the plan and a run of the work
	 * in every gap, until the rest of the adapter goes.
	 */
	for (gap = 0; gap < 4; gap++) {
		m = up;
		m.registered = false;
		m_change(&m);
		if (gap == 0) m_work(&m);
		m_put(&m);
		if (gap == 1) { m_change(&m); m_work(&m); }
		m.thread = false;
		if (gap == 2) m_work(&m);
		m_stop(&m);
		if (gap == 3) { m_change(&m); m_work(&m); }
		m_free(&m);
		m_work(&m);
		CHECK(!m.bad && m.applied == 0, "a late wiphy_register() failure, a run in gap %d: %d bad, %d written", gap, m.bad, m.applied);
	}
	/* the model sees the hazard: a wiphy freed while its slot still has it */
	m = up;
	m.registered = false;
	m_change(&m);
	m.wfreed = true;
	m_work(&m);
	CHECK(m.bad == 1, "a run of the work on a wiphy freed in its slot went unseen");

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
	test_narrow();
	test_work();
	test_scan_step();

	if (failures) {
		printf("chplan-change-test: %d of %d checks FAILED\n", failures, checks);
		return EXIT_FAILURE;
	}
	printf("chplan-change-test: %d checks passed\n", checks);
	return EXIT_SUCCESS;
}
