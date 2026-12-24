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
 *     only when transmitter, rate and scrambler seed all match, one case per
 *     single difference; the channel the path was on when it delivered the
 *     frame is no part of it (a channel change can come between a first MPDU
 *     and the MPDUs received with it), and with reuse a match takes the
 *     channel of its A-MPDU;
 *   - a match gets the values of the first MPDU only when the caller asks
 *     (reuse, the module parameter rtw_mon_ampdu_reuse); without it a frame
 *     gets what it measured itself or nothing, whatever came before it, and
 *     the classes, the counters and the state are the same either way;
 *   - any other frame gets none, and ends the A-MPDU before it: what follows
 *     it does not match either;
 *   - what became of each frame, which is what ethtool -S counts: a first
 *     MPDU, a match (not counted when its FCS is wrong), an orphan (an
 *     aggregated frame with a good FCS that got nothing) and whether it is
 *     the first of a run with one transmitter, rate and seed, and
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
		"another transmitter", "no transmitter address", "another rate",
		"another scrambler seed", "not aggregated",
	};
	static const enum rtw_mon_ampdu_class is[] = {
		RTW_MON_AMPDU_ORPHAN_NEW, RTW_MON_AMPDU_ORPHAN_NEW, RTW_MON_AMPDU_ORPHAN_NEW,
		RTW_MON_AMPDU_ORPHAN_NEW, RTW_MON_AMPDU_SINGLE,
	};
	unsigned int k;

	for (k = 0; k < ARRAY_SIZE(what); k++) {
		struct rtw_mon_ampdu st;
		struct rtw_mon_ampdu_out o;
		struct rtw_mon_ampdu_frame h = head(), f = follower(), g = follower();

		switch (k) {
		case 0: f.ta = TA_B; break;
		case 1: f.ta = NULL; break;
		case 2: f.rate = 0x2d; break;
		case 3: f.scrambler = 6; break;
		case 4: f.paggr = 0; break;
		}
		memset(&st, 0, sizeof(st));
		rtw_mon_ampdu_step(&st, &h, true, &o);
		CHECK(rtw_mon_ampdu_step(&st, &f, true, &o) == is[k], "%s: the frame is taken for one of the A-MPDU, or for another kind of frame", what[k]);
		CHECK(!o.have_phy && !o.in_ampdu && phy_zero(&o.phy) && o.ref == 1, "%s: the frame gets fields (have %d in %d)", what[k], o.have_phy, o.in_ampdu);
		CHECK(rtw_mon_ampdu_step(&st, &g, true, &o) == RTW_MON_AMPDU_ORPHAN_NEW && !o.have_phy, "%s: the A-MPDU goes on behind the frame that ended it", what[k]);
	}
}

/*
 * The channel of a frame is the one the path is on when it delivers it. A
 * channel change (a hopping capture) can come between a first MPDU and the
 * MPDUs received with it, which share its channel: it ends no A-MPDU and
 * splits no run of orphans, and with reuse a match takes the channel of its
 * A-MPDU's first MPDU.
 */
static void test_channel_change(void)
{
	struct rtw_mon_ampdu st;
	struct rtw_mon_ampdu_out o;
	struct rtw_mon_ampdu_frame h = head(), f = follower(), b;

	memset(&st, 0, sizeof(st));
	CHECK(rtw_mon_ampdu_step(&st, &h, true, &o) == RTW_MON_AMPDU_HEAD && o.ch == 36, "the first MPDU does not keep its own channel (%u)", o.ch);
	f.ch = 40;
	CHECK(rtw_mon_ampdu_step(&st, &f, true, &o) == RTW_MON_AMPDU_HIT && o.have_phy && o.in_ampdu && o.ref == 1 && o.ch == 36,
	      "a follower delivered after a channel change is no match, or does not get its A-MPDU's channel (have %d in %d ch %u)", o.have_phy, o.in_ampdu, o.ch);
	CHECK(rtw_mon_ampdu_step(&st, &f, false, &o) == RTW_MON_AMPDU_HIT && !o.have_phy && !o.in_ampdu && o.ch == 40,
	      "without reuse a follower delivered after a channel change is no match, or gets its A-MPDU's channel (ch %u)", o.ch);
	b = f;
	b.crc_err = 1;
	b.ta = TA_B;
	CHECK(rtw_mon_ampdu_step(&st, &b, true, &o) == RTW_MON_AMPDU_NONE && o.ch == 40, "a frame with an FCS error delivered after a channel change is counted, or is given a channel");
	CHECK(rtw_mon_ampdu_step(&st, &f, true, &o) == RTW_MON_AMPDU_HIT && o.ch == 36, "a frame with an FCS error delivered after a channel change ends the A-MPDU of its PPDU");

	/* a run of orphans */
	memset(&st, 0, sizeof(st));
	f = follower();
	CHECK(rtw_mon_ampdu_step(&st, &f, true, &o) == RTW_MON_AMPDU_ORPHAN_NEW && o.ch == 36, "the first orphan does not keep its own channel");
	f.ch = 40;
	CHECK(rtw_mon_ampdu_step(&st, &f, true, &o) == RTW_MON_AMPDU_ORPHAN && !o.have_phy && o.ch == 40,
	      "an orphan delivered after a channel change opens another run, or is given another channel (ch %u)", o.ch);
}

/*
 * A first MPDU whose PHY status gave no bandwidth is a first MPDU all the
 * same: it opens its A-MPDU (a reference, the mark), and the MPDUs behind it
 * are its matches, not orphans. It and they go without bandwidth and signal.
 */
/*
 * The channel a frame is described with: the one its USB transfer completed
 * on, whatever the path is on at the delivery; the channel of the delivery
 * only for a transfer nobody noted a channel for.
 */
static void test_transfer_channel(void)
{
	static const u8 chs[] = { 1, 6, 13, 14, 36, 100, 165, 177, 255 };
	unsigned int i, j;

	for (i = 0; i < ARRAY_SIZE(chs); i++) {
		for (j = 0; j < ARRAY_SIZE(chs); j++) {
			u8 x = chs[i], n = chs[j];

			CHECK(rtw_mon_rx_ch(x, n) == x, "a transfer completed on channel %u, delivered on %u: described with %u", x, n,
			      rtw_mon_rx_ch(x, n));
			CHECK(rtw_mon_rx_ch_moved(x, n) == (x != n), "a transfer completed on channel %u, delivered on %u: %s", x, n,
			      x != n ? "not counted as moved" : "counted as moved");
		}
		CHECK(rtw_mon_rx_ch(0, chs[i]) == chs[i], "a transfer without a channel, delivered on %u: described with %u", chs[i],
		      rtw_mon_rx_ch(0, chs[i]));
		CHECK(!rtw_mon_rx_ch_moved(0, chs[i]), "a transfer without a channel, delivered on %u, is counted as moved", chs[i]);
	}
}

/*
 * A hop between the completion of a transfer and the delivery of its frames:
 * the first MPDU and the MPDUs behind it are described with the channel they
 * were received on, so the A-MPDU and its match keep it, with or without
 * reuse, and the frames of the transfer after the hop get the new one.
 */
static void test_hop_inside_a_transfer(void)
{
	struct rtw_mon_ampdu st;
	struct rtw_mon_ampdu_out o;
	struct rtw_mon_ampdu_frame h = head(), f = follower();

	memset(&st, 0, sizeof(st));
	/* the transfer completed on 36; the path is on 40 by the time its frames are delivered */
	h.ch = rtw_mon_rx_ch(36, 40);
	f.ch = rtw_mon_rx_ch(36, 40);
	CHECK(rtw_mon_ampdu_step(&st, &h, false, &o) == RTW_MON_AMPDU_HEAD && o.ch == 36,
	      "a first MPDU delivered after a hop is labeled with channel %u, not the one it was received on", o.ch);
	CHECK(rtw_mon_ampdu_step(&st, &f, false, &o) == RTW_MON_AMPDU_HIT && o.ch == 36,
	      "an MPDU behind it, of the same transfer, is labeled with channel %u", o.ch);
	/* the next transfer completed on 40 */
	h.ch = rtw_mon_rx_ch(40, 40);
	h.scrambler = 9;
	CHECK(rtw_mon_ampdu_step(&st, &h, false, &o) == RTW_MON_AMPDU_HEAD && o.ch == 40,
	      "a first MPDU of the transfer after the hop is labeled with channel %u", o.ch);
}

static void test_nobw_head(void)
{
	struct rtw_mon_ampdu st;
	struct rtw_mon_ampdu_out o;
	struct rtw_mon_ampdu_frame h = head(), n = head(), f = follower();

	n.bw_known = 0;
	memset(&n.phy, 0, sizeof(n.phy));
	memset(&st, 0, sizeof(st));
	CHECK(rtw_mon_ampdu_step(&st, &n, true, &o) == RTW_MON_AMPDU_HEAD_NOBW && !o.have_phy && o.in_ampdu && phy_zero(&o.phy) && o.ref == 1,
	      "a first MPDU without a bandwidth opens no A-MPDU, or gets fields (have %d in %d ref %u)", o.have_phy, o.in_ampdu, o.ref);
	CHECK(rtw_mon_ampdu_step(&st, &f, true, &o) == RTW_MON_AMPDU_HIT && !o.have_phy && o.in_ampdu && phy_zero(&o.phy) && o.ref == 1,
	      "a follower of a first MPDU without a bandwidth is no match, or gets fields (have %d in %d ref %u)", o.have_phy, o.in_ampdu, o.ref);
	CHECK(rtw_mon_ampdu_step(&st, &f, false, &o) == RTW_MON_AMPDU_HIT && !o.have_phy && !o.in_ampdu,
	      "without reuse a follower of a first MPDU without a bandwidth is no match, or is marked");

	/* behind an A-MPDU whose first MPDU had a bandwidth: a new A-MPDU, and none of the old one's fields */
	memset(&st, 0, sizeof(st));
	rtw_mon_ampdu_step(&st, &h, true, &o);
	CHECK(rtw_mon_ampdu_step(&st, &n, true, &o) == RTW_MON_AMPDU_HEAD_NOBW && o.ref == 2, "a first MPDU without a bandwidth gets no new reference (%u)", o.ref);
	CHECK(rtw_mon_ampdu_step(&st, &f, true, &o) == RTW_MON_AMPDU_HIT && !o.have_phy && phy_zero(&o.phy) && o.ref == 2,
	      "a follower of a first MPDU without a bandwidth gets the fields of the A-MPDU before it");
	/* and the next first MPDU with a bandwidth gives its followers its fields again */
	CHECK(rtw_mon_ampdu_step(&st, &h, true, &o) == RTW_MON_AMPDU_HEAD && o.ref == 3, "a first MPDU behind one without a bandwidth opens no A-MPDU");
	CHECK(rtw_mon_ampdu_step(&st, &f, true, &o) == RTW_MON_AMPDU_HIT && o.have_phy && phy_eq(&o.phy, &h.phy), "the fields do not come back with a first MPDU that has them");
	/* dropped after the step: the capture holds no first MPDU of its followers */
	rtw_mon_ampdu_undelivered(&st, rtw_mon_ampdu_step(&st, &n, true, &o));
	CHECK(rtw_mon_ampdu_step(&st, &f, true, &o) == RTW_MON_AMPDU_ORPHAN_NEW, "a dropped first MPDU without a bandwidth leaves its A-MPDU open");

	/* one that is not aggregated, or has no transmitter address, opens nothing: what follows is orphaned */
	memset(&st, 0, sizeof(st));
	n.paggr = 0;
	CHECK(rtw_mon_ampdu_step(&st, &n, true, &o) == RTW_MON_AMPDU_NOBW && !o.have_phy && !o.in_ampdu, "a frame without a bandwidth that is not aggregated opens an A-MPDU");
	CHECK(rtw_mon_ampdu_step(&st, &f, true, &o) == RTW_MON_AMPDU_ORPHAN_NEW, "a follower behind a frame without a bandwidth that opened nothing is a match");
	n.paggr = 1;
	n.ta = NULL;
	CHECK(rtw_mon_ampdu_step(&st, &n, true, &o) == RTW_MON_AMPDU_NOBW && !o.in_ampdu, "a frame without a bandwidth and without a transmitter opens an A-MPDU");
	CHECK(rtw_mon_ampdu_step(&st, &f, true, &o) == RTW_MON_AMPDU_ORPHAN_NEW, "a frame without a bandwidth and without a transmitter does not end the run of orphans before it");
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
		"another transmitter", "another rate", "another scrambler seed",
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
		case 1: g.rate = 0x2d; break;
		case 2: g.scrambler = 10; break;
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

	/*
	 * One that matches nothing is no orphan. Its bytes prove nothing: on
	 * the PPDU of the A-MPDU before it (its RX descriptor's rate and seed)
	 * it does not end that A-MPDU, whatever its address 2 says.
	 */
	x = b;
	x.ta = TA_B;
	CHECK(rtw_mon_ampdu_step(&st, &x, true, &o) == RTW_MON_AMPDU_NONE && !o.have_phy && !o.in_ampdu, "a frame with an FCS error that matches nothing is counted as an orphan, or gets fields");
	CHECK(rtw_mon_ampdu_step(&st, &f, true, &o) == RTW_MON_AMPDU_HIT && o.have_phy && o.in_ampdu && phy_eq(&o.phy, &h.phy) && o.ref == 1,
	      "a frame with an FCS error whose address 2 differs ends the A-MPDU of its PPDU");
	x.ta = NULL;
	CHECK(rtw_mon_ampdu_step(&st, &x, true, &o) == RTW_MON_AMPDU_NONE && !o.have_phy, "a frame with an FCS error without a transmitter address is counted, or gets fields");
	CHECK(rtw_mon_ampdu_step(&st, &f, true, &o) == RTW_MON_AMPDU_HIT && o.have_phy && o.in_ampdu,
	      "a frame with an FCS error that names no transmitter ends the A-MPDU of its PPDU");
	/* what its descriptor says of the PPDU does count: another rate or seed began a new PPDU */
	{
		static const char *const what[] = { "another rate", "another scrambler seed" };
		unsigned int k;

		for (k = 0; k < ARRAY_SIZE(what); k++) {
			struct rtw_mon_ampdu_frame g = head();

			memset(&st, 0, sizeof(st));
			rtw_mon_ampdu_step(&st, &g, true, &o);
			x = follower();
			x.crc_err = 1;
			switch (k) {
			case 0: x.rate = 0x2d; break;
			default: x.scrambler = 6; break;
			}
			CHECK(rtw_mon_ampdu_step(&st, &x, true, &o) == RTW_MON_AMPDU_NONE && !o.have_phy, "%s: a frame with an FCS error is counted, or gets fields", what[k]);
			CHECK(rtw_mon_ampdu_step(&st, &f, true, &o) == RTW_MON_AMPDU_ORPHAN_NEW && !o.have_phy,
			      "%s: the A-MPDU goes on behind a frame with an FCS error of a new PPDU", what[k]);
		}
	}
	/* between two orphans of one PPDU it ends nothing either; of a new PPDU it ends their run */
	memset(&st, 0, sizeof(st));
	x = b;
	x.ta = TA_B;
	CHECK(rtw_mon_ampdu_step(&st, &f, true, &o) == RTW_MON_AMPDU_ORPHAN_NEW, "a follower without a first MPDU is no orphan");
	CHECK(rtw_mon_ampdu_step(&st, &x, true, &o) == RTW_MON_AMPDU_NONE, "a frame with an FCS error between two orphans is an orphan");
	CHECK(rtw_mon_ampdu_step(&st, &f, true, &o) == RTW_MON_AMPDU_ORPHAN, "a frame with an FCS error ends the run of orphans of its PPDU");
	x.scrambler = 6;
	CHECK(rtw_mon_ampdu_step(&st, &x, true, &o) == RTW_MON_AMPDU_NONE, "a frame with an FCS error of a new PPDU is an orphan");
	CHECK(rtw_mon_ampdu_step(&st, &f, true, &o) == RTW_MON_AMPDU_ORPHAN_NEW, "a run of orphans goes on across a frame with an FCS error of a new PPDU");
	/* and its key is not taken for a run's */
	x.scrambler = 9;
	memset(&st, 0, sizeof(st));
	rtw_mon_ampdu_step(&st, &x, true, &o);
	x.crc_err = 0;
	CHECK(rtw_mon_ampdu_step(&st, &x, true, &o) == RTW_MON_AMPDU_ORPHAN_NEW, "a frame with an FCS error opened a run of orphans");
}

/*
 * A first MPDU with an FCS error: its PHY status is the PPDU's, its address 2
 * is not proven. The A-MPDU it opens is counted once, as a first MPDU, and
 * never once more as a run of orphans.
 */
static void test_unproven_head(void)
{
	struct rtw_mon_ampdu st;
	struct rtw_mon_ampdu_out o;
	struct rtw_mon_ampdu_frame h = head(), f = follower(), x;
	unsigned int k;

	/*
	 * The address damaged into another one, or into none (the frame control
	 * no longer names one), behind a good A-MPDU of the followers' key.
	 */
	for (k = 0; k < 2; k++) {
		memset(&st, 0, sizeof(st));
		x = head();
		rtw_mon_ampdu_step(&st, &x, true, &o);
		h.crc_err = 1;
		h.ta = k ? NULL : TA_B;
		CHECK(rtw_mon_ampdu_step(&st, &h, true, &o) == RTW_MON_AMPDU_HEAD && o.have_phy && o.in_ampdu && o.ref == 2,
		      "a first MPDU with an FCS error and %s address 2 opens no A-MPDU", k ? "no" : "a damaged");
		CHECK(rtw_mon_ampdu_step(&st, &f, true, &o) == RTW_MON_AMPDU_UNPROVEN && !o.have_phy && !o.in_ampdu && phy_zero(&o.phy),
		      "%s: a good follower of a first MPDU whose address is not proven is a match or an orphan, or gets fields", k ? "no address" : "damaged");
		CHECK(rtw_mon_ampdu_step(&st, &f, true, &o) == RTW_MON_AMPDU_UNPROVEN && !o.have_phy,
		      "%s: the second good follower of that first MPDU is a match or an orphan", k ? "no address" : "damaged");
		x = f;
		x.crc_err = 1;
		CHECK(rtw_mon_ampdu_step(&st, &x, true, &o) == RTW_MON_AMPDU_NONE && !o.have_phy, "%s: a bad follower is counted, or gets fields", k ? "no address" : "damaged");
		CHECK(rtw_mon_ampdu_step(&st, &f, true, &o) == RTW_MON_AMPDU_UNPROVEN, "%s: a bad follower ends the A-MPDU of its PPDU", k ? "no address" : "damaged");
		/* a frame of another PPDU ends it: the first MPDU of that one did not arrive */
		x = f;
		x.scrambler = 6;
		CHECK(rtw_mon_ampdu_step(&st, &x, true, &o) == RTW_MON_AMPDU_ORPHAN_NEW, "%s: a frame of a new PPDU is taken for one of the A-MPDU before it", k ? "no address" : "damaged");
	}
	CHECK(!(rtw_mon_ampdu_counted(RTW_MON_AMPDU_UNPROVEN) & ((1u << RTW_MON_AMPDU_CNT_ORPHAN_BURST) | (1u << RTW_MON_AMPDU_CNT_ORPHAN))),
	      "a follower of a first MPDU that arrived is counted as an orphan");

	/* the address intact: the first good follower that carries it proves it, and the A-MPDU goes on as any other */
	memset(&st, 0, sizeof(st));
	h.ta = TA_A;
	CHECK(rtw_mon_ampdu_step(&st, &h, true, &o) == RTW_MON_AMPDU_HEAD, "a first MPDU with an FCS error opens no A-MPDU");
	CHECK(rtw_mon_ampdu_step(&st, &f, true, &o) == RTW_MON_AMPDU_HIT && o.have_phy && o.in_ampdu && phy_eq(&o.phy, &h.phy) && o.ref == 1,
	      "a follower with the address of a first MPDU with an FCS error does not match it");
	x = f;
	x.ta = TA_B;
	CHECK(rtw_mon_ampdu_step(&st, &x, true, &o) == RTW_MON_AMPDU_ORPHAN_NEW && !o.have_phy,
	      "a good follower of another transmitter behind a match is taken for one of the A-MPDU: the match did not prove the address");
	/* proven by a bad follower with the same address too: two frames damaged into one address are not a thing */
	memset(&st, 0, sizeof(st));
	rtw_mon_ampdu_step(&st, &h, true, &o);
	x = f;
	x.crc_err = 1;
	CHECK(rtw_mon_ampdu_step(&st, &x, true, &o) == RTW_MON_AMPDU_HIT_BAD && o.have_phy, "a bad follower with the address of a bad first MPDU does not match it");
	x = f;
	x.ta = TA_B;
	CHECK(rtw_mon_ampdu_step(&st, &x, true, &o) == RTW_MON_AMPDU_ORPHAN_NEW, "a bad match did not prove the address of the first MPDU");
	/* a good first MPDU after it proves its own */
	memset(&st, 0, sizeof(st));
	h.ta = TA_B;
	rtw_mon_ampdu_step(&st, &h, true, &o);
	h.crc_err = 0;
	h.ta = TA_A;
	rtw_mon_ampdu_step(&st, &h, true, &o);
	x = f;
	x.ta = TA_B;
	CHECK(rtw_mon_ampdu_step(&st, &x, true, &o) == RTW_MON_AMPDU_ORPHAN_NEW, "a good first MPDU keeps the doubt of the bad one before it");
}

/*
 * A monitor session (a mode change, down and up, a reset of the driver's
 * state) begins with no A-MPDU and no run of orphans: a frame of the new one
 * never matches the last first MPDU of the one before.
 */
static void test_session(void)
{
	struct rtw_mon_ampdu st;
	struct rtw_mon_ampdu_out o;
	struct rtw_mon_ampdu_frame h = head(), f = follower();

	memset(&st, 0, sizeof(st));
	rtw_mon_ampdu_begin(&st, 0);
	rtw_mon_ampdu_step(&st, &h, true, &o);
	rtw_mon_ampdu_begin(&st, 0);
	CHECK(rtw_mon_ampdu_step(&st, &f, true, &o) == RTW_MON_AMPDU_HIT && o.have_phy, "the A-MPDU ends inside one session");
	rtw_mon_ampdu_begin(&st, 1);
	CHECK(rtw_mon_ampdu_step(&st, &f, true, &o) == RTW_MON_AMPDU_ORPHAN_NEW && !o.have_phy && !o.in_ampdu,
	      "the first frame of a session matches the first MPDU of the session before");
	rtw_mon_ampdu_begin(&st, 1);
	CHECK(rtw_mon_ampdu_step(&st, &f, true, &o) == RTW_MON_AMPDU_ORPHAN, "the run of orphans ends inside one session");
	rtw_mon_ampdu_begin(&st, 2);
	CHECK(rtw_mon_ampdu_step(&st, &f, true, &o) == RTW_MON_AMPDU_ORPHAN_NEW, "a run of orphans goes on into the next session");
	/* a first MPDU whose address is not proven, too */
	h.crc_err = 1;
	h.ta = TA_B;
	rtw_mon_ampdu_step(&st, &h, true, &o);
	rtw_mon_ampdu_begin(&st, 3);
	CHECK(rtw_mon_ampdu_step(&st, &f, true, &o) == RTW_MON_AMPDU_ORPHAN_NEW, "a first MPDU with an FCS error goes on into the next session");
	/* the reference goes on: a capture over two sessions holds no two A-MPDUs of one reference */
	h = head();
	CHECK(rtw_mon_ampdu_step(&st, &h, true, &o) == RTW_MON_AMPDU_HEAD && o.ref == 3, "a new session gives an A-MPDU an old reference (%u)", o.ref);
	/* a session number that wrapped around is still another one */
	rtw_mon_ampdu_begin(&st, 0);
	CHECK(rtw_mon_ampdu_step(&st, &f, true, &o) == RTW_MON_AMPDU_ORPHAN_NEW, "session 0 after session 3 is taken for the same");
}

/*
 * A frame taken through the rule and then not delivered (no memory for its
 * radiotap header, the adapter stopping): the capture does not hold it.
 */
static void test_undelivered(void)
{
	struct rtw_mon_ampdu st;
	struct rtw_mon_ampdu_out o;
	struct rtw_mon_ampdu_frame h = head(), f = follower(), g;
	enum rtw_mon_ampdu_class c;

	/* a first MPDU: its followers are orphans, of an A-MPDU whose first MPDU the capture does not hold */
	memset(&st, 0, sizeof(st));
	c = rtw_mon_ampdu_step(&st, &h, true, &o);
	rtw_mon_ampdu_undelivered(&st, c);
	CHECK(rtw_mon_ampdu_step(&st, &f, true, &o) == RTW_MON_AMPDU_ORPHAN_NEW && !o.have_phy && !o.in_ampdu,
	      "a follower of a first MPDU that was not delivered matches it");
	CHECK(rtw_mon_ampdu_step(&st, &f, true, &o) == RTW_MON_AMPDU_ORPHAN, "the followers of a first MPDU that was not delivered are not one run");
	/* one whose FCS failed too */
	memset(&st, 0, sizeof(st));
	g = h;
	g.crc_err = 1;
	g.ta = TA_B;
	c = rtw_mon_ampdu_step(&st, &g, true, &o);
	rtw_mon_ampdu_undelivered(&st, c);
	CHECK(rtw_mon_ampdu_step(&st, &f, true, &o) == RTW_MON_AMPDU_ORPHAN_NEW, "a follower of a bad first MPDU that was not delivered is not an orphan");
	/* the first orphan of a run: the next one opens the run */
	memset(&st, 0, sizeof(st));
	c = rtw_mon_ampdu_step(&st, &f, true, &o);
	rtw_mon_ampdu_undelivered(&st, c);
	CHECK(rtw_mon_ampdu_step(&st, &f, true, &o) == RTW_MON_AMPDU_ORPHAN_NEW, "a run of orphans whose first was not delivered is not counted as one");
	/* a match, and a further orphan of a run: nothing changes */
	memset(&st, 0, sizeof(st));
	rtw_mon_ampdu_step(&st, &h, true, &o);
	c = rtw_mon_ampdu_step(&st, &f, true, &o);
	rtw_mon_ampdu_undelivered(&st, c);
	CHECK(rtw_mon_ampdu_step(&st, &f, true, &o) == RTW_MON_AMPDU_HIT && o.have_phy && o.in_ampdu, "a match that was not delivered ends its A-MPDU");
	memset(&st, 0, sizeof(st));
	rtw_mon_ampdu_step(&st, &f, true, &o);
	c = rtw_mon_ampdu_step(&st, &f, true, &o);
	rtw_mon_ampdu_undelivered(&st, c);
	CHECK(rtw_mon_ampdu_step(&st, &f, true, &o) == RTW_MON_AMPDU_ORPHAN, "an orphan that was not delivered ends its run");
	/* what a frame proved of the air stands: one that ended an A-MPDU ended it */
	memset(&st, 0, sizeof(st));
	rtw_mon_ampdu_step(&st, &h, true, &o);
	g = head();
	g.bw_known = 0;
	c = rtw_mon_ampdu_step(&st, &g, true, &o);
	rtw_mon_ampdu_undelivered(&st, c);
	CHECK(rtw_mon_ampdu_step(&st, &f, true, &o) == RTW_MON_AMPDU_ORPHAN_NEW, "a frame that was not delivered did not end the A-MPDU before it");
}

/* which counters each class moves */
/*
 * Two interfaces take the monitor frames of one adapter: its own and an added
 * monitor vif, each with its own flag for frames with an FCS error. Each has
 * a state of its own that sees every frame and holds what its own capture
 * holds: a first MPDU it did not take opens nothing for it.
 */
static void test_interfaces(void)
{
	enum { IF = RTW_MON_AMPDU_IF, VIF = RTW_MON_AMPDU_VIF };
	const unsigned int to_if = 1u << IF, to_vif = 1u << VIF, both = to_if | to_vif;
	struct rtw_mon_ampdu st[RTW_MON_AMPDU_IFS];
	struct rtw_mon_ampdu_out o[RTW_MON_AMPDU_IFS];
	enum rtw_mon_ampdu_class c[RTW_MON_AMPDU_IFS];
	struct rtw_mon_ampdu_frame h = head(), f = follower();
	unsigned int k;

	CHECK(RTW_MON_AMPDU_IFS == 2 && IF != VIF, "two interfaces, each with its own index");

	/* a first MPDU with an FCS error that only one interface asked for, from either side */
	for (k = 0; k < 2; k++) {
		unsigned int took = k ? IF : VIF, other = k ? VIF : IF;

		memset(st, 0, sizeof(st));
		h = head();
		h.crc_err = 1;
		rtw_mon_ampdu_step_all(st, 0, &h, 1u << took, true, o, c);
		CHECK(c[took] == RTW_MON_AMPDU_HEAD && c[other] == RTW_MON_AMPDU_HEAD && o[took].ref == 1 && o[other].ref == 1,
		      "%u: a first MPDU is not one on both states, or not with one reference (%d %d, %u %u)", k, c[took], c[other], o[took].ref, o[other].ref);
		rtw_mon_ampdu_step_all(st, 0, &f, both, true, o, c);
		CHECK(c[took] == RTW_MON_AMPDU_HIT && o[took].have_phy && o[took].in_ampdu && o[took].ref == 1,
		      "%u: the interface that took the first MPDU does not match its follower (%d)", k, c[took]);
		CHECK(c[other] == RTW_MON_AMPDU_ORPHAN_NEW && !o[other].have_phy && !o[other].in_ampdu,
		      "%u: the interface that did not take the first MPDU matches its follower (%d, in %d)", k, c[other], o[other].in_ampdu);
		CHECK(!rtw_mon_ampdu_out_eq(&o[IF], &o[VIF]), "%u: the two interfaces' headers are taken for one", k);
		rtw_mon_ampdu_step_all(st, 0, &f, both, true, o, c);
		CHECK(c[took] == RTW_MON_AMPDU_HIT && c[other] == RTW_MON_AMPDU_ORPHAN, "%u: the second follower (%d %d)", k, c[took], c[other]);
		/* a good first MPDU both take puts them in step again */
		h.crc_err = 0;
		rtw_mon_ampdu_step_all(st, 0, &h, both, true, o, c);
		CHECK(c[IF] == RTW_MON_AMPDU_HEAD && c[VIF] == RTW_MON_AMPDU_HEAD && o[IF].ref == 2 && rtw_mon_ampdu_out_eq(&o[IF], &o[VIF]),
		      "%u: a first MPDU both took gives them different headers", k);
		rtw_mon_ampdu_step_all(st, 0, &f, both, true, o, c);
		CHECK(c[IF] == RTW_MON_AMPDU_HIT && c[VIF] == RTW_MON_AMPDU_HIT && rtw_mon_ampdu_out_eq(&o[IF], &o[VIF]),
		      "%u: a follower both took gives them different headers", k);
	}

	/* a frame with an FCS error of the open A-MPDU's PPDU that one interface does not take ends nothing for it */
	memset(st, 0, sizeof(st));
	h = head();
	rtw_mon_ampdu_step_all(st, 0, &h, both, true, o, c);
	f.crc_err = 1;
	f.ta = TA_B;
	rtw_mon_ampdu_step_all(st, 0, &f, to_vif, true, o, c);
	CHECK(c[IF] == RTW_MON_AMPDU_NONE && c[VIF] == RTW_MON_AMPDU_NONE, "a frame with an FCS error matched (%d %d)", c[IF], c[VIF]);
	f = follower();
	rtw_mon_ampdu_step_all(st, 0, &f, both, true, o, c);
	CHECK(c[IF] == RTW_MON_AMPDU_HIT && c[VIF] == RTW_MON_AMPDU_HIT, "a frame with an FCS error one interface did not take ended its A-MPDU (%d %d)", c[IF], c[VIF]);
	/* and one of a new PPDU ends it for both */
	f.crc_err = 1;
	f.scrambler = 6;
	rtw_mon_ampdu_step_all(st, 0, &f, to_vif, true, o, c);
	f = follower();
	rtw_mon_ampdu_step_all(st, 0, &f, both, true, o, c);
	CHECK(c[IF] == RTW_MON_AMPDU_ORPHAN_NEW && c[VIF] == RTW_MON_AMPDU_ORPHAN_NEW,
	      "a frame with an FCS error of a new PPDU one interface did not take did not end its A-MPDU (%d %d)", c[IF], c[VIF]);

	/* a vif that comes up inside an A-MPDU holds no first MPDU of it; no session boundary is needed for that */
	memset(st, 0, sizeof(st));
	f = follower();
	rtw_mon_ampdu_step_all(st, 0, &h, to_if, true, o, c);
	rtw_mon_ampdu_step_all(st, 0, &f, to_if, true, o, c);
	rtw_mon_ampdu_step_all(st, 0, &f, both, true, o, c);
	CHECK(c[IF] == RTW_MON_AMPDU_HIT && c[VIF] == RTW_MON_AMPDU_ORPHAN_NEW && !o[VIF].in_ampdu,
	      "a vif that came up inside an A-MPDU matches its follower (%d %d)", c[IF], c[VIF]);
	/* and one that went down and came back finds no A-MPDU of before */
	rtw_mon_ampdu_step_all(st, 0, &h, both, true, o, c);
	rtw_mon_ampdu_step_all(st, 0, &f, to_if, true, o, c);
	rtw_mon_ampdu_step_all(st, 0, &h, to_if, true, o, c);
	rtw_mon_ampdu_step_all(st, 0, &f, both, true, o, c);
	CHECK(c[IF] == RTW_MON_AMPDU_HIT && c[VIF] == RTW_MON_AMPDU_ORPHAN_NEW, "a vif that was down matches an A-MPDU it did not see begin (%d %d)", c[IF], c[VIF]);

	/* a new session begins both states */
	memset(st, 0, sizeof(st));
	rtw_mon_ampdu_step_all(st, 0, &h, both, true, o, c);
	rtw_mon_ampdu_step_all(st, 1, &f, both, true, o, c);
	CHECK(c[IF] == RTW_MON_AMPDU_ORPHAN_NEW && c[VIF] == RTW_MON_AMPDU_ORPHAN_NEW, "a new session finds an A-MPDU of the one before (%d %d)", c[IF], c[VIF]);

	/* the headers differ by what the rule gives, each field */
	for (k = 0; k < 9; k++) {
		struct rtw_mon_ampdu_out a, b;

		memset(&a, 0, sizeof(a));
		a.have_phy = 1;
		a.in_ampdu = 1;
		a.phy = head().phy;
		a.ref = 7;
		a.ch = 36;
		b = a;
		CHECK(rtw_mon_ampdu_out_eq(&a, &b), "two equal headers differ");
		switch (k) {
		case 0: b.have_phy = 0; break;
		case 1: b.in_ampdu = 0; break;
		case 2: b.ref = 8; break;
		case 3: b.ch = 40; break;
		case 4: b.phy.bw = 1; break;
		case 5: b.phy.signal = -41; break;
		case 6: b.phy.chain_mask = 0x1; break;
		case 7: b.phy.chain_signal[2] = -46; break;
		default: b.phy.chain_signal[3] = -50; break;
		}
		CHECK(!rtw_mon_ampdu_out_eq(&a, &b), "field %u: two headers that differ are taken for one", k);
	}
}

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
		{ RTW_MON_AMPDU_UNPROVEN, 0, "a good follower of a first MPDU whose address is not proven" },
		{ RTW_MON_AMPDU_HEAD_NOBW, (1u << RTW_MON_AMPDU_CNT_HEAD) | (1u << RTW_MON_AMPDU_CNT_PHYST_NOBW), "a first MPDU whose PHY status gave no bandwidth" },
	};
	unsigned int i, seen = 0;

	CHECK(ARRAY_SIZE(t) == RTW_MON_AMPDU_HEAD_NOBW + 1, "a class is missing from the table");
	for (i = 0; i < ARRAY_SIZE(t); i++) {
		CHECK((unsigned int)t[i].c == i, "the table is not in the order of the classes");
		CHECK(rtw_mon_ampdu_counted(t[i].c) == t[i].want, "%s moves counters 0x%x, want 0x%x", t[i].name, rtw_mon_ampdu_counted(t[i].c), t[i].want);
		seen |= t[i].want;
	}
	CHECK(seen == (1u << RTW_MON_AMPDU_CNT_NUM) - 1, "a counter no class moves, or one beyond the last (0x%x)", seen);
	/* the counters whose rows a debug build only has (rtw_ethtool_stats.h): a build without them does not move them */
	CHECK(RTW_MON_AMPDU_CNT_DEBUG == ((1u << RTW_MON_AMPDU_CNT_PHYST_NOBW) | (1u << RTW_MON_AMPDU_CNT_NOPHYST_SINGLE)),
	      "the counters of the debug build are 0x%x", RTW_MON_AMPDU_CNT_DEBUG);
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
	bool unproven;	/* the open A-MPDU's first MPDU had an FCS error, and no match proved its address yet */
	bool ampdu_phy;	/* the open A-MPDU's first MPDU's PHY status gave a bandwidth */
};

static bool model_same(const struct model_key *k, const struct rtw_mon_ampdu_frame *f)
{
	return k->open && f->ta && k->rate == f->rate && k->scrambler == f->scrambler && !memcmp(k->ta, f->ta, 6);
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

/* the PPDU, as the RX descriptor names it */
static bool model_ppdu(const struct model_key *k, const struct rtw_mon_ampdu_frame *f)
{
	return k->rate == f->rate && k->scrambler == f->scrambler;
}

static enum rtw_mon_ampdu_class model_step(struct model *m, const struct rtw_mon_ampdu_frame *f)
{
	enum rtw_mon_ampdu_class c;

	if (f->physt) {
		/* a frame with a PHY status: its own A-MPDU at most, with or without a bandwidth, and the end of any run */
		m->run.open = false;
		/* one with an FCS error opens its A-MPDU whatever its address says; a match proves the address */
		model_take(&m->ampdu, f, f->paggr && (f->ta || f->crc_err));
		if (!f->ta)
			memset(m->ampdu.ta, 0, sizeof(m->ampdu.ta));
		m->unproven = f->crc_err;
		m->ampdu_phy = f->bw_known;
		if (m->ampdu.open)
			return f->bw_known ? RTW_MON_AMPDU_HEAD : RTW_MON_AMPDU_HEAD_NOBW;
		return f->bw_known ? RTW_MON_AMPDU_OWN : RTW_MON_AMPDU_NOBW;
	}
	if (!f->paggr) {
		m->ampdu.open = false;
		m->run.open = false;
		return RTW_MON_AMPDU_SINGLE;
	}
	if (model_same(&m->ampdu, f)) {
		m->unproven = false;
		return f->crc_err ? RTW_MON_AMPDU_HIT_BAD : RTW_MON_AMPDU_HIT;
	}
	/* of the open A-MPDU's PPDU, and unmatched only by bytes nothing proves: it ends nothing and is no orphan */
	if (m->ampdu.open && model_ppdu(&m->ampdu, f) && (f->crc_err || m->unproven))
		return f->crc_err ? RTW_MON_AMPDU_NONE : RTW_MON_AMPDU_UNPROVEN;
	m->ampdu.open = false;
	if (f->crc_err) {
		/* a new PPDU, as its descriptor says, ends a run */
		if (!model_ppdu(&m->run, f))
			m->run.open = false;
		return RTW_MON_AMPDU_NONE;
	}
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
 * are frequent: two transmitters or none, two rates and seeds, and with
 * @fcs_errors two channels (the code the rule replaced took a channel change
 * for the end of an A-MPDU, and is compared on one channel only).
 */
static void rnd_frame(struct rtw_mon_ampdu_frame *f, bool fcs_errors)
{
	u32 r = rnd(), i;

	memset(f, 0, sizeof(*f));
	f->physt = (r & 3) == 0;
	/* the code the rule replaced opened no A-MPDU without a bandwidth: compared with it on frames that have one */
	f->bw_known = !fcs_errors || ((r >> 2) & 7) != 0;
	f->paggr = ((r >> 5) & 7) != 0;
	f->crc_err = fcs_errors && ((r >> 20) & 7) == 0;
	switch ((r >> 8) & 7) {
	case 0: f->ta = NULL; break;
	case 1: case 2: f->ta = TA_B; break;
	default: f->ta = TA_A; break;
	}
	f->ch = (fcs_errors && ((r >> 11) & 7) == 0) ? 40 : 36;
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

#define RND_CLASSES	(RTW_MON_AMPDU_HEAD_NOBW + 1)

/*
 * Random frames through the rule, against the model and against the default
 * on a state of its own; without FCS errors also against the code the rule
 * replaced, which took the bytes of a frame with an FCS error for proof that
 * the A-MPDU before it had ended (the rule no longer does).
 */
static void test_random(bool fcs_errors, unsigned long cnt[RND_CLASSES])
{
	struct rtw_mon_ampdu st, st0;
	struct old_state os;
	struct model mo;
	unsigned long n, seen[RND_CLASSES];
	unsigned long long moved[RTW_MON_AMPDU_CNT_NUM];
	unsigned int i;
	u32 session = 0;

	memset(&st, 0, sizeof(st));
	memset(&st0, 0, sizeof(st0));
	memset(&os, 0, sizeof(os));
	memset(&mo, 0, sizeof(mo));
	memset(seen, 0, sizeof(seen));
	memset(moved, 0, sizeof(moved));
	for (n = 0; n < 2000000; n++) {
		struct rtw_mon_ampdu_frame f;
		struct rtw_mon_ampdu_out o;
		struct old_out oo;
		enum rtw_mon_ampdu_class c, want;
		bool same;

		rnd_frame(&f, fcs_errors);
		/* with FCS errors also new sessions, which the code the rule replaced did not know */
		if (fcs_errors && (rnd() & 63) == 0) {
			session++;
			mo.ampdu.open = false;
			mo.run.open = false;
		}
		rtw_mon_ampdu_begin(&st, session);
		rtw_mon_ampdu_begin(&st0, session);
		old_step(&os, &f, &oo);
		want = model_step(&mo, &f);
		c = rtw_mon_ampdu_step(&st, &f, true, &o);
		same = o.have_phy == oo.have_bw && o.in_ampdu == oo.in_ampdu && o.ref == oo.ampdu_ref &&
		       o.phy.bw == oo.bw && o.phy.signal == oo.signal && o.phy.chain_mask == oo.chain_mask &&
		       !memcmp(o.phy.chain_signal, oo.chain_signal, RTW_MON_AMPDU_CHAINS);
		if (!same && !fcs_errors) {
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
		case RTW_MON_AMPDU_HEAD: same = o.have_phy && o.in_ampdu && f.physt && f.bw_known; break;
		case RTW_MON_AMPDU_HEAD_NOBW: same = !o.have_phy && o.in_ampdu && phy_zero(&o.phy) && f.physt && !f.bw_known; break;
		case RTW_MON_AMPDU_OWN: same = o.have_phy && !o.in_ampdu && f.physt && f.bw_known; break;
		case RTW_MON_AMPDU_HIT:
		case RTW_MON_AMPDU_HIT_BAD:
			/* the fields of its first MPDU, which may have had none */
			same = o.have_phy == mo.ampdu_phy && (o.have_phy || phy_zero(&o.phy)) && o.in_ampdu && !f.physt &&
			       f.crc_err == (c == RTW_MON_AMPDU_HIT_BAD);
			break;
		case RTW_MON_AMPDU_ORPHAN_NEW:
		case RTW_MON_AMPDU_ORPHAN: same = !o.have_phy && !o.in_ampdu && f.paggr && !f.physt && !f.crc_err; break;
		case RTW_MON_AMPDU_NOBW: same = !o.have_phy && !o.in_ampdu && f.physt && !f.bw_known; break;
		case RTW_MON_AMPDU_SINGLE: same = !o.have_phy && !o.in_ampdu && !f.physt && !f.paggr; break;
		case RTW_MON_AMPDU_NONE: same = !o.have_phy && !o.in_ampdu && f.paggr && !f.physt && f.crc_err; break;
		case RTW_MON_AMPDU_UNPROVEN: same = !o.have_phy && !o.in_ampdu && f.paggr && !f.physt && !f.crc_err; break;
		default: same = false; break;
		}
		/* a match (here with reuse) takes the channel of its A-MPDU's first MPDU, every other frame keeps its own */
		if (same)
			same = o.ch == ((c == RTW_MON_AMPDU_HIT || c == RTW_MON_AMPDU_HIT_BAD) ? mo.ampdu.ch : f.ch);
		if (!same) {
			CHECK(same, "frame %lu: class %d does not say what the frame got (have %d in %d physt %d)", n, c, o.have_phy, o.in_ampdu, f.physt);
			return;
		}
		/* the default, on a state of its own: the same class and state, the frame's own fields or none */
		{
			struct rtw_mon_ampdu_out o0;
			enum rtw_mon_ampdu_class c0 = rtw_mon_ampdu_step(&st0, &f, false, &o0);
			bool own = f.physt && f.bw_known;

			same = c0 == c && o0.ref == o.ref && st0.valid == st.valid && st0.unproven == st.unproven && st0.orphan == st.orphan && st0.ref == st.ref &&
			       st0.phy_known == st.phy_known &&
			       st0.ch == st.ch && st0.rate == st.rate && st0.scrambler == st.scrambler && !memcmp(st0.ta, st.ta, sizeof(st.ta)) &&
			       phy_eq(&st0.phy, &st.phy) && o0.have_phy == own && o0.in_ampdu == (c == RTW_MON_AMPDU_HEAD || c == RTW_MON_AMPDU_HEAD_NOBW) && o0.ch == f.ch &&
			       (own ? phy_eq(&o0.phy, &f.phy) : phy_zero(&o0.phy));
			if (!same) {
				CHECK(same, "frame %lu: without reuse class %d (with: %d), have %d in %d, own %d", n, c0, c, o0.have_phy, o0.in_ampdu, own);
				return;
			}
		}
		/* with FCS errors also frames dropped after the step: the capture holds no first MPDU, and no first orphan, of theirs */
		if (fcs_errors && (rnd() & 31) == 0) {
			rtw_mon_ampdu_undelivered(&st, c);
			rtw_mon_ampdu_undelivered(&st0, c);
			if (want == RTW_MON_AMPDU_HEAD || want == RTW_MON_AMPDU_HEAD_NOBW)
				mo.ampdu.open = false;
			if (want == RTW_MON_AMPDU_ORPHAN_NEW)
				mo.run.open = false;
		}
		seen[c]++;
		for (i = 0; i < RTW_MON_AMPDU_CNT_NUM; i++)
			moved[i] += (rtw_mon_ampdu_counted(c) >> i) & 1;
	}
	/* the counters, as the module moves them, against the classes seen */
	CHECK(moved[RTW_MON_AMPDU_CNT_HEAD] == seen[RTW_MON_AMPDU_HEAD] + seen[RTW_MON_AMPDU_HEAD_NOBW] && moved[RTW_MON_AMPDU_CNT_HIT] == seen[RTW_MON_AMPDU_HIT] &&
	      moved[RTW_MON_AMPDU_CNT_ORPHAN] == seen[RTW_MON_AMPDU_ORPHAN_NEW] + seen[RTW_MON_AMPDU_ORPHAN] &&
	      moved[RTW_MON_AMPDU_CNT_ORPHAN_BURST] == seen[RTW_MON_AMPDU_ORPHAN_NEW] &&
	      moved[RTW_MON_AMPDU_CNT_PHYST_NOBW] == seen[RTW_MON_AMPDU_NOBW] + seen[RTW_MON_AMPDU_HEAD_NOBW] &&
	      moved[RTW_MON_AMPDU_CNT_NOPHYST_SINGLE] == seen[RTW_MON_AMPDU_SINGLE], "the counters do not add up to the classes");
	for (i = 0; i < RND_CLASSES; i++)
		cnt[i] += seen[i];
}

static void test_against_the_old_code(void)
{
	unsigned long cnt[RND_CLASSES];
	unsigned int i;

	memset(cnt, 0, sizeof(cnt));
	test_random(false, cnt);
	test_random(true, cnt);
	/* the sequences must have exercised every class, or the comparisons say little */
	for (i = 0; i < RND_CLASSES; i++)
		CHECK(cnt[i] > 5000, "the random frames miss class %u (%lu of them)", i, cnt[i]);
}

/*
 * Random frames to random sets of interfaces, which come and go and change
 * their flags: each interface's class is the counting rule stated on its own
 * over the frames it took (a first MPDU, or a first orphan, it did not take
 * opens nothing for it), the two states give an A-MPDU one reference, and a
 * frame both states class alike gets one header on both.
 */
static void test_random_interfaces(void)
{
	struct rtw_mon_ampdu st[RTW_MON_AMPDU_IFS];
	struct model m[RTW_MON_AMPDU_IFS];
	unsigned long n, split = 0, dropped = 0;
	unsigned int up = 3, asked = 0, i;
	u32 session = 0;

	memset(st, 0, sizeof(st));
	memset(m, 0, sizeof(m));
	for (n = 0; n < 1000000; n++) {
		struct rtw_mon_ampdu_frame f;
		struct rtw_mon_ampdu_out o[RTW_MON_AMPDU_IFS];
		enum rtw_mon_ampdu_class c[RTW_MON_AMPDU_IFS];
		unsigned int to;
		u32 r = rnd();

		if ((r & 255) == 0)
			up ^= 1u << ((r >> 8) & 1);
		if (((r >> 9) & 63) == 0)
			asked ^= 1u << ((r >> 15) & 1);
		if (((r >> 16) & 1023) == 0) {
			session++;
			memset(m, 0, sizeof(m));
		}
		rnd_frame(&f, true);
		/* a good frame goes to every interface that is up, one with an FCS error to those of them that asked */
		to = f.crc_err ? up & asked : up;
		rtw_mon_ampdu_step_all(st, session, &f, to, true, o, c);
		for (i = 0; i < RTW_MON_AMPDU_IFS; i++) {
			enum rtw_mon_ampdu_class want = model_step(&m[i], &f);
			bool gone = !(to & (1u << i));

			/* and now and then a frame an interface was to take is dropped after the step */
			if (!gone && (rnd() & 31) == 0) {
				rtw_mon_ampdu_undelivered(&st[i], c[i]);
				gone = true;
				dropped++;
			}
			if (gone && (want == RTW_MON_AMPDU_HEAD || want == RTW_MON_AMPDU_HEAD_NOBW))
				m[i].ampdu.open = false;
			if (gone && want == RTW_MON_AMPDU_ORPHAN_NEW)
				m[i].run.open = false;
			if (c[i] != want) {
				CHECK(c[i] == want, "frame %lu, interface %u (to 0x%x): class %d, the counting rule stated on its own says %d", n, i, to, c[i], want);
				return;
			}
		}
		if (st[0].ref != st[1].ref || o[0].ref != o[1].ref) {
			CHECK(0, "frame %lu: the interfaces' references part (%u %u)", n, st[0].ref, st[1].ref);
			return;
		}
		if (c[0] != c[1]) {
			split++;
		} else if (!rtw_mon_ampdu_out_eq(&o[0], &o[1])) {
			CHECK(0, "frame %lu: one class (%d) and two headers", n, c[0]);
			return;
		}
	}
	/* the sequence must have parted the two interfaces often, or it says little */
	CHECK(split > 20000 && dropped > 20000, "the interfaces parted on %lu frames, %lu were dropped", split, dropped);
}

int main(void)
{
	test_own_and_head();
	test_hit();
	test_no_reuse();
	test_miss();
	test_channel_change();
	test_transfer_channel();
	test_hop_inside_a_transfer();
	test_nobw_head();
	test_no_head();
	test_orphan_runs();
	test_bad_fcs();
	test_unproven_head();
	test_session();
	test_undelivered();
	test_interfaces();
	test_counted();
	test_against_the_old_code();
	test_random_interfaces();
	if (failures) {
		printf("mon-ampdu-test: %d failure(s)\n", failures);
		return 1;
	}
	printf("mon-ampdu-test: the rule holds; over 2000000 random frames on one channel, without FCS errors and each PHY status with a bandwidth, it gives, with reuse, what the code it replaced gave, over 2000000 with them it counts as the rule stated on its own, and without reuse it gives each frame its own fields or none and counts the same\n");
	return 0;
}
