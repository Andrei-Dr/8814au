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
 *   - an aggregated frame without a PHY status gets the values of the A-MPDU
 *     before it only when transmitter, channel, rate and scrambler seed all
 *     match, one case per single difference;
 *   - any other frame gets none, and ends the A-MPDU before it: what follows
 *     it does not match either;
 *   - over long random sequences of frames the rule gives, frame for frame,
 *     what the code it replaced in fill_radiotap_hdr() gave (old_step() below
 *     is that code, word for word).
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
	CHECK(rtw_mon_ampdu_step(&st, &f, &o) == RTW_MON_AMPDU_HEAD, "an aggregated frame with a PHY status and a transmitter does not open an A-MPDU");
	CHECK(o.have_phy && o.in_ampdu && phy_eq(&o.phy, &f.phy) && o.ref == 1, "the first MPDU does not get its own values and reference 1 (have %d in %d ref %u)", o.have_phy, o.in_ampdu, o.ref);
	CHECK(rtw_mon_ampdu_step(&st, &f, &o) == RTW_MON_AMPDU_HEAD && o.ref == 2, "a second first MPDU does not get a new reference (%u)", o.ref);

	f.paggr = 0;
	CHECK(rtw_mon_ampdu_step(&st, &f, &o) == RTW_MON_AMPDU_OWN, "a frame that is not aggregated opens an A-MPDU");
	CHECK(o.have_phy && !o.in_ampdu && phy_eq(&o.phy, &f.phy) && o.ref == 2, "a frame that is not aggregated: have %d in %d ref %u", o.have_phy, o.in_ampdu, o.ref);

	f = head();
	f.ta = NULL;
	CHECK(rtw_mon_ampdu_step(&st, &f, &o) == RTW_MON_AMPDU_OWN, "a frame without a transmitter address opens an A-MPDU");
	CHECK(o.have_phy && !o.in_ampdu && o.ref == 2, "a frame without a transmitter address: have %d in %d ref %u", o.have_phy, o.in_ampdu, o.ref);
}

static void test_hit(void)
{
	struct rtw_mon_ampdu st;
	struct rtw_mon_ampdu_out o;
	struct rtw_mon_ampdu_frame h = head(), f = follower();
	int i;

	memset(&st, 0, sizeof(st));
	rtw_mon_ampdu_step(&st, &h, &o);
	for (i = 0; i < 3; i++) {
		CHECK(rtw_mon_ampdu_step(&st, &f, &o) == RTW_MON_AMPDU_HIT, "follower %d does not match its A-MPDU", i);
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
		rtw_mon_ampdu_step(&st, &h, &o);
		CHECK(rtw_mon_ampdu_step(&st, &f, &o) == RTW_MON_AMPDU_NONE, "%s: the frame is taken for one of the A-MPDU", what[k]);
		CHECK(!o.have_phy && !o.in_ampdu && phy_zero(&o.phy) && o.ref == 1, "%s: the frame gets fields (have %d in %d)", what[k], o.have_phy, o.in_ampdu);
		CHECK(rtw_mon_ampdu_step(&st, &g, &o) == RTW_MON_AMPDU_NONE && !o.have_phy, "%s: the A-MPDU goes on behind the frame that ended it", what[k]);
	}
}

/* a follower before any first MPDU, and one behind a frame with a PHY status that opened nothing */
static void test_no_head(void)
{
	struct rtw_mon_ampdu st;
	struct rtw_mon_ampdu_out o;
	struct rtw_mon_ampdu_frame h = head(), f = follower();

	memset(&st, 0, sizeof(st));
	CHECK(rtw_mon_ampdu_step(&st, &f, &o) == RTW_MON_AMPDU_NONE && !o.have_phy && o.ref == 0, "a follower without a first MPDU gets fields");
	h.paggr = 0;
	rtw_mon_ampdu_step(&st, &h, &o);
	CHECK(rtw_mon_ampdu_step(&st, &f, &o) == RTW_MON_AMPDU_NONE && !o.have_phy, "a follower behind a frame that is not aggregated takes its fields");
	h = head();
	h.ta = NULL;
	rtw_mon_ampdu_step(&st, &h, &o);
	f.ta = TA_A;
	CHECK(rtw_mon_ampdu_step(&st, &f, &o) == RTW_MON_AMPDU_NONE && !o.have_phy, "a follower behind a frame without a transmitter address takes its fields");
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
	struct rtw_mon_ampdu st;
	struct old_state os;
	unsigned long n, hits = 0, heads = 0, none = 0;

	memset(&st, 0, sizeof(st));
	memset(&os, 0, sizeof(os));
	for (n = 0; n < 2000000; n++) {
		struct rtw_mon_ampdu_frame f;
		struct rtw_mon_ampdu_out o;
		struct old_out oo;
		enum rtw_mon_ampdu_class c;
		bool same;

		rnd_frame(&f);
		old_step(&os, &f, &oo);
		c = rtw_mon_ampdu_step(&st, &f, &o);
		same = o.have_phy == oo.have_bw && o.in_ampdu == oo.in_ampdu && o.ref == oo.ampdu_ref &&
		       o.phy.bw == oo.bw && o.phy.signal == oo.signal && o.phy.chain_mask == oo.chain_mask &&
		       !memcmp(o.phy.chain_signal, oo.chain_signal, RTW_MON_AMPDU_CHAINS);
		if (!same) {
			CHECK(same, "frame %lu: the rule and the code it replaced differ (have %d/%d in %d/%d ref %u/%u bw %d/%d signal %d/%d)",
			      n, o.have_phy, oo.have_bw, o.in_ampdu, oo.in_ampdu, o.ref, oo.ampdu_ref, o.phy.bw, oo.bw, o.phy.signal, oo.signal);
			return;
		}
		/* the class says what the output shows */
		switch (c) {
		case RTW_MON_AMPDU_HEAD: heads++; same = o.have_phy && o.in_ampdu && f.physt; break;
		case RTW_MON_AMPDU_OWN: same = o.have_phy && !o.in_ampdu && f.physt; break;
		case RTW_MON_AMPDU_HIT: hits++; same = o.have_phy && o.in_ampdu && !f.physt; break;
		case RTW_MON_AMPDU_NONE: none++; same = !o.have_phy && !o.in_ampdu; break;
		default: same = false; break;
		}
		if (!same) {
			CHECK(same, "frame %lu: class %d does not say what the frame got (have %d in %d physt %d)", n, c, o.have_phy, o.in_ampdu, f.physt);
			return;
		}
	}
	/* the sequences must have exercised every arm, or the comparison says little */
	CHECK(heads > 10000 && hits > 10000 && none > 10000, "the random frames miss an arm: %lu first MPDUs, %lu matches, %lu without fields", heads, hits, none);
}

int main(void)
{
	test_own_and_head();
	test_hit();
	test_miss();
	test_no_head();
	test_against_the_old_code();
	if (failures) {
		printf("mon-ampdu-test: %d failure(s)\n", failures);
		return 1;
	}
	printf("mon-ampdu-test: the rule holds, and over 2000000 random frames it gives what the code it replaced gave\n");
	return 0;
}
