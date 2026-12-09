// SPDX-License-Identifier: GPL-2.0
/*
 * Host test of which MPDUs of an A-MPDU get the bandwidth and the signal in
 * monitor mode. It compiles the header the module is built from
 * (include/rtw_mon_ampdu.h) and takes frames through its rule.
 *
 * What it holds:
 *   - a frame with a PHY status and a known bandwidth gets its own values,
 *     and an aggregated one with a transmitter address opens an A-MPDU: a new
 *     A-MPDU reference;
 *   - an aggregated frame without a PHY status matches the A-MPDU before it
 *     only when transmitter, channel, rate and scrambler seed all match, one
 *     case per single difference;
 *   - a match gets the values of the first MPDU only when the caller asks
 *     (reuse, the module parameter rtw_mon_ampdu_reuse); without it a frame
 *     gets what it measured itself or nothing, whatever came before it, and
 *     the classes, the counters and the state are the same either way;
 *   - any other frame gets none, and ends the A-MPDU before it: what follows
 *     it does not match either;
 *   - what became of each frame, which is what ethtool -S counts: a first
 *     MPDU, a match (not counted when its FCS is wrong), an orphan (an
 *     aggregated frame with a good FCS that got nothing) and whether it is
 *     the first of a run with one transmitter, channel, rate and seed, and
 *     the two other kinds of frame that get nothing; a frame with an FCS
 *     error that matched nothing is no orphan and ends no run; which counters
 *     each class moves;
 *   - over long random sequences of frames the rule gives, frame for frame,
 *     what the code it replaced in fill_radiotap_hdr() gave (old_step() below
 *     is that code, word for word), and the class a second, separate
 *     statement of the counting rule gives (model_step()).
 */
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "rtw_mon_ampdu.h"

static int failures;

#define CHECK(cond, ...) do { \
	if (!(cond)) { \
		failures++; \
		printf("FAIL %s:%d: ", __func__, __LINE__); \
		printf(__VA_ARGS__); \
		printf("\n"); \
	} \
} while (0)

static const u8 TA_A[6] = { 0x02, 0, 0, 0, 0, 0x0a };
static const u8 TA_B[6] = { 0x02, 0, 0, 0, 0, 0x0b };

/* an aggregated frame of TA_A on channel 36, rate 0x2c, seed 5; its PHY status says 80 MHz, -40 dBm */
static struct rtw_mon_ampdu_frame head(void)
{
	struct rtw_mon_ampdu_frame f;

	memset(&f, 0, sizeof(f));
	f.physt = 1;
	f.bw_known = 1;
	f.paggr = 1;
	f.ta = TA_A;
	f.ch = 36;
	f.rate = 0x2c;
	f.scrambler = 5;
	f.phy.bw = 2;
	f.phy.signal = -40;
	f.phy.chain_mask = 0x5;
	f.phy.chain_signal[0] = -41;
	f.phy.chain_signal[2] = -45;
	return f;
}

/* an MPDU that follows it: the same key, no PHY status */
static struct rtw_mon_ampdu_frame follower(void)
{
	struct rtw_mon_ampdu_frame f = head();

	f.physt = 0;
	f.bw_known = 0;
	memset(&f.phy, 0, sizeof(f.phy));
	return f;
}

static bool phy_eq(const struct rtw_mon_ampdu_phy *a, const struct rtw_mon_ampdu_phy *b)
{
	return a->bw == b->bw && a->signal == b->signal && a->chain_mask == b->chain_mask &&
	       !memcmp(a->chain_signal, b->chain_signal, sizeof(a->chain_signal));
}

static bool phy_zero(const struct rtw_mon_ampdu_phy *a)
{
	struct rtw_mon_ampdu_phy z;

	memset(&z, 0, sizeof(z));
	return phy_eq(a, &z);
}

static void test_own_and_head(void)
{
	struct rtw_mon_ampdu st;
	struct rtw_mon_ampdu_out o;
	struct rtw_mon_ampdu_frame f = head();

	memset(&st, 0, sizeof(st));
	CHECK(rtw_mon_ampdu_step(&st, &f, true, &o) == RTW_MON_AMPDU_HEAD, "an aggregated frame with a PHY status and a transmitter does not open an A-MPDU");
	CHECK(o.have_phy && o.in_ampdu && phy_eq(&o.phy, &f.phy) && o.ref == 1, "the first MPDU does not get its own values and reference 1 (have %d in %d ref %u)", o.have_phy, o.in_ampdu, o.ref);
	CHECK(rtw_mon_ampdu_step(&st, &f, true, &o) == RTW_MON_AMPDU_HEAD && o.ref == 2, "a second first MPDU does not get a new reference (%u)", o.ref);

	f.paggr = 0;
	CHECK(rtw_mon_ampdu_step(&st, &f, true, &o) == RTW_MON_AMPDU_OWN, "a frame that is not aggregated opens an A-MPDU");
	CHECK(o.have_phy && !o.in_ampdu && phy_eq(&o.phy, &f.phy) && o.ref == 2, "a frame that is not aggregated: have %d in %d ref %u", o.have_phy, o.in_ampdu, o.ref);

	f = head();
	f.ta = NULL;
	CHECK(rtw_mon_ampdu_step(&st, &f, true, &o) == RTW_MON_AMPDU_OWN, "a frame without a transmitter address opens an A-MPDU");
	CHECK(o.have_phy && !o.in_ampdu && o.ref == 2, "a frame without a transmitter address: have %d in %d ref %u", o.have_phy, o.in_ampdu, o.ref);
}

static void test_hit(void)
{
	struct rtw_mon_ampdu st;
	struct rtw_mon_ampdu_out o;
	struct rtw_mon_ampdu_frame h = head(), f = follower();
	int i;

	memset(&st, 0, sizeof(st));
	rtw_mon_ampdu_step(&st, &h, true, &o);
	for (i = 0; i < 3; i++) {
		CHECK(rtw_mon_ampdu_step(&st, &f, true, &o) == RTW_MON_AMPDU_HIT, "follower %d does not match its A-MPDU", i);
		CHECK(o.have_phy && o.in_ampdu && phy_eq(&o.phy, &h.phy) && o.ref == 1, "follower %d does not get the first MPDU's values and reference", i);
	}
}

/* one difference at a time: the frame gets nothing, and it ends the A-MPDU */
static void test_miss(void)
{
	static const char *const what[] = {
		"another transmitter", "no transmitter address", "another channel", "another rate",
		"another scrambler seed", "not aggregated", "a PHY status without a bandwidth",
	};
	static const enum rtw_mon_ampdu_class is[] = {
		RTW_MON_AMPDU_ORPHAN_NEW, RTW_MON_AMPDU_ORPHAN_NEW, RTW_MON_AMPDU_ORPHAN_NEW, RTW_MON_AMPDU_ORPHAN_NEW,
		RTW_MON_AMPDU_ORPHAN_NEW, RTW_MON_AMPDU_SINGLE, RTW_MON_AMPDU_NOBW,
	};
	unsigned int k;

	for (k = 0; k < ARRAY_SIZE(what); k++) {
		struct rtw_mon_ampdu st;
		struct rtw_mon_ampdu_out o;
		struct rtw_mon_ampdu_frame h = head(), f = follower(), g = follower();

		switch (k) {
		case 0: f.ta = TA_B; break;
		case 1: f.ta = NULL; break;
		case 2: f.ch = 40; break;
		case 3: f.rate = 0x2d; break;
		case 4: f.scrambler = 6; break;
		case 5: f.paggr = 0; break;
		case 6: f.physt = 1; f.bw_known = 0; break;
		}
		memset(&st, 0, sizeof(st));
		rtw_mon_ampdu_step(&st, &h, true, &o);
		CHECK(rtw_mon_ampdu_step(&st, &f, true, &o) == is[k], "%s: the frame is taken for one of the A-MPDU, or for another kind of frame", what[k]);
		CHECK(!o.have_phy && !o.in_ampdu && phy_zero(&o.phy) && o.ref == 1, "%s: the frame gets fields (have %d in %d)", what[k], o.have_phy, o.in_ampdu);
		CHECK(rtw_mon_ampdu_step(&st, &g, true, &o) == RTW_MON_AMPDU_ORPHAN_NEW && !o.have_phy, "%s: the A-MPDU goes on behind the frame that ended it", what[k]);
	}
}

/* a follower before any first MPDU, and one behind a frame with a PHY status that opened nothing */
static void test_no_head(void)
{
	struct rtw_mon_ampdu st;
	struct rtw_mon_ampdu_out o;
	struct rtw_mon_ampdu_frame h = head(), f = follower();

	memset(&st, 0, sizeof(st));
	CHECK(rtw_mon_ampdu_step(&st, &f, true, &o) == RTW_MON_AMPDU_ORPHAN_NEW && !o.have_phy && o.ref == 0, "a follower without a first MPDU gets fields");
	h.paggr = 0;
	rtw_mon_ampdu_step(&st, &h, true, &o);
	CHECK(rtw_mon_ampdu_step(&st, &f, true, &o) == RTW_MON_AMPDU_ORPHAN_NEW && !o.have_phy, "a follower behind a frame that is not aggregated takes its fields");
	h = head();
	h.ta = NULL;
	rtw_mon_ampdu_step(&st, &h, true, &o);
	f.ta = TA_A;
	CHECK(rtw_mon_ampdu_step(&st, &f, true, &o) == RTW_MON_AMPDU_ORPHAN_NEW && !o.have_phy, "a follower behind a frame without a transmitter address takes its fields");
}

/* the default: a match is known and counted, and gets nothing */
static void test_no_reuse(void)
{
	struct rtw_mon_ampdu st;
	struct rtw_mon_ampdu_out o;
	struct rtw_mon_ampdu_frame h = head(), f = follower(), b = follower();
	int i;

	memset(&st, 0, sizeof(st));
	CHECK(rtw_mon_ampdu_step(&st, &h, false, &o) == RTW_MON_AMPDU_HEAD && o.have_phy && o.in_ampdu && phy_eq(&o.phy, &h.phy) && o.ref == 1,
	      "without reuse the first MPDU does not get its own values, mark and reference");
	for (i = 0; i < 3; i++) {
		CHECK(rtw_mon_ampdu_step(&st, &f, false, &o) == RTW_MON_AMPDU_HIT, "without reuse follower %d is not known as a match", i);
		CHECK(!o.have_phy && !o.in_ampdu && phy_zero(&o.phy) && o.ref == 1, "without reuse follower %d gets fields of the first MPDU (have %d in %d)", i, o.have_phy, o.in_ampdu);
	}
	b.crc_err = 1;
	CHECK(rtw_mon_ampdu_step(&st, &b, false, &o) == RTW_MON_AMPDU_HIT_BAD && !o.have_phy && !o.in_ampdu && phy_zero(&o.phy),
	      "without reuse a follower with an FCS error gets fields of the first MPDU");
	/* the same frames with reuse: the fields, and nothing else differs */
	CHECK(rtw_mon_ampdu_step(&st, &f, true, &o) == RTW_MON_AMPDU_HIT && o.have_phy && o.in_ampdu && phy_eq(&o.phy, &h.phy) && o.ref == 1,
	      "with reuse a follower does not get the first MPDU's values");
}

/* the frames of an A-MPDU whose first MPDU did not arrive: one run, however many of them */
static void test_orphan_runs(void)
{
	static const char *const what[] = {
		"another transmitter", "another channel", "another rate", "another scrambler seed",
	};
	struct rtw_mon_ampdu st;
	struct rtw_mon_ampdu_out o;
	struct rtw_mon_ampdu_frame h = head(), f = follower(), g;
	unsigned int k;
	int i;

	memset(&st, 0, sizeof(st));
	rtw_mon_ampdu_step(&st, &h, true, &o);
	f.scrambler = 9;	/* the next A-MPDU of the same transmitter; its first MPDU is missing */
	CHECK(rtw_mon_ampdu_step(&st, &f, true, &o) == RTW_MON_AMPDU_ORPHAN_NEW, "the first orphan does not open a run");
	for (i = 0; i < 3; i++)
		CHECK(rtw_mon_ampdu_step(&st, &f, true, &o) == RTW_MON_AMPDU_ORPHAN && !o.have_phy && !o.in_ampdu, "orphan %d of the run opens another run, or gets fields", i + 2);

	/* one difference at a time: another run, and the old one does not come back */
	for (k = 0; k < ARRAY_SIZE(what); k++) {
		memset(&st, 0, sizeof(st));
		g = f;
		switch (k) {
		case 0: g.ta = TA_B; break;
		case 1: g.ch = 40; break;
		case 2: g.rate = 0x2d; break;
		case 3: g.scrambler = 10; break;
		}
		rtw_mon_ampdu_step(&st, &f, true, &o);
		CHECK(rtw_mon_ampdu_step(&st, &g, true, &o) == RTW_MON_AMPDU_ORPHAN_NEW, "%s: the orphan is taken for one of the run before it", what[k]);
		CHECK(rtw_mon_ampdu_step(&st, &g, true, &o) == RTW_MON_AMPDU_ORPHAN, "%s: the second orphan of the new run opens a third", what[k]);
		CHECK(rtw_mon_ampdu_step(&st, &f, true, &o) == RTW_MON_AMPDU_ORPHAN_NEW, "%s: the run before comes back", what[k]);
	}

	/* an orphan without a transmitter address is a run of its own, each time */
	memset(&st, 0, sizeof(st));
	g = f;
	g.ta = NULL;
	rtw_mon_ampdu_step(&st, &f, true, &o);
	CHECK(rtw_mon_ampdu_step(&st, &g, true, &o) == RTW_MON_AMPDU_ORPHAN_NEW, "an orphan without a transmitter address joins the run before it");
	CHECK(rtw_mon_ampdu_step(&st, &g, true, &o) == RTW_MON_AMPDU_ORPHAN_NEW, "two orphans without a transmitter address are one run");
	CHECK(rtw_mon_ampdu_step(&st, &f, true, &o) == RTW_MON_AMPDU_ORPHAN_NEW, "a run goes on behind an orphan without a transmitter address");

	/* what ends a run: any frame with a PHY status, and a frame that is not aggregated */
	for (k = 0; k < 4; k++) {
		static const char *const ender[] = {
			"a first MPDU of another A-MPDU", "a frame with a PHY status that is not aggregated",
			"a frame whose PHY status has no bandwidth", "a frame that is not aggregated, without a PHY status",
		};

		memset(&st, 0, sizeof(st));
		rtw_mon_ampdu_step(&st, &f, true, &o);
		rtw_mon_ampdu_step(&st, &f, true, &o);
		g = head();
		g.ta = TA_B;
		switch (k) {
		case 1: g.paggr = 0; break;
		case 2: g.bw_known = 0; break;
		case 3: g = f; g.paggr = 0; break;
		}
		rtw_mon_ampdu_step(&st, &g, true, &o);
		CHECK(rtw_mon_ampdu_step(&st, &f, true, &o) == RTW_MON_AMPDU_ORPHAN_NEW, "%s does not end the run of orphans before it", ender[k]);
	}
}

/* frames with an FCS error, which arrive when an interface asked for them */
static void test_bad_fcs(void)
{
	struct rtw_mon_ampdu st;
	struct rtw_mon_ampdu_out o;
	struct rtw_mon_ampdu_frame h = head(), f = follower(), b = follower(), x;

	/* a first MPDU with an FCS error still opens its A-MPDU: its PHY status was measured on this PPDU */
	memset(&st, 0, sizeof(st));
	h.crc_err = 1;
	CHECK(rtw_mon_ampdu_step(&st, &h, true, &o) == RTW_MON_AMPDU_HEAD && o.have_phy && o.in_ampdu, "a first MPDU with an FCS error opens no A-MPDU");
	/* a follower with an FCS error whose key still matches takes the fields, as a class of its own */
	b.crc_err = 1;
	CHECK(rtw_mon_ampdu_step(&st, &b, true, &o) == RTW_MON_AMPDU_HIT_BAD && o.have_phy && o.in_ampdu && phy_eq(&o.phy, &h.phy), "a follower with an FCS error that matches does not take the fields as one");
	CHECK(rtw_mon_ampdu_step(&st, &f, true, &o) == RTW_MON_AMPDU_HIT, "a good follower behind a bad one that matched does not match");

	/* one that matches nothing is no orphan; it ends the A-MPDU, as before, and no run of orphans */
	x = b;
	x.ta = TA_B;
	CHECK(rtw_mon_ampdu_step(&st, &x, true, &o) == RTW_MON_AMPDU_NONE && !o.have_phy, "a frame with an FCS error that matches nothing is counted as an orphan, or gets fields");
	CHECK(rtw_mon_ampdu_step(&st, &f, true, &o) == RTW_MON_AMPDU_ORPHAN_NEW, "the A-MPDU goes on behind a frame with an FCS error that did not match");
	CHECK(rtw_mon_ampdu_step(&st, &x, true, &o) == RTW_MON_AMPDU_NONE, "a frame with an FCS error between two orphans is an orphan");
	CHECK(rtw_mon_ampdu_step(&st, &f, true, &o) == RTW_MON_AMPDU_ORPHAN, "a frame with an FCS error ends the run of orphans around it");
	/* and its key is not taken for a run's */
	x.scrambler = 9;
	memset(&st, 0, sizeof(st));
	rtw_mon_ampdu_step(&st, &x, true, &o);
	x.crc_err = 0;
	CHECK(rtw_mon_ampdu_step(&st, &x, true, &o) == RTW_MON_AMPDU_ORPHAN_NEW, "a frame with an FCS error opened a run of orphans");
}

/* which counters each class moves */
static void test_counted(void)
{
	static const struct { enum rtw_mon_ampdu_class c; unsigned int want; const char *name; } t[] = {
		{ RTW_MON_AMPDU_OWN, 0, "a frame with its own PHY status that opens nothing" },
		{ RTW_MON_AMPDU_HEAD, 1u << RTW_MON_AMPDU_CNT_HEAD, "a first MPDU" },
		{ RTW_MON_AMPDU_HIT, 1u << RTW_MON_AMPDU_CNT_HIT, "a match" },
		{ RTW_MON_AMPDU_HIT_BAD, 0, "a match with an FCS error" },
		{ RTW_MON_AMPDU_ORPHAN_NEW, (1u << RTW_MON_AMPDU_CNT_ORPHAN) | (1u << RTW_MON_AMPDU_CNT_ORPHAN_BURST), "the first orphan of a run" },
		{ RTW_MON_AMPDU_ORPHAN, 1u << RTW_MON_AMPDU_CNT_ORPHAN, "a further orphan of a run" },
		{ RTW_MON_AMPDU_NOBW, 1u << RTW_MON_AMPDU_CNT_PHYST_NOBW, "a PHY status without a bandwidth" },
		{ RTW_MON_AMPDU_SINGLE, 1u << RTW_MON_AMPDU_CNT_NOPHYST_SINGLE, "a frame that is not aggregated, without a PHY status" },
		{ RTW_MON_AMPDU_NONE, 0, "a frame with an FCS error that matched nothing" },
	};
	unsigned int i, seen = 0;

	for (i = 0; i < ARRAY_SIZE(t); i++) {
		CHECK(rtw_mon_ampdu_counted(t[i].c) == t[i].want, "%s moves counters 0x%x, want 0x%x", t[i].name, rtw_mon_ampdu_counted(t[i].c), t[i].want);
		seen |= t[i].want;
	}
	CHECK(seen == (1u << RTW_MON_AMPDU_CNT_NUM) - 1, "a counter no class moves, or one beyond the last (0x%x)", seen);
	/* the order of the rows in ethtool -S is the order of the counters */
	CHECK(RTW_MON_AMPDU_CNT_HEAD == 0 && RTW_MON_AMPDU_CNT_HIT == 1 && RTW_MON_AMPDU_CNT_ORPHAN == 2 &&
	      RTW_MON_AMPDU_CNT_ORPHAN_BURST == 3 && RTW_MON_AMPDU_CNT_PHYST_NOBW == 4 &&
	      RTW_MON_AMPDU_CNT_NOPHYST_SINGLE == 5 && RTW_MON_AMPDU_CNT_NUM == 6, "the counters are not in the order of their rows");
}

/*
 * The code this rule replaced, from fill_radiotap_hdr() as it was (the
 * fields of recv_priv are the members of old_state, rtap's are old_out's).
 */
struct old_state {
	u8 mon_ppdu_valid;
	u8 mon_ppdu_bw;
	s8 mon_ppdu_signal;
	u8 mon_ppdu_chain_mask;
	s8 mon_ppdu_chain_signal[RTW_MON_AMPDU_CHAINS];
	u8 mon_ppdu_ch;
	u8 mon_ppdu_ta[6];
	u8 mon_ppdu_rate;
	u8 mon_ppdu_scrambler;
	u32 mon_ampdu_ref;
};

struct old_out {
	u8 have_bw;
	u8 bw;
	s8 signal;
	u8 in_ampdu;
	u32 ampdu_ref;
	u8 chain_mask;
	s8 chain_signal[RTW_MON_AMPDU_CHAINS];
};

static void old_step(struct old_state *precvpriv, const struct rtw_mon_ampdu_frame *f, struct old_out *rtap)
{
	const u8 *ta = f->ta;
	u8 cur_ch = f->ch;

	memset(rtap, 0, sizeof(*rtap));
	if (f->physt && f->bw_known) {
		rtap->have_bw = 1;
		rtap->bw = f->phy.bw;
		rtap->signal = f->phy.signal;
		rtap->chain_mask = f->phy.chain_mask;
		memcpy(rtap->chain_signal, f->phy.chain_signal, RTW_MON_AMPDU_CHAINS);
		precvpriv->mon_ppdu_bw = rtap->bw;
		precvpriv->mon_ppdu_signal = rtap->signal;
		precvpriv->mon_ppdu_chain_mask = rtap->chain_mask;
		memcpy(precvpriv->mon_ppdu_chain_signal, rtap->chain_signal, RTW_MON_AMPDU_CHAINS);
		precvpriv->mon_ppdu_ch = cur_ch;
		precvpriv->mon_ppdu_rate = f->rate;
		precvpriv->mon_ppdu_scrambler = f->scrambler;
		precvpriv->mon_ppdu_valid = f->paggr && ta;
		if (ta)
			memcpy(precvpriv->mon_ppdu_ta, ta, 6);
		if (precvpriv->mon_ppdu_valid) {
			precvpriv->mon_ampdu_ref++;
			rtap->in_ampdu = 1;
		}
	} else if (!f->physt && f->paggr && precvpriv->mon_ppdu_valid
		&& ta && precvpriv->mon_ppdu_ch == cur_ch
		&& precvpriv->mon_ppdu_rate == f->rate
		&& precvpriv->mon_ppdu_scrambler == f->scrambler
		&& !memcmp(precvpriv->mon_ppdu_ta, ta, 6)) {
		rtap->have_bw = 1;
		rtap->in_ampdu = 1;
		rtap->bw = precvpriv->mon_ppdu_bw;
		rtap->signal = precvpriv->mon_ppdu_signal;
		rtap->chain_mask = precvpriv->mon_ppdu_chain_mask;
		memcpy(rtap->chain_signal, precvpriv->mon_ppdu_chain_signal, RTW_MON_AMPDU_CHAINS);
	} else {
		precvpriv->mon_ppdu_valid = 0;
	}
	rtap->ampdu_ref = precvpriv->mon_ampdu_ref;
}

/*
 * The counting rule once more, stated on its own: the open A-MPDU and the
 * open run of orphans are two things here, each with its own key.
 */
struct model_key {
	bool open;
	u8 ch, rate, scrambler, ta[6];
};

struct model {
	struct model_key ampdu, run;
};

static bool model_same(const struct model_key *k, const struct rtw_mon_ampdu_frame *f)
{
	return k->open && f->ta && k->ch == f->ch && k->rate == f->rate && k->scrambler == f->scrambler && !memcmp(k->ta, f->ta, 6);
}

static void model_take(struct model_key *k, const struct rtw_mon_ampdu_frame *f, bool open)
{
	k->open = open;
	k->ch = f->ch;
	k->rate = f->rate;
	k->scrambler = f->scrambler;
	if (f->ta)
		memcpy(k->ta, f->ta, 6);
}

static enum rtw_mon_ampdu_class model_step(struct model *m, const struct rtw_mon_ampdu_frame *f)
{
	enum rtw_mon_ampdu_class c;

	if (f->physt) {
		/* a frame with a PHY status: its own A-MPDU at most, and the end of any run */
		m->run.open = false;
		if (!f->bw_known) {
			m->ampdu.open = false;
			return RTW_MON_AMPDU_NOBW;
		}
		model_take(&m->ampdu, f, f->paggr && f->ta);
		return m->ampdu.open ? RTW_MON_AMPDU_HEAD : RTW_MON_AMPDU_OWN;
	}
	if (!f->paggr) {
		m->ampdu.open = false;
		m->run.open = false;
		return RTW_MON_AMPDU_SINGLE;
	}
	if (model_same(&m->ampdu, f))
		return f->crc_err ? RTW_MON_AMPDU_HIT_BAD : RTW_MON_AMPDU_HIT;
	m->ampdu.open = false;
	if (f->crc_err)
		return RTW_MON_AMPDU_NONE;
	c = model_same(&m->run, f) ? RTW_MON_AMPDU_ORPHAN : RTW_MON_AMPDU_ORPHAN_NEW;
	model_take(&m->run, f, f->ta != NULL);
	return c;
}

static u32 rnd_state = 0x8814a001u;

static u32 rnd(void)
{
	rnd_state ^= rnd_state << 13;
	rnd_state ^= rnd_state >> 17;
	rnd_state ^= rnd_state << 5;
	return rnd_state;
}

/*
 * Frames from a small alphabet, so that matches and every single difference
 * are frequent: two transmitters or none, two channels, rates and seeds.
 */
static void rnd_frame(struct rtw_mon_ampdu_frame *f)
{
	u32 r = rnd(), i;

	memset(f, 0, sizeof(*f));
	f->physt = (r & 3) == 0;
	f->bw_known = ((r >> 2) & 7) != 0;
	f->paggr = ((r >> 5) & 7) != 0;
	f->crc_err = ((r >> 20) & 7) == 0;
	switch ((r >> 8) & 7) {
	case 0: f->ta = NULL; break;
	case 1: case 2: f->ta = TA_B; break;
	default: f->ta = TA_A; break;
	}
	f->ch = ((r >> 11) & 7) ? 36 : 40;
	f->rate = ((r >> 14) & 7) ? 0x2c : 0x2d;
	f->scrambler = ((r >> 17) & 7) ? 5 : 6;
	if (f->physt && f->bw_known) {
		u32 q = rnd();

		f->phy.bw = q & 3;
		f->phy.signal = (s8)(-90 + (int)((q >> 2) & 63));
		f->phy.chain_mask = (q >> 8) & 0xf;
		for (i = 0; i < RTW_MON_AMPDU_CHAINS; i++)
			f->phy.chain_signal[i] = (f->phy.chain_mask & (1u << i)) ? (s8)(-95 + (int)((q >> (12 + 4 * i)) & 15)) : 0;
	}
}

static void test_against_the_old_code(void)
{
	struct rtw_mon_ampdu st, st0;
	struct old_state os;
	struct model mo;
	unsigned long n, cnt[RTW_MON_AMPDU_NONE + 1];
	unsigned long long moved[RTW_MON_AMPDU_CNT_NUM];
	unsigned int i;

	memset(&st, 0, sizeof(st));
	memset(&st0, 0, sizeof(st0));
	memset(&os, 0, sizeof(os));
	memset(&mo, 0, sizeof(mo));
	memset(cnt, 0, sizeof(cnt));
	memset(moved, 0, sizeof(moved));
	for (n = 0; n < 2000000; n++) {
		struct rtw_mon_ampdu_frame f;
		struct rtw_mon_ampdu_out o;
		struct old_out oo;
		enum rtw_mon_ampdu_class c, want;
		bool same;

		rnd_frame(&f);
		old_step(&os, &f, &oo);
		want = model_step(&mo, &f);
		c = rtw_mon_ampdu_step(&st, &f, true, &o);
		same = o.have_phy == oo.have_bw && o.in_ampdu == oo.in_ampdu && o.ref == oo.ampdu_ref &&
		       o.phy.bw == oo.bw && o.phy.signal == oo.signal && o.phy.chain_mask == oo.chain_mask &&
		       !memcmp(o.phy.chain_signal, oo.chain_signal, RTW_MON_AMPDU_CHAINS);
		if (!same) {
			CHECK(same, "frame %lu: the rule and the code it replaced differ (have %d/%d in %d/%d ref %u/%u bw %d/%d signal %d/%d)",
			      n, o.have_phy, oo.have_bw, o.in_ampdu, oo.in_ampdu, o.ref, oo.ampdu_ref, o.phy.bw, oo.bw, o.phy.signal, oo.signal);
			return;
		}
		if (c != want) {
			CHECK(c == want, "frame %lu: class %d, the counting rule stated on its own says %d", n, c, want);
			return;
		}
		/* the class says what the output shows */
		switch (c) {
		case RTW_MON_AMPDU_HEAD: same = o.have_phy && o.in_ampdu && f.physt; break;
		case RTW_MON_AMPDU_OWN: same = o.have_phy && !o.in_ampdu && f.physt; break;
		case RTW_MON_AMPDU_HIT: same = o.have_phy && o.in_ampdu && !f.physt && !f.crc_err; break;
		case RTW_MON_AMPDU_HIT_BAD: same = o.have_phy && o.in_ampdu && !f.physt && f.crc_err; break;
		case RTW_MON_AMPDU_ORPHAN_NEW:
		case RTW_MON_AMPDU_ORPHAN: same = !o.have_phy && !o.in_ampdu && f.paggr && !f.physt && !f.crc_err; break;
		case RTW_MON_AMPDU_NOBW: same = !o.have_phy && !o.in_ampdu && f.physt; break;
		case RTW_MON_AMPDU_SINGLE: same = !o.have_phy && !o.in_ampdu && !f.physt && !f.paggr; break;
		case RTW_MON_AMPDU_NONE: same = !o.have_phy && !o.in_ampdu && f.paggr && !f.physt && f.crc_err; break;
		default: same = false; break;
		}
		if (!same) {
			CHECK(same, "frame %lu: class %d does not say what the frame got (have %d in %d physt %d)", n, c, o.have_phy, o.in_ampdu, f.physt);
			return;
		}
		/* the default, on a state of its own: the same class and state, the frame's own fields or none */
		{
			struct rtw_mon_ampdu_out o0;
			enum rtw_mon_ampdu_class c0 = rtw_mon_ampdu_step(&st0, &f, false, &o0);
			bool own = f.physt && f.bw_known;

			same = c0 == c && o0.ref == o.ref && st0.valid == st.valid && st0.orphan == st.orphan && st0.ref == st.ref &&
			       st0.ch == st.ch && st0.rate == st.rate && st0.scrambler == st.scrambler && !memcmp(st0.ta, st.ta, sizeof(st.ta)) &&
			       phy_eq(&st0.phy, &st.phy) && o0.have_phy == own && o0.in_ampdu == (c == RTW_MON_AMPDU_HEAD) &&
			       (own ? phy_eq(&o0.phy, &f.phy) : phy_zero(&o0.phy));
			if (!same) {
				CHECK(same, "frame %lu: without reuse class %d (with: %d), have %d in %d, own %d", n, c0, c, o0.have_phy, o0.in_ampdu, own);
				return;
			}
		}
		cnt[c]++;
		for (i = 0; i < RTW_MON_AMPDU_CNT_NUM; i++)
			moved[i] += (rtw_mon_ampdu_counted(c) >> i) & 1;
	}
	/* the sequences must have exercised every class, or the comparison says little */
	for (i = 0; i <= RTW_MON_AMPDU_NONE; i++)
		CHECK(cnt[i] > 5000, "the random frames miss class %u (%lu of them)", i, cnt[i]);
	/* the counters, as the module moves them, against the classes seen */
	CHECK(moved[RTW_MON_AMPDU_CNT_HEAD] == cnt[RTW_MON_AMPDU_HEAD] && moved[RTW_MON_AMPDU_CNT_HIT] == cnt[RTW_MON_AMPDU_HIT] &&
	      moved[RTW_MON_AMPDU_CNT_ORPHAN] == cnt[RTW_MON_AMPDU_ORPHAN_NEW] + cnt[RTW_MON_AMPDU_ORPHAN] &&
	      moved[RTW_MON_AMPDU_CNT_ORPHAN_BURST] == cnt[RTW_MON_AMPDU_ORPHAN_NEW] &&
	      moved[RTW_MON_AMPDU_CNT_PHYST_NOBW] == cnt[RTW_MON_AMPDU_NOBW] &&
	      moved[RTW_MON_AMPDU_CNT_NOPHYST_SINGLE] == cnt[RTW_MON_AMPDU_SINGLE], "the counters do not add up to the classes");
}

int main(void)
{
	test_own_and_head();
	test_hit();
	test_no_reuse();
	test_miss();
	test_no_head();
	test_orphan_runs();
	test_bad_fcs();
	test_counted();
	test_against_the_old_code();
	if (failures) {
		printf("mon-ampdu-test: %d failure(s)\n", failures);
		return 1;
	}
	printf("mon-ampdu-test: the rule holds, and over 2000000 random frames it gives, with reuse, what the code it replaced gave, without it each frame's own fields or none, and counts the same either way\n");
	return 0;
}
