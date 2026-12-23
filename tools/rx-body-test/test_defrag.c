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

/*
 * The room on the queues (rtw_rx_defrag_room() and its helpers), as the
 * RX path uses it: an adapter's pool of 256 receive frames, of which the
 * queues may hold a quarter.
 */
#define POOL	256u
#define SHARE	RTW_RX_DEFRAG_SHARE(POOL)

static void test_room_fixed(void)
{
	static const u32 ages[] = { 0, 1, 1999, 2000, 2001, 2002, 60000, 0x7fffffffu, 0x80000000u, (u32)-1 };
	const struct rtw_rx_frag tail = { ta_a, &key1, 100, 7, 2, 0x08, 1, 4, 1 };
	struct rtw_rx_frag next = tail;
	unsigned int i;
	u32 parked;

	CHECK(SHARE == 64, "the defrag queues may hold %u of a pool of 256, not a quarter", SHARE);
	CHECK(RTW_RX_DEFRAG_SHARE(32u) == 8, "the share of a pool of 32 is not 8");

	/* past the limit is exactly where the next fragment no longer joins */
	next.frag = 3;
	next.pn = 101;
	for (i = 0; i < sizeof(ages) / sizeof(ages[0]); i++)
		CHECK(rtw_rx_defrag_expired(ages[i]) == !follows(&tail, &next, ages[i]),
		      "a queue %u ms old is judged past the limit otherwise than its next fragment", ages[i]);
	CHECK(!rtw_rx_defrag_expired(RTW_RX_DEFRAG_TIMEOUT_MS), "a queue at the limit dropped");
	CHECK(rtw_rx_defrag_expired(RTW_RX_DEFRAG_TIMEOUT_MS + 1), "a queue past the limit kept");

	CHECK(!rtw_rx_defrag_full(0, SHARE), "empty queues taken for full");
	CHECK(!rtw_rx_defrag_full(SHARE - 1, SHARE), "queues one below the share taken for full");
	CHECK(rtw_rx_defrag_full(SHARE, SHARE), "queues at the share taken for room");
	CHECK(rtw_rx_defrag_full(SHARE + 1, SHARE), "queues past the share taken for room");

	/* under the share nothing changes, for anyone */
	for (parked = 0; parked < SHARE; parked++) {
		CHECK(rtw_rx_defrag_room(parked, SHARE, 1, 1) == RTW_RX_DEFRAG_PARK, "a trusted fragment not parked at %u", parked);
		CHECK(rtw_rx_defrag_room(parked, SHARE, 0, 1) == RTW_RX_DEFRAG_PARK, "an untrusted fragment not parked at %u", parked);
		CHECK(rtw_rx_defrag_room(parked, SHARE, 1, 0) == RTW_RX_DEFRAG_PARK, "a fragment not parked at %u among trusted queues", parked);
		CHECK(rtw_rx_defrag_room(parked, SHARE, 0, 0) == RTW_RX_DEFRAG_PARK, "a fragment not parked at %u on an open link", parked);
	}
	/* at the share and past it */
	for (parked = SHARE; parked <= SHARE + 1; parked++) {
		CHECK(rtw_rx_defrag_room(parked, SHARE, 1, 1) == RTW_RX_DEFRAG_EVICT,
		      "a trusted fragment does not take the place of an untrusted queue at %u", parked);
		CHECK(rtw_rx_defrag_room(parked, SHARE, 0, 1) == RTW_RX_DEFRAG_REFUSE, "an untrusted fragment let in at %u", parked);
		CHECK(rtw_rx_defrag_room(parked, SHARE, 0, 0) == RTW_RX_DEFRAG_REFUSE, "an untrusted fragment let in at %u among trusted queues", parked);
		CHECK(rtw_rx_defrag_room(parked, SHARE, 1, 0) == RTW_RX_DEFRAG_REFUSE, "a trusted queue given up inside the limit at %u", parked);
	}

	/* the queue to give up: the oldest of those that began untrusted */
	CHECK(rtw_rx_defrag_victim(0, 5, 0, 0), "the first untrusted queue not taken");
	CHECK(rtw_rx_defrag_victim(0, 0, 0, 0), "a fresh untrusted queue not taken when it is the only one");
	CHECK(!rtw_rx_defrag_victim(1, 1999, 0, 0), "a trusted queue taken");
	CHECK(!rtw_rx_defrag_victim(1, 1999, 1, 5), "a trusted queue taken over a younger untrusted one");
	CHECK(rtw_rx_defrag_victim(0, 6, 1, 5), "an older untrusted queue not taken over a younger one");
	CHECK(!rtw_rx_defrag_victim(0, 4, 1, 5), "a younger untrusted queue taken over an older one");
	CHECK(!rtw_rx_defrag_victim(0, 5, 1, 5), "an untrusted queue of the same age taken over the one before");
}

/*
 * The queues of one adapter as the RX path keeps them, driven by the
 * functions above: stations, each with at most one MSDU waiting, which
 * began trusted or not, its frame count and its age, and the count of all.
 */
struct room_sta {
	u32 len;	/* fragments waiting */
	u32 start;	/* when its first arrived, in ms */
	int trusted;	/* it began with a trusted fragment */
};

struct room_sim {
	struct room_sta sta[17];
	u32 parked, now, dropped, refused;
};

static void sim_drop(struct room_sim *s, struct room_sta *q)
{
	if (!q->len)
		return;
	s->parked -= q->len;
	q->len = 0;
	s->dropped++;
}

/* rtw_rx_defrag_reclaim(): the queues past the limit go; for a trusted fragment the oldest untrusted one if still no room */
static void sim_reclaim(struct room_sim *s, int trusted)
{
	struct room_sta *victim = NULL;
	u32 victim_ms = 0, ms;
	unsigned int i;

	for (i = 0; i < sizeof(s->sta) / sizeof(s->sta[0]); i++) {
		struct room_sta *q = &s->sta[i];

		if (!q->len)
			continue;
		ms = s->now - q->start;
		if (rtw_rx_defrag_expired(ms))
			sim_drop(s, q);
		else if (rtw_rx_defrag_victim(q->trusted, ms, victim != NULL, victim_ms)) {
			victim = q;
			victim_ms = ms;
		}
	}
	if (rtw_rx_defrag_room(s->parked, SHARE, trusted, victim != NULL) == RTW_RX_DEFRAG_EVICT) {
		CHECK(victim && !victim->trusted, "a queue given up that is not one that began untrusted");
		if (victim)
			sim_drop(s, victim);
	}
}

/*
 * recvframe_chk_defrag() for fragment frag (more: More Fragments) of an
 * MSDU of station i. 1 when it was taken (queued, or joined as the last).
 */
static int sim_frag(struct room_sim *s, unsigned int i, unsigned int frag, int more, int trusted)
{
	struct room_sta *q = &s->sta[i];

	if (more && rtw_rx_defrag_full(s->parked, SHARE))
		sim_reclaim(s, trusted);
	if (frag == 0) {
		sim_drop(s, q);
		q->start = s->now;
		q->trusted = trusted;
	} else if (!q->len || q->len != frag) {
		sim_drop(s, q);
		return 0;
	}
	if (more && rtw_rx_defrag_full(s->parked, SHARE)) {
		if (q->len)
			sim_drop(s, q);
		s->refused++;
		return 0;
	}
	if (!more) {
		/* joined in the same hold of the queue's lock: it never waits */
		s->parked -= q->len;
		q->len = 0;
		return 1;
	}
	q->len++;
	s->parked++;
	CHECK(s->parked <= SHARE, "the defrag queues hold %u frames, past the share of %u", s->parked, SHARE);
	return 1;
}

/* an MSDU of n fragments from station i, all at once; whether it was joined */
static int sim_msdu(struct room_sim *s, unsigned int i, unsigned int n, int trusted)
{
	unsigned int f;

	for (f = 0; f < n; f++)
		if (!sim_frag(s, i, f, f + 1 < n, trusted))
			return 0;
	return 1;
}

static void test_room_sim(void)
{
	struct room_sim s;
	unsigned int i, f, joined;

	/* under the share every fragmented MSDU is joined as before, 16 fragments included, beside 48 waiting frames */
	memset(&s, 0, sizeof(s));
	for (i = 0; i < 3; i++)
		for (f = 0; f < 16; f++)
			CHECK(sim_frag(&s, i, f, 1, 0), "an untrusted fragment refused below the share");
	CHECK(s.parked == 48, "48 fragments waiting, not %u", s.parked);
	CHECK(sim_msdu(&s, 3, 16, 1), "a trusted MSDU of 16 fragments not joined beside 48 waiting frames");
	CHECK(sim_msdu(&s, 4, 16, 0), "an untrusted MSDU of 16 fragments not joined beside 48 waiting frames");
	CHECK(s.parked == 48 && s.refused == 0 && s.dropped == 0, "the queues changed under the share");

	/* stations the key does not vouch for, each leaving an MSDU unfinished, fill the share and no more */
	memset(&s, 0, sizeof(s));
	for (i = 0; i < 16; i++)
		for (f = 0; f < 15; f++)
			sim_frag(&s, i, f, 1, 0);
	/* a refused continuation takes its own MSDU's waiting fragments with it */
	CHECK(s.parked <= SHARE && s.parked > SHARE - 16, "unfinished untrusted MSDUs hold %u frames, not about the share", s.parked);
	CHECK(s.refused > 0, "no untrusted fragment refused at the share");
	/* a keyed client goes on: each of its MSDUs takes the place of the oldest untrusted queue */
	for (joined = 0, i = 0; i < 40; i++) {
		s.now += 10;
		joined += sim_msdu(&s, 16, 6, 1);
	}
	CHECK(joined == 40, "a keyed client's fragmented MSDUs joined %u of 40 times at the share", joined);
	/* its continuations too, while the untrusted stations refill what it freed */
	for (joined = 0, i = 0; i < 40; i++) {
		s.now += 10;
		for (f = 0; f < 15; f++)
			sim_frag(&s, i % 16, f, 1, 0);
		joined += sim_msdu(&s, 16, 6, 1);
	}
	CHECK(joined == 40, "a keyed client's MSDUs joined %u of 40 times against refilled untrusted queues", joined);

	/* past the limit the untrusted queues go, and an untrusted station may wait again */
	memset(&s, 0, sizeof(s));
	for (i = 0; i < 4; i++)
		for (f = 0; f < 16; f++)
			sim_frag(&s, i, f, 1, 0);
	CHECK(s.parked == SHARE, "four untrusted queues of 16 hold %u frames, not the share", s.parked);
	s.now += RTW_RX_DEFRAG_TIMEOUT_MS;
	CHECK(!sim_frag(&s, 16, 0, 1, 0), "an untrusted first fragment let in at the share inside the limit");
	s.now += 1;
	CHECK(sim_frag(&s, 16, 0, 1, 0), "an untrusted first fragment refused after the queues passed the limit");
	CHECK(s.parked == 1, "queues past the limit left behind: %u frames", s.parked);

	/* only trusted queues, inside the limit (an open network): a new one is refused, none is given up */
	memset(&s, 0, sizeof(s));
	for (i = 0; i < 4; i++)
		for (f = 0; f < 16; f++)
			sim_frag(&s, i, f, 1, 1);
	CHECK(s.parked == SHARE, "trusted queues hold %u frames, not the share", s.parked);
	f = s.dropped;
	CHECK(!sim_frag(&s, 16, 0, 1, 1), "a trusted first fragment let in at the share of trusted queues");
	CHECK(s.dropped == f, "a trusted queue given up inside the limit");
}

void test_defrag(unsigned long iters, u64 seed)
{
	struct t_rng r = { seed ? seed ^ 0xdef4 : 0x8ebc6af09c88c6e3ULL };

	test_follows_fixed();
	test_join();
	test_room_fixed();
	test_room_sim();
	test_follows_random(iters, &r);
}
