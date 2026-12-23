// SPDX-License-Identifier: GPL-2.0
/*
 * The channel, width and side rtw_ies_get_chbw() reads from a BSS's
 * elements, over every combination of the elements it reads, against the
 * function as it was (base_chbw.c):
 *
 * - an answer at 20 MHz, or wider with an "above" or "below" side, is the
 *   same as before: every network that was joined, checked or started at a
 *   width keeps it;
 * - 40 MHz needs a side, and 80 MHz needs such a 40 under it; any other
 *   wider answer becomes 20 MHz with no side, on the same channel. No answer
 *   wider than 20 MHz has no side;
 * - no warning.
 *
 * rtw_check_for_vht20() still drops the VHT operation element's 80 MHz of
 * an AP beacon whose HT part is 20 MHz, as before.
 *
 * rtw_bss_get_chbw(), the join's reading, takes the entry's own channel:
 * elements that name another one describe no width of the BSS, so the join
 * is 20 MHz wide with no side there, and no warning.
 */
#include <stdlib.h>
#include <string.h>
#include "chbw_host.h"

unsigned int n_warn, n_info;
static unsigned long checks, failures;

#define CHECK(cond, ...) do {						\
	checks++;							\
	if (!(cond)) {							\
		failures++;						\
		if (failures <= 20) {					\
			fprintf(stderr, "FAIL: " __VA_ARGS__);		\
			fputc('\n', stderr);				\
		}							\
	}								\
} while (0)

#define DC	HAL_PRIME_CHNL_OFFSET_DONT_CARE

struct ies {
	u8 buf[256];
	int len;
};

static void put(struct ies *b, u8 id, int len, const u8 *body)
{
	b->buf[b->len++] = id;
	b->buf[b->len++] = (u8)len;
	memcpy(b->buf + b->len, body, len);
	b->len += len;
}

/* one combination of the elements the function reads */
struct combo {
	int ds;		/* 0 none, 1 channel 36, 2 channel 0, 3 empty */
	int htcap;	/* 0 none, 1 empty, 2 20 MHz, 3 40 MHz, 4 one byte with the 40 MHz bit */
	int htop;	/* 0 none, 1 empty, 2 one byte, 3 two bytes, 4 whole (22 bytes) */
	int pri, wbit, side;	/* the HT operation element's fields, kinds 3 and 4 */
	int vhtop;	/* 0 none, 1 empty, 2 one byte, 3 whole (5 bytes) */
	int vw;		/* its width byte, kinds 2 and 3 */
};

static void build(struct ies *b, const struct combo *c)
{
	/* zeroed: an element of length 0 is put from it before anything is written to it */
	u8 body[32] = { 0 };

	b->len = 0;
	if (c->ds == 1 || c->ds == 2) {
		body[0] = c->ds == 1 ? 36 : 0;
		put(b, _DSSET_IE_, 1, body);
	} else if (c->ds == 3) {
		put(b, _DSSET_IE_, 0, body);
	}

	memset(body, 0, sizeof(body));
	if (c->htcap == 1) {
		put(b, EID_HTCapability, 0, body);
	} else if (c->htcap >= 2) {
		body[0] = c->htcap == 2 ? 0x00 : 0x02;	/* the width bit: bit 1 of the first byte */
		put(b, EID_HTCapability, c->htcap == 4 ? 1 : 26, body);
	}

	memset(body, 0, sizeof(body));
	if (c->htop == 1) {
		put(b, EID_HTInfo, 0, body);
	} else if (c->htop == 2) {
		body[0] = 36;
		put(b, EID_HTInfo, 1, body);
	} else if (c->htop >= 3) {
		body[0] = (u8)c->pri;
		body[1] = (u8)(c->side | (c->wbit << 2));
		put(b, EID_HTInfo, c->htop == 3 ? 2 : 22, body);
	}

	memset(body, 0, sizeof(body));
	if (c->vhtop == 1) {
		put(b, EID_VHTOperation, 0, body);
	} else if (c->vhtop >= 2) {
		body[0] = (u8)c->vw;
		body[1] = 42;
		body[2] = 155;
		put(b, EID_VHTOperation, c->vhtop == 2 ? 1 : 5, body);
	}
}

static const char *desc(const struct combo *c)
{
	static char s[160];

	snprintf(s, sizeof(s), "ds %d htcap %d htop %d (pri %d width bit %d side %d) vhtop %d (width %d)",
		 c->ds, c->htcap, c->htop, c->pri, c->wbit, c->side, c->vhtop, c->vw);
	return s;
}

static unsigned long combos, changed, mismatched;

/*
 * The join's reading: the elements' channel must be the entry's own
 * (DSConfig, the one the candidate tests held to the channel set). Elements
 * that name another channel describe no width of this BSS: 20 MHz with no
 * side on the entry's channel, and no warning.
 */
static void bss_one(const struct combo *c, struct ies *b)
{
	static const u32 dscfgs[] = { 36, 40, 149 };
	static WLAN_BSSID_EX bss;
	unsigned int i;

	for (i = 0; i < sizeof(dscfgs) / sizeof(dscfgs[0]); i++) {
		u8 ic, ib, io, ch, bw, off;

		memset(bss.IEs, 0, sizeof(NDIS_802_11_FIXED_IEs));
		memcpy(bss.IEs + sizeof(NDIS_802_11_FIXED_IEs), b->buf, b->len);
		bss.IELength = sizeof(NDIS_802_11_FIXED_IEs) + b->len;
		bss.Configuration.DSConfig = dscfgs[i];

		rtw_ies_get_chbw(b->buf, b->len, &ic, &ib, &io, 1, 1);
		n_warn = 0;
		rtw_bss_get_chbw(&bss, &ch, &bw, &off, 1, 1);

		CHECK(n_warn == 0, "%s DSConfig %u: a warning", desc(c), dscfgs[i]);
		if (ic == 0 || ic == dscfgs[i]) {
			CHECK(ch == dscfgs[i] && bw == ib && off == io,
			      "%s DSConfig %u: ch %u bw %u offset %u, the elements say bw %u offset %u",
			      desc(c), dscfgs[i], ch, bw, off, ib, io);
		} else {
			mismatched++;
			CHECK(ch == dscfgs[i] && bw == CHANNEL_WIDTH_20 && off == DC,
			      "%s DSConfig %u: the elements name ch %u; ch %u bw %u offset %u, must be 20 MHz on ch %u",
			      desc(c), dscfgs[i], ic, ch, bw, off, dscfgs[i]);
		}
	}
}

static void one(const struct combo *c)
{
	static const u8 req[][2] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
	struct ies b, x, y;
	unsigned int i;

	build(&b, c);
	combos++;
	bss_one(c, &b);

	for (i = 0; i < sizeof(req) / sizeof(req[0]); i++) {
		u8 bc, bb, bo, nc, nb, no;

		n_warn = 0;
		base_ies_get_chbw(b.buf, b.len, &bc, &bb, &bo, req[i][0], req[i][1]);
		rtw_ies_get_chbw(b.buf, b.len, &nc, &nb, &no, req[i][0], req[i][1]);

		CHECK(n_warn == 0, "%s ht %u vht %u: a warning", desc(c), req[i][0], req[i][1]);
		CHECK(nb == CHANNEL_WIDTH_20 || no != DC,
		      "%s ht %u vht %u: %u MHz with no side", desc(c), req[i][0], req[i][1], 20u << nb);
		if (bb == CHANNEL_WIDTH_20 || bo != DC) {
			CHECK(nc == bc && nb == bb && no == bo,
			      "%s ht %u vht %u: ch %u bw %u offset %u, was ch %u bw %u offset %u",
			      desc(c), req[i][0], req[i][1], nc, nb, no, bc, bb, bo);
		} else {
			changed++;
			CHECK(nc == bc && nb == CHANNEL_WIDTH_20 && no == DC,
			      "%s ht %u vht %u: ch %u bw %u offset %u; was %u MHz with no side, must be 20 MHz on ch %u",
			      desc(c), req[i][0], req[i][1], nc, nb, no, 20u << bb, bc);
		}
	}

	/* the AP's beacon: VHT 80 MHz over an HT 20 MHz is dropped to the HT width */
	{
		u8 hc, hb, ho, bhc, bhb, bho;
		_adapter a = { 0 };
		int rewrite;

		rtw_ies_get_chbw(b.buf, b.len, &hc, &hb, &ho, 1, 0);
		base_ies_get_chbw(b.buf, b.len, &bhc, &bhb, &bho, 1, 0);
		rewrite = hb == CHANNEL_WIDTH_20 && c->vhtop >= 2 && c->vw >= 1;

		x = b;
		y = b;
		rtw_check_for_vht20(&a, y.buf, y.len);
		if (rewrite) {
			/* the width byte, and the two center channels where the element has them */
			u8 *v = x.buf + x.len - (c->vhtop == 2 ? 1 : 5);

			v[0] = 0;
			if (c->vhtop == 3) {
				v[1] = 0;
				v[2] = 0;
			}
		}
		CHECK(memcmp(x.buf, y.buf, b.len) == 0, "%s: the AP beacon %s", desc(c),
		      rewrite ? "keeps VHT 80 MHz over HT 20 MHz" : "is changed");

		/* an HT part read the same as before is rewritten as before */
		if (bhb == CHANNEL_WIDTH_20 || bho != DC) {
			x = b;
			base_check_for_vht20(x.buf, x.len);
			CHECK(memcmp(x.buf, y.buf, b.len) == 0, "%s: the AP beacon rewrite differs from before", desc(c));
		}
	}
}

/* the named cases, the ones a reader asks about first */
static void named(void)
{
	static const struct {
		struct combo c;
		u8 ht, vht, bw, off;
		const char *what;
	} t[] = {
		{ { 0, 3, 0, 0, 0, 0, 0, 0 }, 1, 1, CHANNEL_WIDTH_20, DC,
		  "HT capability 40 MHz, no HT operation element" },
		{ { 0, 3, 2, 0, 0, 0, 0, 0 }, 1, 1, CHANNEL_WIDTH_20, DC,
		  "HT capability 40 MHz, an HT operation element of one byte" },
		{ { 0, 3, 4, 36, 1, SCN, 0, 0 }, 1, 1, CHANNEL_WIDTH_20, DC,
		  "HT operation 40 MHz with no secondary channel" },
		{ { 0, 3, 4, 36, 1, 2, 0, 0 }, 1, 1, CHANNEL_WIDTH_20, DC,
		  "HT operation 40 MHz with the reserved side value" },
		{ { 0, 3, 4, 36, 1, SCA, 0, 0 }, 1, 1, CHANNEL_WIDTH_40, HAL_PRIME_CHNL_OFFSET_LOWER,
		  "HT operation 40 MHz, secondary above" },
		{ { 0, 3, 4, 40, 1, SCB, 0, 0 }, 1, 1, CHANNEL_WIDTH_40, HAL_PRIME_CHNL_OFFSET_UPPER,
		  "HT operation 40 MHz, secondary below" },
		{ { 0, 3, 4, 36, 1, SCA, 3, 1 }, 1, 1, CHANNEL_WIDTH_80, HAL_PRIME_CHNL_OFFSET_LOWER,
		  "VHT operation 80 MHz over HT 40 MHz above" },
		{ { 0, 3, 4, 40, 1, SCB, 3, 1 }, 1, 1, CHANNEL_WIDTH_80, HAL_PRIME_CHNL_OFFSET_UPPER,
		  "VHT operation 80 MHz over HT 40 MHz below" },
		{ { 0, 3, 4, 36, 1, SCA, 3, 1 }, 1, 0, CHANNEL_WIDTH_40, HAL_PRIME_CHNL_OFFSET_LOWER,
		  "VHT operation 80 MHz not asked for" },
		{ { 0, 2, 4, 36, 1, SCA, 3, 1 }, 1, 1, CHANNEL_WIDTH_20, DC,
		  "VHT operation 80 MHz, HT capability 20 MHz" },
		{ { 0, 3, 4, 36, 0, SCA, 3, 1 }, 1, 1, CHANNEL_WIDTH_20, DC,
		  "VHT operation 80 MHz, HT operation 20 MHz" },
		{ { 0, 3, 0, 0, 0, 0, 3, 2 }, 1, 1, CHANNEL_WIDTH_20, DC,
		  "VHT operation 160 MHz, no HT operation element" },
	};
	unsigned int i;

	for (i = 0; i < sizeof(t) / sizeof(t[0]); i++) {
		struct ies b;
		u8 ch, bw, off;

		build(&b, &t[i].c);
		rtw_ies_get_chbw(b.buf, b.len, &ch, &bw, &off, t[i].ht, t[i].vht);
		CHECK(bw == t[i].bw && off == t[i].off, "%s: bw %u offset %u, expected bw %u offset %u",
		      t[i].what, bw, off, t[i].bw, t[i].off);
	}
}

int main(void)
{
	static const int vws[] = { 0, 1, 2, 3, 4, 255 };
	struct combo c;
	unsigned int v;

	memset(&c, 0, sizeof(c));
	for (c.ds = 0; c.ds <= 3; c.ds++)
	for (c.htcap = 0; c.htcap <= 4; c.htcap++)
	for (c.htop = 0; c.htop <= 4; c.htop++) {
		int pris[] = { 36, 40, 0 };
		int np = c.htop >= 3 ? 3 : 1, nw = c.htop >= 3 ? 2 : 1, ns = c.htop >= 3 ? 4 : 1;
		int p, w, s;

		for (p = 0; p < np; p++)
		for (w = 0; w < nw; w++)
		for (s = 0; s < ns; s++) {
			c.pri = c.htop >= 3 ? pris[p] : 0;
			c.wbit = w;
			c.side = s;
			for (c.vhtop = 0; c.vhtop <= 3; c.vhtop++)
			for (v = 0; v < (c.vhtop >= 2 ? sizeof(vws) / sizeof(vws[0]) : 1); v++) {
				c.vw = c.vhtop >= 2 ? vws[v] : 0;
				one(&c);
			}
		}
	}
	named();

	CHECK(changed > 0, "no combination had a width over 20 MHz with no side before: the test reads nothing");
	CHECK(mismatched > 0, "no element named another channel than the entry's: the join's reading is not tested");

	printf("bss-chbw-test: %lu checks, %lu failures (%lu combinations, %lu answers that were wider than 20 MHz with no side, %lu joins whose elements name another channel)\n",
	       checks, failures, combos, changed, mismatched);
	return failures ? 1 : 0;
}

#include "base_chbw.c"
