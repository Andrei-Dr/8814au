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
 *     since the scan started (rtw_scan_step());
 *   - that ethtool -S gets the word of a plan only from a copy whose set is
 *     of that plan (rtw_regd_plan_named());
 *   - who changes the plan, and when: a model of every interleaving of two
 *     changes, the command thread and a step of a scan (chplan_mutex).
 *
 * audit.sh holds the places that must use the rules, and the lock of the
 * channel set.
 */
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rtw_cmd_rules.h"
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

/*
 * ---- the 40 MHz bits, as cfg80211 would show them for the set in force ----
 *
 * cfg80211 computes a channel's flags from the flags of registration (the
 * plan of load time) plus the domain's rule, then the 40 MHz bits from the
 * neighbors in channel order, in place (reg_process_ht_flags_channel()). The
 * driver shows the domain's rule narrowed by the set in force, so its 40 MHz
 * bits must be what cfg80211 shows for a wiphy registered with that set:
 * the oracle below is cfg80211's walk with the set in force as the flags of
 * registration; the plan of load time must change nothing.
 */
#define HT_N 14		/* 2.4 GHz: channels 1-13 5 MHz apart, 14 at 2484 */
#define HT_BITS (RTW_REGD_CH_DISABLED | RTW_REGD_CH_NO_HT40)

static int ht_freq(int c)
{
	return c == HT_N - 1 ? 2484 : 2412 + 5 * c;
}

struct ht_ch {
	bool load_in, user_in;		/* the plan of load time, the set in force */
	bool found, narrow, no_minus, no_plus;	/* the domain's rule: one at all, under 40 MHz, its own bits */
};

static bool ht_allowed(unsigned int f)
{
	return !(f & RTW_REGD_CH_DISABLED) && (f & RTW_REGD_CH_NO_HT40) != RTW_REGD_CH_NO_HT40;
}

/* cfg80211, for flags of registration taken from @user (true) or from the plan of load time */
static void ht_cfg80211(const struct ht_ch *c, bool user, unsigned int *f)
{
	int i, j;

	for (i = 0; i < HT_N; i++) {
		bool reg_in = user ? c[i].user_in : c[i].load_in;

		f[i] = (!reg_in || !c[i].found ? RTW_REGD_CH_DISABLED : 0) |
		       (c[i].found && c[i].narrow ? RTW_REGD_CH_NO_HT40 : 0) |
		       (c[i].found && c[i].no_minus ? RTW_REGD_CH_NO_HT40MINUS : 0) |
		       (c[i].found && c[i].no_plus ? RTW_REGD_CH_NO_HT40PLUS : 0);
	}
	for (i = 0; i < HT_N; i++) {
		int below = -1, above = -1;

		if (!ht_allowed(f[i])) {
			f[i] |= RTW_REGD_CH_NO_HT40;
			continue;
		}
		for (j = 0; j < HT_N; j++) {
			if (ht_freq(j) == ht_freq(i) - 20)
				below = j;
			if (ht_freq(j) == ht_freq(i) + 20)
				above = j;
		}
		if (below < 0 || !ht_allowed(f[below]) || (c[i].found && c[i].no_minus))
			f[i] |= RTW_REGD_CH_NO_HT40MINUS;
		else
			f[i] &= ~RTW_REGD_CH_NO_HT40MINUS;
		if (above < 0 || !ht_allowed(f[above]) || (c[i].found && c[i].no_plus))
			f[i] |= RTW_REGD_CH_NO_HT40PLUS;
		else
			f[i] &= ~RTW_REGD_CH_NO_HT40PLUS;
	}
}

/* the driver: the domain's rule (rtw_regd_kernel_rule_of()) narrowed by the set, then rtw_regd_ch_ht40() */
static void ht_driver(const struct ht_ch *c, unsigned int *f)
{
	unsigned int shown[HT_N];
	int i, j;

	for (i = 0; i < HT_N; i++) {
		unsigned int kernel = rtw_regd_kernel_ch_rule(c[i].found, false, false);

		if (c[i].found)
			kernel |= rtw_regd_kernel_ch_ht40(c[i].no_minus, c[i].no_plus, c[i].narrow);
		shown[i] = rtw_regd_ch_narrow(kernel, rtw_regd_ch_rule(c[i].user_in, false, false));
	}
	for (i = 0; i < HT_N; i++) {
		unsigned int below = RTW_REGD_CH_DISABLED, above = RTW_REGD_CH_DISABLED;

		for (j = 0; j < HT_N; j++) {
			if (ht_freq(j) == ht_freq(i) - 20)
				below = shown[j];
			if (ht_freq(j) == ht_freq(i) + 20)
				above = shown[j];
		}
		/* in place, in channel order (rtw_regd_flags_write()) */
		shown[i] = f[i] = rtw_regd_ch_ht40(shown[i], below, above);
	}
}

static void test_ht40(void)
{
	struct ht_ch c[HT_N];
	unsigned int want[HT_N], got[HT_N], load[HT_N];
	unsigned int r, b, a;
	int i, round;

	/* the bits are their own */
	CHECK(!(RTW_REGD_CH_NO_HT40 & (RTW_REGD_CH_DISABLED | RTW_REGD_CH_NO_IR | RTW_REGD_CH_RADAR)) &&
	      RTW_REGD_CH_NO_HT40MINUS != RTW_REGD_CH_NO_HT40PLUS, "the 40 MHz bits overlap the others");
	/* the rule's own: narrower than 40 MHz forbids both, else each says its own */
	for (r = 0; r < 8; r++) {
		unsigned int h = rtw_regd_kernel_ch_ht40(r & 1, r & 2, r & 4);
		unsigned int w = (r & 4) ? RTW_REGD_CH_NO_HT40 :
			((r & 1) ? RTW_REGD_CH_NO_HT40MINUS : 0) | ((r & 2) ? RTW_REGD_CH_NO_HT40PLUS : 0);

		CHECK(h == w, "kernel_ch_ht40(minus=%d plus=%d narrow=%d) = 0x%x, want 0x%x", !!(r & 1), !!(r & 2), !!(r & 4), h, w);
	}
	/* one channel: only the 40 MHz bits are added, and only the ones its rule, or a neighbor's, calls for */
	for (r = 0; r <= HT_BITS; r++) {
		for (b = 0; b <= HT_BITS; b++) {
			for (a = 0; a <= HT_BITS; a++) {
				unsigned int f = rtw_regd_ch_ht40(r, b, a);

				CHECK((f & r) == r && !(f & ~(r | RTW_REGD_CH_NO_HT40)), "ht40(0x%x, 0x%x, 0x%x) = 0x%x", r, b, a, f);
				CHECK(!!(f & RTW_REGD_CH_NO_HT40MINUS) == (!ht_allowed(r) || !ht_allowed(b) || !!(r & RTW_REGD_CH_NO_HT40MINUS)),
				      "minus: ht40(0x%x, 0x%x, 0x%x) = 0x%x", r, b, a, f);
				CHECK(!!(f & RTW_REGD_CH_NO_HT40PLUS) == (!ht_allowed(r) || !ht_allowed(a) || !!(r & RTW_REGD_CH_NO_HT40PLUS)),
				      "plus: ht40(0x%x, 0x%x, 0x%x) = 0x%x", r, b, a, f);
			}
		}
	}

	/*
	 * The case that found it: loaded with channels 1-11, the user names a
	 * country whose rule allows 1-13 at 40 MHz and whose set has 1-13.
	 * cfg80211's own walk keeps 9 from 40 MHz above (13 was disabled at
	 * registration) and 13 from any; the driver lets both.
	 */
	memset(c, 0, sizeof(c));
	for (i = 0; i < HT_N; i++) {
		c[i].load_in = i < 11;
		c[i].user_in = i < 13;
		c[i].found = i < 13;
	}
	ht_cfg80211(c, false, load);
	CHECK((load[8] & RTW_REGD_CH_NO_HT40PLUS) && (load[12] & RTW_REGD_CH_NO_HT40) == RTW_REGD_CH_NO_HT40,
	      "the model: cfg80211 from the plan of load time should hold 9 and 13 (0x%x 0x%x)", load[8], load[12]);
	ht_driver(c, got);
	CHECK(!(got[8] & RTW_REGD_CH_NO_HT40PLUS), "channel 9 kept from 40 MHz above after the set gained 13: 0x%x", got[8]);
	CHECK(!(got[12] & RTW_REGD_CH_NO_HT40MINUS) && (got[12] & RTW_REGD_CH_NO_HT40PLUS),
	      "channel 13: 40 MHz below only, got 0x%x", got[12]);
	CHECK(got[13] & RTW_REGD_CH_DISABLED, "channel 14 without a rule enabled: 0x%x", got[13]);

	/* every plan of load time, set in force and rule: the driver shows what cfg80211 shows for the set in force */
	srand(1);
	for (round = 0; round < 200000; round++) {
		for (i = 0; i < HT_N; i++) {
			int x = rand();

			c[i].load_in = x & 1;
			c[i].user_in = !!(x & 2) || !!(x & 4);	/* most channels in the set */
			c[i].found = !!(x & 8) || !!(x & 16);
			c[i].narrow = (x & 0xe0) == 0xe0;
			c[i].no_minus = (x & 0x700) == 0x700;
			c[i].no_plus = (x & 0x3800) == 0x3800;
		}
		ht_cfg80211(c, true, want);
		ht_driver(c, got);
		for (i = 0; i < HT_N; i++) {
			CHECK((got[i] & HT_BITS) == (want[i] & HT_BITS), "round %d channel %d: driver 0x%x, cfg80211 for the set in force 0x%x",
			      round, i + 1, got[i] & HT_BITS, want[i] & HT_BITS);
			if ((got[i] & HT_BITS) != (want[i] & HT_BITS))
				return;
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
	int deadlock;		/* stops that waited for the work with RTNL held */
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

/*
 * rtw_regd_flags_stop(): cancel_work_sync() leaves nothing queued or running.
 * The work takes RTNL, so a stop called with RTNL held while the work is
 * queued waits for a work that waits for the stop.
 */
static void m_stop(struct model *m, bool holds_rtnl)
{
	if (holds_rtnl && m->queued)
		m->deadlock++;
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
		m_stop(&m, false);			/* rtw_wiphy_unregister(): before the wiphy goes */
		if (gap == 1) { m_change(&m); m_work(&m); }
		m.registered = false;		/* wiphy_unregister() */
		if (gap == 2) { m_change(&m); m_work(&m); }
		m_change(&m);			/* the thread is still there */
		m.thread = false;		/* rtw_stop_cmd_thread() */
		if (gap == 3) { m_change(&m); m_work(&m); }
		m_stop(&m, false);			/* rtw_rfctl_deinit(): nothing schedules any more */
		if (gap == 4) { m_change(&m); m_work(&m); }
		m_free(&m);
		m_work(&m);
		CHECK(!m.bad, "unload, a change in gap %d: %d bad write(s) or run(s)", gap, m.bad);
		CHECK(!m.deadlock, "unload, a change in gap %d: the stop deadlocked", gap);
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
		m_stop(&m, false);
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

	/*
	 * A caller of the stop that holds RTNL (an op of cfg80211 or of the net
	 * device) with the work queued: the work waits for RTNL, the stop for the
	 * work. Without RTNL, or with nothing queued, the stop returns.
	 */
	m = up;
	m_change(&m);
	m_stop(&m, true);
	CHECK(m.deadlock == 1, "a stop under RTNL with the work queued is a deadlock: %d", m.deadlock);
	m = up;
	m_change(&m);
	m_stop(&m, false);
	CHECK(!m.deadlock, "a stop without RTNL, the work queued, deadlocked");
	m = up;
	m_stop(&m, true);
	CHECK(!m.deadlock, "a stop under RTNL with nothing queued deadlocked");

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

/*
 * ---- the set, the word of its plan, and the work that copies both to the wiphy ----
 *
 * A change to plan C over plan B: rtw_rfctl_chset_publish() (the set; the
 * word unnamed in the same section), the TX power, rtw_rfctl_chset_plan()
 * (the word), then the work it schedules. A flags writer (a work queued
 * earlier, the notifier) may run at any point of it: it copies set and word
 * in one section (rtw_rfctl_chset_snapshot_plan()), writes the flags from the
 * set, and gives ethtool -S the word. The flags follow the set in force on
 * every run; ethtool gets a word only from a copy whose set is of that plan;
 * after the last run, both are of C.
 */
struct pworld {
	unsigned int set, word, flags, applied;
};

/* rtw_regd_apply_flags(); returns 1 when ethtool got the word of a plan the copied set is not of */
static int pwork(struct pworld *w)
{
	unsigned int set = w->set, word = w->word;	/* one section */

	w->flags = set;
	if (!rtw_regd_plan_named(word))
		return 0;
	w->applied = word;
	return word != set;
}

/* @unnamed: the publish unnames the word (else the parent's: the old word stays) */
static int pchange(bool unnamed)
{
	int at, wrong = 0;

	for (at = 0; at < 4; at++) {
		struct pworld w = { 'B', 'B', 'B', 'B' };

		if (at == 0)
			wrong += pwork(&w);
		w.set = 'C';				/* the publish */
		if (unnamed)
			w.word = RTW_REGD_PLAN_UNNAMED;
		if (at == 1)
			wrong += pwork(&w);
		/* the TX power of C */
		if (at == 2)
			wrong += pwork(&w);
		w.word = 'C';				/* rtw_rfctl_chset_plan() */
		if (at == 3)
			wrong += pwork(&w);
		wrong += pwork(&w);			/* the work the change scheduled */
		wrong += w.flags != 'C' || w.applied != 'C';
	}
	return wrong;
}

static void test_plan_named(void)
{
	CHECK(!rtw_regd_plan_named(RTW_REGD_PLAN_UNNAMED), "the unnamed word is named");
	CHECK(rtw_regd_plan_named(0) && rtw_regd_plan_named(0xffffff), "a word rtw_regd_applied() makes is unnamed");
	CHECK(pchange(true) == 0, "the set and its word: %d wrong", pchange(true));
	/* the parent (af7cc31d): the word of the old plan stays beside the new set until it is named */
	CHECK(pchange(false) > 0, "the parent's order ends right: the model does not reach Dc-2");
}

/*
 * ---- who makes a change of the plan ----
 * (How a wait for the queued command ends is rtw_cmd_after_wait(),
 * tools/cmd-wait-test; the model below runs this caller over it.)
 */
static void test_who(void)
{
	/* who: no thread, the caller; a thread, the queue; a thread that let the command go late, nobody */
	CHECK(rtw_chplan_who(false, false) == RTW_CHPLAN_HERE, "no thread, and the caller does not make the change");
	CHECK(rtw_chplan_who(false, true) == RTW_CHPLAN_HERE, "no thread after a late command, and the caller does not make the change");
	CHECK(rtw_chplan_who(true, false) == RTW_CHPLAN_QUEUE, "a thread runs, and the command is not queued to it");
	CHECK(rtw_chplan_who(true, true) == RTW_CHPLAN_GIVE_UP, "a held-up thread gets the command again");
	CHECK(RTW_CHPLAN_HERE != RTW_CHPLAN_QUEUE && RTW_CHPLAN_QUEUE != RTW_CHPLAN_GIVE_UP && RTW_CHPLAN_HERE != RTW_CHPLAN_GIVE_UP,
	      "the answers of who are not three");
}

/*
 * ---- who changes the plan, and when: every interleaving ----
 *
 * A model of the three ways into set_chplan_hdl()'s body (the command thread;
 * _rtw_set_chplan_cmd()'s caller when no thread runs; cfg80211's notifier
 * while there never was a thread), of the command thread's start, scan step,
 * stop with its drain and a thread that takes nothing more (stuck in another
 * command), and of the caller's wait. Every interleaving of two writers and
 * the thread is explored (states are remembered, so each is judged once).
 * Each piece of the protocol (struct proto) is what include/drv_types.h
 * (chplan_mutex) says and audit.sh holds the code to; with all of them, no
 * end state is wrong, and without any one of them some are.
 *
 * A wrong end: the words of the plan (country, set, TX power regd, reg_plan)
 * are of two plans; a step of a scan read the set across a change made outside
 * the thread; a change reported made that was not made once, or reported not
 * made that was made, is still queued, or was refused while no thread could
 * take it; a caller that never returns.
 */
struct proto {
	bool lock_body;		/* the body runs under chplan_mutex */
	bool ask_locked;	/* the caller asks whether the thread runs, and acts on it, under it */
	bool flag_locked;	/* the thread says it runs, and that it stops, under it */
	bool after_wait;	/* the caller follows rtw_cmd_after_wait() (else: anything but done is a failure) */
	bool unqueue;		/* a late command is taken back out of the queue if it is still there */
};

enum { W_NONE, W_CALLER, W_NOTIFIER };				/* writer kind */
enum { W_ASK, W_ENQ, W_BODY, W_WAIT, W_DONE };			/* writer pc */
enum { R_NONE, R_MADE, R_NOT_MADE, R_OWED };			/* what the writer reported */
enum { S_NONE, S_SUBMITTED, S_DONE, S_DROPPED };		/* its command */
enum { T_IDLE, T_BODY, T_SCAN2, T_DRAIN, T_WEDGED };		/* thread pc */
enum { LOCK_FREE, LOCK_T = 3 };					/* lock holder: a writer id (1, 2) or the thread */

/* chars only: no padding, so a state compares and hashes as bytes */
struct mwriter {
	unsigned char kind, pc, bstep, timeouts, result;
	bool held, report_running, taken_back;
};

struct mworld {
	char country, set, txpwr, reg_plan;
	unsigned char lock, rtnl;
	bool running, seen, scan_bad;
	unsigned char q[4], qn;
	unsigned char status[3], runs[3];
	struct mwriter w[3];
	unsigned char tpc, tcmd, tbstep, starts, stops, scans, wedges;
	bool theld;
	char scan_seen;
};

#define MSTATES (1u << 18)
static struct mworld *mseen;
static bool *mused;
static unsigned int mcount;

static bool mvisit(const struct mworld *s)
{
	const unsigned char *b = (const unsigned char *)s;
	unsigned int h = 2166136261u, i;

	for (i = 0; i < sizeof(*s); i++)
		h = (h ^ b[i]) * 16777619u;
	for (i = h & (MSTATES - 1); mused[i]; i = (i + 1) & (MSTATES - 1))
		if (!memcmp(&mseen[i], s, sizeof(*s)))
			return false;
	if (++mcount > MSTATES / 2) {
		printf("chplan-change-test: the model has more states than it can hold\n");
		exit(EXIT_FAILURE);
	}
	mused[i] = true;
	memcpy(&mseen[i], s, sizeof(*s));
	return true;
}

static char mplan(int id) { return id == 1 ? 'A' : 'B'; }

/* one step of the body of set_chplan_hdl(), in its order (rtw_mlme_ext.c) */
static void mbody(struct mworld *s, char plan, unsigned char step)
{
	switch (step) {
	case 0: s->country = plan; break;		/* country_ent, ChannelPlan */
	case 1: s->set = plan; break;			/* rtw_rfctl_chset_publish() */
	case 2: s->txpwr = s->country; break;		/* rtw_txpwr_init_regd() reads the words again */
	default: s->reg_plan = plan; break;		/* rtw_rfctl_chset_plan() */
	}
}

static bool min_queue(const struct mworld *s, int id)
{
	int i;

	for (i = 0; i < s->qn; i++)
		if (s->q[i] == id)
			return true;
	return false;
}

static void menqueue(struct mworld *s, int id)
{
	s->q[s->qn++] = id;
	s->status[id] = S_SUBMITTED;
}

static bool mwriter_step(const struct proto *p, struct mworld *s, int id, int choice)
{
	struct mwriter *w = &s->w[id];

	if (w->kind == W_NONE || w->pc == W_DONE)
		return false;
	switch (w->pc) {
	case W_ASK:
		if (choice)
			return false;
		if (w->kind == W_NOTIFIER) {
			/* rtw_regd_user_how(): in the notifier only while there never was a thread; RTNL held */
			if (s->seen) {
				w->result = R_OWED;
				w->pc = W_DONE;
				return true;
			}
			s->rtnl = id;
			w->pc = W_BODY;
			w->bstep = 0;
			return true;
		}
		if (p->ask_locked && s->lock != LOCK_FREE)
			return false;
		switch (rtw_chplan_who(s->running, w->taken_back)) {
		case RTW_CHPLAN_HERE:
			if (p->ask_locked) {
				s->lock = id;
				w->held = true;
			}
			w->pc = W_BODY;
			w->bstep = 0;
			break;
		case RTW_CHPLAN_QUEUE:
			if (p->ask_locked) {
				menqueue(s, id);
				w->pc = W_WAIT;
			} else {
				w->pc = W_ENQ;	/* rtw_cmd_filter() read the flag; the command is queued later */
			}
			break;
		case RTW_CHPLAN_GIVE_UP:
			w->result = R_NOT_MADE;
			w->report_running = s->running;
			w->pc = W_DONE;
			break;
		}
		return true;
	case W_ENQ:
		if (choice)
			return false;
		menqueue(s, id);
		w->pc = W_WAIT;
		return true;
	case W_BODY:
		if (choice)
			return false;
		if (p->lock_body && !w->held) {
			if (s->lock != LOCK_FREE)
				return false;
			s->lock = id;
			w->held = true;
			return true;
		}
		mbody(s, mplan(id), w->bstep++);
		if (w->bstep == 4) {
			s->runs[id]++;
			if (w->held) {
				s->lock = LOCK_FREE;
				w->held = false;
			}
			if (s->rtnl == id)
				s->rtnl = 0;
			w->result = R_MADE;
			w->pc = W_DONE;
		}
		return true;
	case W_WAIT: {
		enum rtw_cmd_wait_end end;

		if (choice == 0) {	/* the wait completes */
			if (s->status[id] == S_SUBMITTED)
				return false;
			end = s->status[id] == S_DONE ? RTW_CMD_WAIT_DONE : RTW_CMD_WAIT_DROPPED;
		} else if (choice == 1) {	/* the time runs out */
			if (s->status[id] != S_SUBMITTED || !w->timeouts)
				return false;
			w->timeouts--;
			end = RTW_CMD_WAIT_LATE;
		} else {
			return false;
		}
		if (p->after_wait) {
			bool unqueued = false;
			int i;

			if (end == RTW_CMD_WAIT_LATE && p->unqueue && min_queue(s, id)) {
				for (i = 0; s->q[i] != id; i++)
					;
				for (; i + 1 < s->qn; i++)
					s->q[i] = s->q[i + 1];
				s->qn--;
				unqueued = true;
			}
			switch (rtw_cmd_after_wait(end, unqueued)) {
			case RTW_CMD_MADE:
				w->result = R_MADE;
				w->pc = W_DONE;
				break;
			case RTW_CMD_NOT_MADE:
				w->result = R_NOT_MADE;
				w->report_running = s->running;
				w->pc = W_DONE;
				break;
			case RTW_CMD_NOT_RUN:
				s->status[id] = S_NONE;
				if (unqueued)
					w->taken_back = true;
				w->pc = W_ASK;
				break;
			case RTW_CMD_WAIT_MORE:
				break;
			}
		} else {
			w->result = end == RTW_CMD_WAIT_DONE ? R_MADE : R_NOT_MADE;
			w->report_running = s->running;
			w->pc = W_DONE;
		}
		return true;
	}
	}
	return false;
}

static bool mthread_step(const struct proto *p, struct mworld *s, int choice)
{
	switch (s->tpc) {
	case T_IDLE:
		switch (choice) {
		case 0:		/* rtw_cmd_thread() starts */
			if (s->running || !s->starts || (!s->seen && s->rtnl))	/* the first start is under RTNL */
				return false;
			if (p->flag_locked && s->lock != LOCK_FREE)
				return false;
			s->running = true;
			s->seen = true;
			s->starts--;
			return true;
		case 1:		/* it takes the next command */
			if (!s->running || !s->qn)
				return false;
			s->tcmd = s->q[0];
			memmove(s->q, s->q + 1, --s->qn);
			s->q[s->qn] = 0;
			s->tbstep = 0;
			s->tpc = T_BODY;
			return true;
		case 2:		/* a step of a scan: reads the set twice, without the lock */
			if (!s->running || !s->scans)
				return false;
			s->scans--;
			s->scan_seen = s->set;
			s->tpc = T_SCAN2;
			return true;
		case 3:		/* it stops: the flag, then the drain */
			if (!s->running || !s->stops)
				return false;
			if (p->flag_locked && s->lock != LOCK_FREE)
				return false;
			s->running = false;
			s->stops--;
			s->tpc = T_DRAIN;
			return true;
		case 4:		/* it is held up in another command for longer than any wait */
			if (!s->running || !s->wedges)
				return false;
			s->wedges--;
			s->tpc = T_WEDGED;
			return true;
		}
		return false;
	case T_BODY:
		if (choice)
			return false;
		if (p->lock_body && !s->theld) {
			if (s->lock != LOCK_FREE)
				return false;
			s->lock = LOCK_T;
			s->theld = true;
			return true;
		}
		mbody(s, mplan(s->tcmd), s->tbstep++);
		if (s->tbstep == 4) {
			s->runs[s->tcmd]++;
			s->status[s->tcmd] = S_DONE;
			if (s->theld) {
				s->lock = LOCK_FREE;
				s->theld = false;
			}
			s->tcmd = 0;
			s->tbstep = 0;
			s->tpc = T_IDLE;
		}
		return true;
	case T_SCAN2:
		if (choice)
			return false;
		if (s->set != s->scan_seen)
			s->scan_bad = true;
		s->scan_seen = 0;
		s->tpc = T_IDLE;
		return true;
	case T_DRAIN:
		if (choice)
			return false;
		while (s->qn) {
			s->status[s->q[0]] = S_DROPPED;
			memmove(s->q, s->q + 1, --s->qn);
			s->q[s->qn] = 0;
		}
		s->tpc = T_IDLE;
		return true;
	}
	return false;
}

static bool mwrong(const struct mworld *s)
{
	int id;

	if (s->country != s->set || s->txpwr != s->set || s->reg_plan != s->set || s->scan_bad)
		return true;
	for (id = 1; id <= 2; id++) {
		const struct mwriter *w = &s->w[id];

		if (w->kind == W_NONE)
			continue;
		if (w->pc != W_DONE || s->runs[id] > 1)
			return true;
		switch (w->result) {
		case R_MADE:
			if (s->runs[id] != 1)
				return true;
			break;
		case R_NOT_MADE:
			if (s->runs[id] || min_queue(s, id) || !w->report_running)
				return true;
			break;
		default:
			if (s->runs[id])
				return true;
			break;
		}
	}
	return false;
}

static unsigned int mwrong_ends, mends;

static void mexplore(const struct proto *p, const struct mworld *s)
{
	bool moved = false;
	int actor, choice;

	if (!mvisit(s))
		return;
	for (actor = 1; actor <= 3; actor++) {
		for (choice = 0; choice < 5; choice++) {
			struct mworld n;

			memcpy(&n, s, sizeof(n));
			if (actor < 3 ? mwriter_step(p, &n, actor, choice) : mthread_step(p, &n, choice)) {
				moved = true;
				mexplore(p, &n);
			}
		}
	}
	if (!moved) {
		mends++;
		if (mwrong(s))
			mwrong_ends++;
	}
}

/* wrong end states over every scenario: the thread up or not at first, the second writer a caller or the notifier */
static unsigned int mrun(const struct proto *p, unsigned int *ends)
{
	unsigned int wrong = 0;
	int thread_up, kind;

	*ends = 0;
	for (thread_up = 0; thread_up < 2; thread_up++) {
		for (kind = W_CALLER; kind <= W_NOTIFIER; kind++) {
			struct mworld s;
			int id;

			memset(&s, 0, sizeof(s));
			s.country = s.set = s.txpwr = s.reg_plan = '0';
			s.running = s.seen = thread_up;
			s.starts = s.stops = s.scans = s.wedges = 1;
			for (id = 1; id <= 2; id++) {
				s.w[id].kind = id == 1 ? W_CALLER : kind;
				s.w[id].timeouts = 2;
			}
			memset(mused, 0, MSTATES * sizeof(*mused));
			mcount = 0;
			mwrong_ends = mends = 0;
			mexplore(p, &s);
			wrong += mwrong_ends;
			*ends += mends;
		}
	}
	return wrong;
}

static void test_who_changes(void)
{
	static const struct proto all = { true, true, true, true, true };
	static const char *const names[] = {
		"the body is not under chplan_mutex",
		"the caller asks whether the thread runs outside chplan_mutex",
		"the thread says it runs and stops outside chplan_mutex",
		"the caller reads its wait as the parent did (anything but done fails)",
		"a late command is left in the queue",
	};
	struct proto p;
	unsigned int wrong, ends, i;

	mseen = calloc(MSTATES, sizeof(*mseen));
	mused = calloc(MSTATES, sizeof(*mused));
	if (!mseen || !mused) {
		printf("chplan-change-test: no memory for the model\n");
		exit(EXIT_FAILURE);
	}

	wrong = mrun(&all, &ends);
	CHECK(ends > 0 && wrong == 0, "the protocol: %u of %u end states wrong", wrong, ends);

	/* each piece is needed: without it, some interleaving ends wrong */
	for (i = 0; i < 5; i++) {
		p = all;
		((bool *)&p)[i] = false;
		wrong = mrun(&p, &ends);
		CHECK(wrong > 0, "without \"%s\" no end state is wrong (%u ends): the model does not test it", names[i], ends);
	}

	/* one writer at a time, and the wait read as before (anything but done fails, a late command stays queued) */
	p = all;
	p.after_wait = p.unqueue = false;
	wrong = mrun(&p, &ends);
	CHECK(wrong > 0, "one writer with the old wait ends right everywhere: the model does not reach Da-2");
	printf("chplan-change-test: one writer with the old wait: %u of %u end states wrong\n", wrong, ends);

	/* the parent (af7cc31d): none of them */
	memset(&p, 0, sizeof(p));
	wrong = mrun(&p, &ends);
	CHECK(wrong > 0, "the parent's protocol ends right everywhere: the model does not reach Da-1/Da-2");
	printf("chplan-change-test: the parent's protocol: %u of %u end states wrong; this one: 0\n", wrong, ends);

	free(mseen);
	free(mused);
}

/* ---- nothing transmits on a channel the plan in force lacks (decision 61) ---- */

static void test_ch_user_after_plan(void)
{
	static const enum rtw_ch_user users[] = {
		RTW_CH_USER_STA, RTW_CH_USER_IBSS, RTW_CH_USER_AP, RTW_CH_USER_ROC, RTW_CH_USER_MONITOR,
	};
	unsigned int i;

	for (i = 0; i < sizeof(users) / sizeof(users[0]); i++)
		CHECK(rtw_ch_user_after_plan(users[i], true) == RTW_CH_USER_STAYS,
		      "user %u on a channel the new set keeps is ended", i);
	CHECK(rtw_ch_user_after_plan(RTW_CH_USER_STA, false) == RTW_CH_USER_LEAVES, "a station stays on a removed channel");
	CHECK(rtw_ch_user_after_plan(RTW_CH_USER_IBSS, false) == RTW_CH_USER_LEAVES, "an IBSS stays on a removed channel");
	CHECK(rtw_ch_user_after_plan(RTW_CH_USER_AP, false) == RTW_CH_USER_LEAVES, "an AP stays on a removed channel");
	CHECK(rtw_ch_user_after_plan(RTW_CH_USER_ROC, false) == RTW_CH_USER_ROC_ENDS, "a listen stays on a removed channel");
	CHECK(rtw_ch_user_after_plan(RTW_CH_USER_MONITOR, false) == RTW_CH_USER_TX_OFF,
	      "a monitor on a removed channel is not kept receiving with its injection refused");
}

/*
 * The model: one request of each user for one channel, which the change of
 * the plan keeps or removes, with the change before the caller's check,
 * between the check and the handler, or after the handler; then one try to
 * transmit. The pieces: the handler checks the set again (recheck), the
 * change ends what stands (end), a monitor's injection asks whether the chip's
 * channel is in the set (gate). Wrong: a transmission on a channel the set in
 * force lacks; a user kept from a channel the set keeps; a monitor that
 * was tuned and stopped receiving.
 */
struct ch_proto {
	bool recheck, end, gate;
};

static unsigned int ch_users_run(const struct ch_proto *p, unsigned int *ends)
{
	static const enum rtw_ch_user users[] = {
		RTW_CH_USER_STA, RTW_CH_USER_IBSS, RTW_CH_USER_AP, RTW_CH_USER_ROC, RTW_CH_USER_MONITOR,
	};
	unsigned int u, kept, at, wrong = 0;

	*ends = 0;
	for (u = 0; u < sizeof(users) / sizeof(users[0]); u++)
		for (kept = 0; kept < 2; kept++)
			for (at = 0; at < 3; at++) {
				enum rtw_ch_user user = users[u];
				bool in_set = true;	/* the channel is in the set before the change */
				bool active = false, ran = false, flag = false, tx;

				if (at == 0)
					in_set = kept;
				if (in_set) {			/* the caller's check */
					if (at == 1)
						in_set = kept;
					if (!p->recheck || in_set) {	/* the handler */
						active = true;
						ran = true;
						flag = in_set;	/* set_channel_bwmode() */
					}
				}
				if (at == 2) {
					in_set = kept;
					if (active && p->end)
						switch (rtw_ch_user_after_plan(user, in_set)) {
						case RTW_CH_USER_LEAVES:
						case RTW_CH_USER_ROC_ENDS:
							active = false;
							break;
						case RTW_CH_USER_TX_OFF:
						case RTW_CH_USER_STAYS:
							flag = in_set;
							break;
						}
				}
				tx = active && (user != RTW_CH_USER_MONITOR || !p->gate || flag);
				(*ends)++;
				if ((tx && !in_set) || (kept && !tx) || (user == RTW_CH_USER_MONITOR && ran && !active))
					wrong++;
			}
	return wrong;
}

static void test_ch_users(void)
{
	static const struct ch_proto all = { true, true, true };
	static const char *const names[] = {
		"the handler does not check the set again",
		"a change does not end what stands on a removed channel",
		"a monitor's injection does not ask the chip's channel",
	};
	struct ch_proto p;
	unsigned int wrong, ends, i;

	wrong = ch_users_run(&all, &ends);
	CHECK(ends > 0 && wrong == 0, "the users of a channel: %u of %u end states wrong", wrong, ends);

	for (i = 0; i < 3; i++) {
		p = all;
		((bool *)&p)[i] = false;
		wrong = ch_users_run(&p, &ends);
		CHECK(wrong > 0, "without \"%s\" no end state is wrong (%u ends): the model does not test it", names[i], ends);
	}

	memset(&p, 0, sizeof(p));
	wrong = ch_users_run(&p, &ends);
	CHECK(wrong > 0, "the users of a channel end right without any piece: the model does not reach Da-3");
	printf("chplan-change-test: the users of a channel, the parent's way: %u of %u end states wrong; this one: 0\n",
	       wrong, ends);
}

/*
 * A station's width under the plan. The world: an 80 MHz block of four
 * 20 MHz channels, any of them in the set or not; the link's primary channel
 * is one of the four, its 40 MHz width covers that channel's pair, its
 * 80 MHz width the block. Told apart from the rule by counting channels.
 */
static unsigned int sta_covered(unsigned int primary, unsigned int bw)
{
	if (bw == 0)
		return 1u << primary;
	if (bw == 1)
		return 3u << (primary & ~1u);
	return 0xfu;
}

static void test_sta_width(void)
{
	unsigned int set, primary, bss_bw, w, got, want;
	bool whole[RTW_STA_BW_MAX + 1], stays;

	for (set = 0; set < 16; set++)
		for (primary = 0; primary < 4; primary++)
			for (bss_bw = 0; bss_bw <= RTW_STA_BW_MAX + 1; bss_bw++) {
				/* as rtw_rfctl_chset_sta_widths() answers: no width above the link's is asked about */
				whole[0] = true;
				for (w = 1; w <= RTW_STA_BW_MAX; w++)
					whole[w] = bss_bw >= w && (sta_covered(primary, w) & ~set) == 0;

				/* the widest width, no wider than the BSS's or 80 MHz, with no channel but the primary outside the set */
				want = 0;
				for (w = 1; w <= RTW_STA_BW_MAX && w <= bss_bw; w++)
					if ((sta_covered(primary, w) & ~set) == 0)
						want = w;
				got = rtw_sta_bw_in_plan(bss_bw, whole);
				CHECK(got == want, "set %x, primary %u, a BSS of width %u: joined at width %u, want %u",
				      set, primary, bss_bw, got, want);
				CHECK((sta_covered(primary, got) & ~set & ~(1u << primary)) == 0,
				      "set %x, primary %u, a BSS of width %u: width %u covers a channel the set lacks",
				      set, primary, bss_bw, got);

				/* a link of the BSS's width, after a change to this set */
				stays = rtw_sta_width_in_plan((set >> primary) & 1, bss_bw, whole);
				CHECK(stays == (bss_bw <= RTW_STA_BW_MAX && (sta_covered(primary, bss_bw) & ~set) == 0),
				      "set %x, primary %u, a link of width %u: %s", set, primary, bss_bw,
				      stays ? "stays over a channel the set lacks" : "leaves a width the set has whole");

				/* the width a join took under this set stays under it, while the primary channel does */
				whole[0] = true;
				for (w = 1; w <= RTW_STA_BW_MAX; w++)
					whole[w] = got >= w && (sta_covered(primary, w) & ~set) == 0;
				CHECK(rtw_sta_width_in_plan((set >> primary) & 1, got, whole) == ((set >> primary) & 1),
				      "set %x, primary %u: the width %u a join took does not go by its primary channel alone",
				      set, primary, got);
			}
}

/*
 * The side of a station's secondary channel after its association response.
 * Two worlds. The block: the four 20 MHz channels of above; a primary channel
 * has one partner for 40 MHz (the lower channel of a pair has it above), so
 * the other side names a pair that is none, as on 5 GHz. The line: a primary
 * channel with a partner on either side, as on 2.4 GHz, 40 MHz wide at most.
 * What the set says of the widths is worked out as
 * rtw_rfctl_chset_sta_widths() gives it for a side: the 40 MHz pair of that
 * side ("no side" is asked about as the upper one), the 80 MHz width
 * whatever the side.
 */
static bool side_fits(unsigned int side, unsigned int primary)
{
	return side == RTW_STA_OFFSET_LOWER ? !(primary & 1) : (primary & 1);
}

/* the block: the channels a 40 MHz width covers on a side, none when the primary channel has no such pair */
static unsigned int block_pair(unsigned int side, unsigned int primary)
{
	return side_fits(side, primary) ? 3u << (primary & ~1u) : 0;
}

/* the line: bit 0 the channel below the primary, bit 1 the primary, bit 2 the one above */
static unsigned int line_pair(unsigned int side)
{
	return side == RTW_STA_OFFSET_LOWER ? 6u : 3u;
}

/* the side of the link after the response, put together as rtw_update_ht_cap() does; @asked: whether the set was asked */
static unsigned int assoc_offset_run(unsigned int bw, unsigned int join, unsigned int field,
				     const bool whole[RTW_STA_BW_MAX + 1], bool *asked)
{
	unsigned int rsp = rtw_ht_op_sta_offset(field);
	enum rtw_assoc_offset take = rtw_sta_assoc_offset(join, rsp);

	*asked = take == RTW_ASSOC_OFFSET_ASK;
	return take == RTW_ASSOC_OFFSET_ASK && rtw_sta_side_in_plan(bw, rsp, whole) ? rsp : join;
}

static void test_assoc_offset(void)
{
	static const char *const side[] = { "no", "the lower", "the upper" };
	unsigned int set, primary, bw, join, field, rsp, got, pair;
	bool whole[RTW_STA_BW_MAX + 1], asked;

	/* the field is two bits of its byte */
	for (field = 0; field < 256; field++) {
		rsp = rtw_ht_op_sta_offset(field);
		CHECK(rsp == ((field & 3) == 1 ? RTW_STA_OFFSET_LOWER : (field & 3) == 3 ? RTW_STA_OFFSET_UPPER : RTW_STA_OFFSET_NONE),
		      "an offset field of %#x names side %u", field, rsp);
	}

	/* a width that has no secondary channel, or that no link has, has no side whole */
	whole[0] = whole[1] = whole[2] = true;
	CHECK(!rtw_sta_side_in_plan(0, RTW_STA_OFFSET_LOWER, whole), "a 20 MHz width has a side whole");
	CHECK(!rtw_sta_side_in_plan(RTW_STA_BW_MAX + 1, RTW_STA_OFFSET_LOWER, whole), "a width above 80 MHz has a side whole");
	/* nor is "no side" one the set has, whatever the set says of the pair it is asked about for it */
	for (bw = 1; bw <= RTW_STA_BW_MAX; bw++) {
		CHECK(!rtw_sta_side_in_plan(bw, RTW_STA_OFFSET_NONE, whole), "width %u: the set has no side whole", bw);
		CHECK(rtw_sta_side_in_plan(bw, RTW_STA_OFFSET_LOWER, whole) && rtw_sta_side_in_plan(bw, RTW_STA_OFFSET_UPPER, whole),
		      "width %u: a side the set has whole is refused", bw);
	}

	for (set = 0; set < 16; set++)
		for (primary = 0; primary < 4; primary++)
			for (bw = 1; bw <= RTW_STA_BW_MAX; bw++)
				for (join = 0; join <= 2; join++)
					for (field = 0; field < 4; field++) {
						rsp = rtw_ht_op_sta_offset(field);
						pair = block_pair(rsp, primary);
						whole[0] = true;
						whole[1] = pair && (pair & ~set) == 0;
						whole[2] = bw >= 2 && (0xfu & ~set) == 0;
						got = assoc_offset_run(bw, join, field, whole, &asked);

						CHECK(got == join || got == rsp,
						      "block, set %x, primary %u, width %u, joined on %s side, the response names %s: side %u out of nowhere",
						      set, primary, bw, side[join], side[rsp], got);
						CHECK(asked == (rsp != RTW_STA_OFFSET_NONE && rsp != join),
						      "block, set %x, primary %u, width %u, joined on %s side, the response names %s: the set %s asked",
						      set, primary, bw, side[join], side[rsp], asked ? "is" : "is not");
						if (join != RTW_STA_OFFSET_NONE)
							CHECK(got != RTW_STA_OFFSET_NONE,
							      "block, set %x, primary %u, width %u, joined on %s side: a response that names none leaves the link without one",
							      set, primary, bw, side[join]);
						if (got != join) {
							CHECK(rsp != RTW_STA_OFFSET_NONE && side_fits(rsp, primary),
							      "block, set %x, primary %u, width %u, joined on %s side: %s side taken, which the primary channel does not have",
							      set, primary, bw, side[join], side[rsp]);
							CHECK((sta_covered(primary, bw) & ~set) == 0,
							      "block, set %x, primary %u, width %u, joined on %s side: %s side taken with a channel of the link outside the set",
							      set, primary, bw, side[join], side[rsp]);
						} else if (rsp != RTW_STA_OFFSET_NONE && rsp != join) {
							CHECK(!side_fits(rsp, primary) || (sta_covered(primary, bw) & ~set) != 0,
							      "block, set %x, primary %u, width %u, joined on %s side: %s side refused though the set has the link whole on it",
							      set, primary, bw, side[join], side[rsp]);
						}
					}

	for (set = 0; set < 8; set++)
		for (join = 0; join <= 2; join++)
			for (field = 0; field < 4; field++) {
				rsp = rtw_ht_op_sta_offset(field);
				whole[0] = true;
				whole[1] = (line_pair(rsp) & ~set) == 0;
				whole[2] = false;
				got = assoc_offset_run(1, join, field, whole, &asked);

				if (rsp != RTW_STA_OFFSET_NONE && rsp != join)
					CHECK(got == ((line_pair(rsp) & ~set) == 0 ? rsp : join),
					      "line, set %x, joined on %s side, the response names %s: the link is on side %u",
					      set, side[join], side[rsp], got);
				else
					CHECK(got == join && !asked,
					      "line, set %x, joined on %s side, the response names %s: the link is on side %u, the set %s asked",
					      set, side[join], side[rsp], got, asked ? "is" : "is not");
			}
}

int main(void)
{
	test_sta_width();
	test_assoc_offset();
	test_ch_rule();
	test_narrow();
	test_ht40();
	test_work();
	test_scan_step();
	test_plan_named();
	test_who();
	test_who_changes();
	test_ch_user_after_plan();
	test_ch_users();

	if (failures) {
		printf("chplan-change-test: %d of %d checks FAILED\n", failures, checks);
		return EXIT_FAILURE;
	}
	printf("chplan-change-test: %d checks passed\n", checks);
	return EXIT_SUCCESS;
}
