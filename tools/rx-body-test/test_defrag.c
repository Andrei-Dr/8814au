// SPDX-License-Identifier: GPL-2.0
/*
 * Reassembly of fragmented MSDUs (include/rtw_rx_defrag.h): which fragment
 * joins the MSDU queued for a station, and that joining them never writes
 * past the first fragment's buffer or the MSDU's cap.
 */
#include "t.h"
#include "rtw_rx_defrag.h"

static const u8 ta_a[6] = { 0x02, 0x11, 0x22, 0x33, 0x44, 0x55 };
static const u8 ta_b[6] = { 0x02, 0x11, 0x22, 0x33, 0x44, 0x56 };
static const u8 ta_c[6] = { 0x03, 0x11, 0x22, 0x33, 0x44, 0x55 };
static int key1, key2;		/* two RX key states: only their addresses count */

/* follows(), with each transmitter address in a heap buffer of exactly 6 bytes */
static int follows(const struct rtw_rx_frag *tail, const struct rtw_rx_frag *f, u32 ms)
{
	struct rtw_rx_frag t = *tail, n = *f;
	u8 *a = t_exact(tail->ta, 6), *b = t_exact(f->ta, 6);
	int r;

	t.ta = a;
	n.ta = b;
	r = rtw_rx_frag_follows(&t, &n, ms);
	t_exact_free(a, 6);
	t_exact_free(b, 6);
	return r;
}

static void test_follows_fixed(void)
{
	const struct rtw_rx_frag tail = { ta_a, &key1, 100, 7, 2, 0x08, 1, 4, 1 };
	struct rtw_rx_frag f = tail;

	f.frag = 3;
	f.pn = 101;
	CHECK(follows(&tail, &f, 0), "the next CCMP fragment refused");
	CHECK(follows(&tail, &f, RTW_RX_DEFRAG_TIMEOUT_MS), "the next fragment refused at the timeout");
	CHECK(!follows(&tail, &f, RTW_RX_DEFRAG_TIMEOUT_MS + 1), "a fragment taken after the timeout");
	CHECK(!follows(&tail, &f, (u32)-1), "a fragment taken 1 ms before its first one");
	CHECK(!follows(&tail, &f, 0x80000000u), "a fragment taken 2^31 ms after its first one");

#define NOT(field, value, what) do {				\
		struct rtw_rx_frag g = f;				\
		g.field = value;					\
		CHECK(!follows(&tail, &g, 0), what);			\
	} while (0)
	NOT(frag, 4, "a fragment taken with a gap in the numbers");
	NOT(frag, 2, "a fragment taken twice");
	NOT(frag, 0, "a first fragment taken as the next");
	NOT(seq, 8, "a fragment of another MSDU taken");
	NOT(privacy, 0, "an unprotected fragment taken behind a protected one");
	NOT(encrypt, 2, "a fragment under another cipher taken");
	NOT(key, &key2, "a fragment under another key taken");
	NOT(key, NULL, "a fragment without a key taken behind one with a key");
	NOT(pn, 102, "a CCMP fragment with a gap in the packet numbers taken");
	NOT(pn, 100, "a CCMP fragment with the same packet number taken");
	NOT(ftype, 0x00, "a fragment of another frame type taken");
	NOT(ta, ta_b, "a fragment of another transmitter (last byte) taken");
	NOT(ta, ta_c, "a fragment of another transmitter (first byte) taken");
#undef NOT

	/* TKIP: increasing packet numbers, not necessarily consecutive */
	{
		const struct rtw_rx_frag tk = { ta_a, &key1, 100, 7, 2, 0x08, 1, 2, 0 };
		struct rtw_rx_frag g = tk;

		g.frag = 3;
		g.pn = 150;
		CHECK(follows(&tk, &g, 0), "a later TKIP fragment refused");
		g.pn = 100;
		CHECK(!follows(&tk, &g, 0), "a TKIP fragment with the same sequence counter taken");
	}

	/* without a key the packet number means nothing */
	{
		const struct rtw_rx_frag op = { ta_a, NULL, 100, 7, 0, 0x08, 0, 0, 0 };
		struct rtw_rx_frag g = op;

		g.frag = 1;
		g.pn = 5;
		CHECK(follows(&op, &g, 0), "the next unprotected fragment refused");
		g.key = &key1;
		CHECK(!follows(&op, &g, 0), "a fragment with a key taken behind one without");
	}
}

/* the rule written out once more */
static int ref_follows(const struct rtw_rx_frag *t, const struct rtw_rx_frag *f, u32 ms)
{
	if (f->frag != t->frag + 1 || f->seq != t->seq || f->privacy != t->privacy || f->encrypt != t->encrypt)
		return 0;
	if (f->key != t->key || f->ftype != t->ftype || memcmp(f->ta, t->ta, 6) || ms > 2000)
		return 0;
	if (!t->key)
		return 1;
	return t->ccmp ? f->pn == t->pn + 1 : f->pn > t->pn;
}

static void test_follows_random(unsigned long iters, struct t_rng *r)
{
	static const u8 *const tas[3] = { ta_a, ta_b, ta_c };
	static const void *const keys[3] = { NULL, &key1, &key2 };
	struct rtw_rx_frag t, f;
	unsigned long it;
	u32 ms;

	for (it = 0; it < iters; it++) {
		t.ta = tas[t_below(r, 3)];
		t.key = keys[t_below(r, 3)];
		t.pn = t_below(r, 4) ? t_rand(r) >> t_below(r, 64) : ~0ULL - t_below(r, 3);
		t.seq = (u16)t_below(r, 4096);
		t.frag = (u8)t_below(r, 16);
		t.ftype = (u8)(t_below(r, 4) << 2);
		t.privacy = (u8)t_below(r, 2);
		t.encrypt = (u8)t_below(r, 6);
		t.ccmp = (u8)t_below(r, 2);
		f = t;
		/* mostly the next fragment, with one or two fields off */
		f.frag = t.frag + 1;
		f.pn = t.pn + 1 + (t_below(r, 3) ? 0 : t_below(r, 3));
		switch (t_below(r, 10)) {
		case 0: f.frag = (u8)t_below(r, 17); break;
		case 1: f.seq = (u16)t_below(r, 4096); break;
		case 2: f.privacy = (u8)t_below(r, 2); break;
		case 3: f.encrypt = (u8)t_below(r, 6); break;
		case 4: f.key = keys[t_below(r, 3)]; break;
		case 5: f.pn = t.pn - t_below(r, 2); break;
		case 6: f.ftype = (u8)(t_below(r, 4) << 2); break;
		case 7: f.ta = tas[t_below(r, 3)]; break;
		default: break;
		}
		/* now and then a time that came out negative: never within the timeout */
		ms = (u32)((s32)t_below(r, 4000) - 100);
		CHECK(follows(&t, &f, ms) == ref_follows(&t, &f, ms), "random fragment pair decided wrong");
	}
}

/*
 * The join of recvframe_defrag() over buffers of exactly their size: a
 * first fragment of first bytes (header and IV hdr_iv of them) in a buffer
 * of cap bytes, then the bodies of the next ones. The joined length, or 0
 * when a fragment does not fit.
 */
static u32 join(u32 cap, u32 first, u32 hdr_iv, const u32 *body, unsigned int n)
{
	u8 *buf = malloc(cap);
	u32 have = first, max_len = rtw_rx_defrag_max_len(hdr_iv - 8, 8);
	unsigned int i;

	if (!buf)
		abort();
	memset(buf, 0x46, first);
	for (i = 0; i < n; i++) {
		u8 src[4096], *d;
		int ok;

		memset(src, 0x30 + i, body[i]);
		d = t_exact(src, body[i]);
		ok = rtw_rx_defrag_append(buf + have, cap - have, have, max_len, d, body[i]);
		t_exact_free(d, body[i]);
		if (!ok) {
			free(buf);
			return 0;
		}
		CHECK(body[i] == 0 || buf[have] == (u8)(0x30 + i),"fragment %u not copied behind the MSDU", i);
		have += body[i];
	}
	t_touch(buf, have);
	free(buf);
	return have;
}

static void test_join(void)
{
	/* a first fragment of 1650 in the 1664 bytes the USB path gives it: 14 bytes more fit */
	static const u32 fits[] = { 14 }, over[] = { 15 }, two[] = { 10, 4 }, two_over[] = { 10, 5 }, none[] = { 0, 0 };
	/* a larger first fragment: the MSDU's cap bites first (24 + 8 + 2312 = 2344) */
	static const u32 cap_ok[] = { 1312 }, cap_over[] = { 1313 }, cap_two[] = { 1000, 312 }, cap_two_over[] = { 1000, 313 };
	u16 span;

	CHECK(join(1664, 1650, 32, fits, 1) == 1664, "a fragment that fills the buffer refused");
	CHECK(join(1664, 1650, 32, over, 1) == 0, "a fragment one byte past the buffer taken");
	CHECK(join(1664, 1650, 32, two, 2) == 1664, "two fragments that fill the buffer refused");
	CHECK(join(1664, 1650, 32, two_over, 2) == 0, "a second fragment one byte past the buffer taken");
	CHECK(join(1664, 1664, 32, none, 2) == 1664, "empty fragments refused at a full buffer");
	CHECK(join(4096, 1032, 32, cap_ok, 1) == 2344, "an MSDU of the largest size refused");
	CHECK(join(4096, 1032, 32, cap_over, 1) == 0, "an MSDU one byte past the largest size taken");
	CHECK(join(4096, 32, 32, cap_two, 2) == 1344, "two fragments of an MSDU refused");
	CHECK(join(4096, 1032, 32, cap_two_over, 2) == 0, "an MSDU of two fragments past the largest size taken");
	CHECK(rtw_rx_defrag_max_len(24, 8) == 24 + 8 + 2304 + 8, "the MSDU cap is not header, IV, 2304 and a MIC");
	CHECK(rtw_rx_defrag_max_len(30, 0) == 30 + 2312, "the MSDU cap of an unprotected MSDU");

	/* the run the queue holds: numbers 0, 1, 2... of one sequence number */
	CHECK(rtw_rx_defrag_in_order(0, 7, 0, 7), "a first fragment refused");
	CHECK(!rtw_rx_defrag_in_order(0, 7, 1, 7), "a first fragment with number 1 taken");
	CHECK(rtw_rx_defrag_in_order(3, 7, 3, 7), "the expected fragment refused");
	CHECK(!rtw_rx_defrag_in_order(3, 7, 4, 7), "a fragment out of order taken");
	CHECK(!rtw_rx_defrag_in_order(3, 7, 3, 8), "a fragment of another MSDU taken");
	CHECK(!rtw_rx_defrag_in_order(3, 7, 3, 7 + 0x100), "the sequence number compared in its low byte only");

	/* the replay window of a joined MSDU: first to last packet number */
	span = 0x5555;
	CHECK(rtw_rx_defrag_pn_span(100, 100, &span) && span == 0, "a one-fragment span refused");
	CHECK(rtw_rx_defrag_pn_span(100, 103, &span) && span == 3, "a span of four fragments refused");
	CHECK(rtw_rx_defrag_pn_span(100, 100 + 0xffff, &span) && span == 0xffff, "the widest span refused");
	span = 0x5555;
	CHECK(!rtw_rx_defrag_pn_span(100, 100 + 0x10000, &span) && span == 0x5555, "a span past 16 bits taken");
	CHECK(!rtw_rx_defrag_pn_span(100, 99, &span), "a last packet number below the first taken");
	CHECK(rtw_rx_defrag_pn_span(~0ULL - 1, ~0ULL, &span) && span == 1, "a span at the end of the number space refused");
}

void test_defrag(unsigned long iters, u64 seed)
{
	struct t_rng r = { seed ? seed ^ 0xdef4 : 0x8ebc6af09c88c6e3ULL };

	test_follows_fixed();
	test_join();
	test_follows_random(iters, &r);
}
