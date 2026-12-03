// SPDX-License-Identifier: GPL-2.0
/*
 * The USB RX aggregate parser (include/rtl8814a_rxparse.h) against crafted
 * and random aggregates.
 *
 * Every aggregate lives in a heap buffer of its exact size and every span the
 * parser hands out is read byte by byte, so a span past the transfer is an
 * address-sanitizer report. On top of that each walk is compared with a
 * second, independently written reading of the descriptor format (model_*),
 * and checked for progress, termination and one result per descriptor.
 */
#include "t.h"
#include "rtl8814a_rxparse.h"

/* ---- building aggregates ---- */

struct pktspec {
	u16 pkt_len;	/* descriptor length field, 14 bits */
	u8 drvinfo;	/* descriptor driver-info field, units of 8 bytes */
	u8 shift;
	u8 physt;
	u8 crc;
	u8 icv;
	u8 c2h;
	u8 rate;
	u8 nopad;	/* last packet: do not pad to 8 bytes */
};

struct aggbuf {
	u8 *b;
	size_t len, cap;
};

static void agg_room(struct aggbuf *a, size_t more)
{
	if (a->len + more > a->cap) {
		a->cap = (a->len + more) * 2 + 64;
		a->b = realloc(a->b, a->cap);
		if (!a->b)
			abort();
	}
}

static void put_le32(u8 *p, u32 v)
{
	p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24;
}

/* payload byte i of the packet starting at offset off: lets spans be identified */
static u8 pay_byte(size_t off, size_t i)
{
	return (u8)(0xa5 ^ (off * 131) ^ (i * 7));
}

static void agg_add(struct aggbuf *a, const struct pktspec *s)
{
	size_t off = a->len, body, total, i;
	u8 *d;

	body = (size_t)s->drvinfo * 8 + s->shift + s->pkt_len;
	total = RTL8814A_RXD_SIZE + body;
	if (!s->nopad)
		total = (total + 7) & ~(size_t)7;
	agg_room(a, total);
	d = a->b + off;
	memset(d, 0xee, total);
	put_le32(d, (s->pkt_len & 0x3fff) | ((u32)(s->crc & 1) << 14) | ((u32)(s->icv & 1) << 15)
		| ((u32)(s->drvinfo & 0xf) << 16) | ((u32)(s->shift & 3) << 24)
		| ((u32)(s->physt & 1) << 26) | 0x80700000u /* security, qos, bit 31: flags */);
	put_le32(d + 4, 0xffffffffu);
	put_le32(d + 8, ((u32)(s->c2h & 1) << 28) | 0x0fffffffu);
	put_le32(d + 12, (s->rate & 0x7f) | 0xffffff80u);
	put_le32(d + 16, 0xffffffffu);
	put_le32(d + 20, 0xffffffffu);
	for (i = 0; i < body; i++)
		d[RTL8814A_RXD_SIZE + i] = pay_byte(off, i);
	a->len += total;
}

/* ---- the second reading of the format ---- */

struct model_out {
	enum rtl8814a_rx_res res;
	size_t desc_off;
	size_t data_off;
	size_t phy_off;	/* 0: none */
	u32 len;
	size_t next_off;	/* offset of the next descriptor, or the buffer length */
};

struct cfg {
	u8 fcs_len, keep_fcs, pass_errors;
};

static u32 bits(const u8 *p, unsigned int word, unsigned int shift, unsigned int width)
{
	u32 v;
	unsigned int i;

	v = 0;
	for (i = 0; i < 4; i++)
		v |= (u32)p[word * 4 + i] << (8 * i);
	return (v >> shift) & ((1u << width) - 1);
}

/* returns 0 at the end of the walk */
static int model_next(const u8 *buf, size_t len, size_t *off, int *dead,
	const struct cfg *c, struct model_out *o)
{
	const u8 *d;
	size_t rem, need, adv;
	u32 pkt_len, drvinfo, shift, physt, crc, icv, c2h, rate;

	if (*dead || *off >= len)
		return 0;
	rem = len - *off;
	if (rem < 25)
		return 0;
	d = buf + *off;
	pkt_len = bits(d, 0, 0, 14);
	crc = bits(d, 0, 14, 1);
	icv = bits(d, 0, 15, 1);
	drvinfo = bits(d, 0, 16, 4) * 8;
	shift = bits(d, 0, 24, 2);
	physt = bits(d, 0, 26, 1);
	c2h = bits(d, 2, 28, 1);
	rate = bits(d, 3, 0, 7);

	memset(o, 0, sizeof(*o));
	o->desc_off = *off;
	need = 24 + (size_t)drvinfo + shift + pkt_len;
	if (pkt_len == 0 || need > rem) {
		o->res = RTL8814A_RX_BAD_CHAIN;
		*dead = 1;
		return 1;
	}
	adv = (need + 7) / 8 * 8;
	*off = (adv >= rem) ? len : *off + adv;
	o->next_off = *off;

	if (drvinfo != 0 && drvinfo != 32)
		o->res = RTL8814A_RX_BAD_DRVINFO;
	else if (pkt_len > 11454)
		o->res = RTL8814A_RX_BAD_LEN;
	else if (!c2h && rate > 0x53)
		o->res = RTL8814A_RX_BAD_RATE;
	else if (!c2h && physt && drvinfo == 0)
		o->res = RTL8814A_RX_BAD_PHYST;
	else if (crc && (!c->pass_errors || c2h || pkt_len < 10u + c->fcs_len))
		o->res = RTL8814A_RX_CRC_ERR;
	else if (icv && (!c->pass_errors || c2h || pkt_len < 10u + c->fcs_len))
		o->res = RTL8814A_RX_ICV_ERR;
	else if (!c2h && pkt_len < 10u + c->fcs_len)
		o->res = RTL8814A_RX_RUNT;
	else {
		o->res = c2h ? RTL8814A_RX_C2H : RTL8814A_RX_FRAME;
		o->data_off = o->desc_off + 24 + drvinfo + shift;
		o->len = pkt_len;
		if (!c2h && c->fcs_len && !c->keep_fcs)
			o->len -= c->fcs_len;
		if (!c2h && physt)
			o->phy_off = o->desc_off + 24;
	}
	return 1;
}

/* ---- one checked walk ---- */

struct walk_stats {
	unsigned long n[RTL8814A_RX_BAD_CHAIN + 1];
	unsigned long frames, c2h;
};

static void walk(const u8 *src, size_t len, const struct cfg *c, struct walk_stats *st)
{
	u8 *buf = t_exact(src, len);
	const u8 *end = buf + len;
	struct rtl8814a_rx_agg agg;
	struct rtl8814a_rx_pkt pkt;
	struct model_out m;
	enum rtl8814a_rx_res res;
	size_t moff = 0, steps = 0, max_steps = len / 32 + 2;
	const u8 *last_desc = NULL;
	int mdead = 0, mres;

	rtl8814a_rx_agg_init(&agg, buf, (u32)len, c->fcs_len, c->keep_fcs, c->pass_errors);
	for (;;) {
		memset(&pkt, 0x5a, sizeof(pkt));
		res = rtl8814a_rx_agg_next(&agg, &pkt);
		mres = model_next(buf, len, &moff, &mdead, c, &m);
		if (res == RTL8814A_RX_END) {
			CHECK(!mres, "parser ended at step %zu, the model has more (len %zu)", steps, len);
			break;
		}
		steps++;
		CHECK(steps <= max_steps, "no termination: %zu steps for %zu bytes", steps, len);
		if (steps > max_steps)
			break;
		CHECK(mres, "parser result %d at step %zu, the model ended (len %zu)", res, steps, len);
		if (!mres)
			break;
		CHECK(res == m.res, "step %zu: result %d, model %d", steps, res, m.res);
		if (st && res <= RTL8814A_RX_BAD_CHAIN)
			st->n[res]++;

		/* one result per descriptor, moving forward, descriptor inside the buffer */
		CHECK(pkt.desc >= buf && pkt.desc + RTL8814A_RXD_SIZE <= end, "descriptor outside the buffer");
		CHECK(!last_desc || pkt.desc > last_desc, "no forward progress");
		CHECK(pkt.desc == buf + m.desc_off, "descriptor at %zd, model %zu", pkt.desc - buf, m.desc_off);
		last_desc = pkt.desc;
		t_touch(pkt.desc, RTL8814A_RXD_SIZE);

		if (res == RTL8814A_RX_FRAME || res == RTL8814A_RX_C2H) {
			CHECK(pkt.data != NULL, "no data span");
			CHECK(pkt.data >= pkt.desc + RTL8814A_RXD_SIZE && pkt.data + pkt.len <= end,
				"data span outside the buffer");
			CHECK(pkt.len >= 1 && pkt.len <= RTL8814A_RX_MAX_PKT_LEN, "length %u", pkt.len);
			CHECK(pkt.data == buf + m.data_off && pkt.len == m.len,
				"data %zd+%u, model %zu+%u", pkt.data - buf, pkt.len, m.data_off, m.len);
			/* the span ends before the next descriptor */
			CHECK((size_t)(pkt.data - buf) + pkt.len <= m.next_off, "data overlaps the next packet");
			t_touch(pkt.data, pkt.len);
			/* what the driver does with it: copy exactly len bytes */
			{
				u8 *copy = t_exact(pkt.data, pkt.len);

				t_exact_free(copy, pkt.len);
			}
			CHECK(!!pkt.is_c2h == (res == RTL8814A_RX_C2H), "kind flag");
			if (res == RTL8814A_RX_C2H)
				CHECK(!pkt.crc_err && !pkt.icv_err, "corrupt firmware report handed on");
			if (res == RTL8814A_RX_FRAME) {
				CHECK(pkt.rate <= RTL8814A_RX_RATE_MAX, "rate 0x%x handed on", pkt.rate);
				CHECK(pkt.len >= 10u + (c->keep_fcs ? c->fcs_len : 0), "frame of %u bytes handed on", pkt.len);
				/* the receiver address, which is read from every frame */
				t_touch(pkt.data + 4, 6);
				if (!c->pass_errors)
					CHECK(!pkt.crc_err && !pkt.icv_err, "error frame handed on unasked");
				if (pkt.phy_status) {
					CHECK(pkt.phy_status == pkt.desc + RTL8814A_RXD_SIZE, "PHY status position");
					CHECK(pkt.phy_status + RTL8814A_RX_PHYST_SIZE <= pkt.data, "PHY status overlaps the frame");
					CHECK(pkt.drvinfo_sz == RTL8814A_RX_PHYST_SIZE, "PHY status with %u bytes of driver info", pkt.drvinfo_sz);
					t_touch(pkt.phy_status, RTL8814A_RX_PHYST_SIZE);
				}
				CHECK(!!pkt.phy_status == !!m.phy_off, "PHY status presence");
				if (st)
					st->frames++;
			} else {
				CHECK(pkt.phy_status == NULL, "PHY status on a firmware report");
				if (st)
					st->c2h++;
			}
		} else {
			CHECK(pkt.data == NULL && pkt.len == 0 && pkt.phy_status == NULL, "spans set on a skipped packet");
		}
	}
	/* the end is sticky */
	CHECK(rtl8814a_rx_agg_next(&agg, &pkt) == RTL8814A_RX_END, "walk resumed after its end");
	t_exact_free(buf, len);
}

static const struct cfg cfgs[] = {
	{ 4, 0, 0 },	/* station, AP */
	{ 4, 1, 1 },	/* monitor */
	{ 4, 0, 1 },	/* MP */
	{ 0, 0, 0 },	/* FCS not appended */
	{ 0, 1, 1 },
};

static void walk_all(const struct aggbuf *a, struct walk_stats *st)
{
	size_t i;

	for (i = 0; i < ARRAY_SIZE(cfgs); i++)
		walk(a->b, a->len, &cfgs[i], i == 0 ? st : NULL);
}

/* every prefix of the aggregate: a transfer cut anywhere */
static void walk_truncated(const struct aggbuf *a)
{
	size_t n, i;

	for (n = 0; n <= a->len; n++)
		for (i = 0; i < ARRAY_SIZE(cfgs); i++)
			walk(a->b, n, &cfgs[i], NULL);
}

/* ---- deterministic cases ---- */

static const struct pktspec good = { .pkt_len = 60, .drvinfo = 4, .physt = 1, .rate = 0x0b };

static void expect1(const struct pktspec *s, const struct cfg *c, enum rtl8814a_rx_res want,
	u32 want_len, const char *what)
{
	struct aggbuf a = { 0 };
	struct rtl8814a_rx_agg agg;
	struct rtl8814a_rx_pkt pkt;
	enum rtl8814a_rx_res res;
	u8 *buf;

	agg_add(&a, s);
	buf = t_exact(a.b, a.len);
	rtl8814a_rx_agg_init(&agg, buf, (u32)a.len, c->fcs_len, c->keep_fcs, c->pass_errors);
	res = rtl8814a_rx_agg_next(&agg, &pkt);
	CHECK(res == want, "%s: result %d, want %d", what, res, want);
	if (res == want && (want == RTL8814A_RX_FRAME || want == RTL8814A_RX_C2H))
		CHECK(pkt.len == want_len, "%s: length %u, want %u", what, pkt.len, want_len);
	t_exact_free(buf, a.len);
	walk_all(&a, NULL);
	free(a.b);
}

static void test_boundaries(void)
{
	static const struct cfg sta = { 4, 0, 0 }, mon = { 4, 1, 1 }, nofcs = { 0, 0, 0 };
	struct pktspec s;
	struct aggbuf a = { 0 };
	unsigned int i;
	char what[64];

	/* nothing, and remainders that cannot hold a packet */
	for (i = 0; i <= 24; i++) {
		u8 z[24] = { 0x01 };

		walk(z, i, &sta, NULL);
	}

	/* length field: 0 breaks the chain, 1..13 are runts, 14 is an ACK */
	for (i = 0; i <= 16; i++) {
		s = good;
		s.pkt_len = i;
		snprintf(what, sizeof(what), "pkt_len %u station", i);
		expect1(&s, &sta, i == 0 ? RTL8814A_RX_BAD_CHAIN : i < 14 ? RTL8814A_RX_RUNT : RTL8814A_RX_FRAME, i - 4, what);
		snprintf(what, sizeof(what), "pkt_len %u monitor", i);
		expect1(&s, &mon, i == 0 ? RTL8814A_RX_BAD_CHAIN : i < 14 ? RTL8814A_RX_RUNT : RTL8814A_RX_FRAME, i, what);
		/* no FCS appended: an ACK is 10 bytes, and less is still a runt */
		snprintf(what, sizeof(what), "pkt_len %u, no FCS", i);
		expect1(&s, &nofcs, i == 0 ? RTL8814A_RX_BAD_CHAIN : i < 10 ? RTL8814A_RX_RUNT : RTL8814A_RX_FRAME, i, what);
	}
	s = good;
	s.pkt_len = 11454;
	expect1(&s, &sta, RTL8814A_RX_FRAME, 11450, "largest MPDU");
	s.pkt_len = 11455;
	expect1(&s, &sta, RTL8814A_RX_BAD_LEN, 0, "one past the largest MPDU");
	s.pkt_len = 16383;
	expect1(&s, &sta, RTL8814A_RX_BAD_LEN, 0, "largest length field");

	/* driver info: only absent or one PHY status */
	for (i = 0; i <= 15; i++) {
		s = good;
		s.drvinfo = i;
		s.physt = 0;
		snprintf(what, sizeof(what), "drvinfo %u", i);
		expect1(&s, &sta, (i == 0 || i == 4) ? RTL8814A_RX_FRAME : RTL8814A_RX_BAD_DRVINFO, 56, what);
	}
	s = good;
	s.drvinfo = 0;
	expect1(&s, &sta, RTL8814A_RX_BAD_PHYST, 0, "PHY status flag without driver info");

	/* shift */
	for (i = 0; i <= 3; i++) {
		s = good;
		s.shift = i;
		expect1(&s, &sta, RTL8814A_RX_FRAME, 56, "shift");
	}

	/* rate */
	for (i = 0; i <= 0x7f; i++) {
		s = good;
		s.rate = i;
		snprintf(what, sizeof(what), "rate 0x%x", i);
		expect1(&s, &sta, i <= 0x53 ? RTL8814A_RX_FRAME : RTL8814A_RX_BAD_RATE, 56, what);
		s.c2h = 1;
		expect1(&s, &sta, RTL8814A_RX_C2H, 60, what);
	}

	/* error frames: only when asked for, never shorter than a frame */
	s = good;
	s.crc = 1;
	expect1(&s, &sta, RTL8814A_RX_CRC_ERR, 0, "CRC error, station");
	expect1(&s, &mon, RTL8814A_RX_FRAME, 60, "CRC error, monitor");
	s.pkt_len = 13;
	expect1(&s, &mon, RTL8814A_RX_CRC_ERR, 0, "short CRC error, monitor");
	s = good;
	s.icv = 1;
	expect1(&s, &sta, RTL8814A_RX_ICV_ERR, 0, "ICV error, station");
	expect1(&s, &mon, RTL8814A_RX_FRAME, 60, "ICV error, monitor");

	/* a firmware report flagged as corrupt is handed to nobody */
	s = good;
	s.c2h = 1;
	s.crc = 1;
	expect1(&s, &sta, RTL8814A_RX_CRC_ERR, 0, "C2H with CRC error, station");
	expect1(&s, &mon, RTL8814A_RX_CRC_ERR, 0, "C2H with CRC error, monitor");
	s.crc = 0;
	s.icv = 1;
	expect1(&s, &mon, RTL8814A_RX_ICV_ERR, 0, "C2H with ICV error, monitor");

	/* firmware reports: short ones are fine, no FCS to strip */
	s = good;
	s.c2h = 1;
	s.physt = 0;
	s.drvinfo = 0;
	for (i = 1; i <= 16; i++) {
		s.pkt_len = i;
		expect1(&s, &sta, RTL8814A_RX_C2H, i, "C2H length");
	}

	/* a bad packet costs itself only: the ones behind it still come out */
	{
		struct walk_stats st = { { 0 } };
		struct pktspec p;

		p = good; p.rate = 0x60; agg_add(&a, &p);
		agg_add(&a, &good);
		p = good; p.crc = 1; agg_add(&a, &p);
		agg_add(&a, &good);
		p = good; p.drvinfo = 7; agg_add(&a, &p);
		p = good; p.c2h = 1; p.pkt_len = 5; agg_add(&a, &p);
		p = good; p.pkt_len = 9; agg_add(&a, &p);
		p = good; p.drvinfo = 0; agg_add(&a, &p);
		p = good; p.pkt_len = 12000; agg_add(&a, &p);
		p = good; p.nopad = 1; p.pkt_len = 61; agg_add(&a, &p);
		walk_all(&a, &st);
		CHECK(st.frames == 3 && st.c2h == 1, "mixed aggregate: %lu frames, %lu reports", st.frames, st.c2h);
		CHECK(st.n[RTL8814A_RX_BAD_RATE] == 1 && st.n[RTL8814A_RX_CRC_ERR] == 1
			&& st.n[RTL8814A_RX_BAD_DRVINFO] == 1 && st.n[RTL8814A_RX_RUNT] == 1
			&& st.n[RTL8814A_RX_BAD_PHYST] == 1 && st.n[RTL8814A_RX_BAD_LEN] == 1
			&& st.n[RTL8814A_RX_BAD_CHAIN] == 0, "mixed aggregate: reasons");
		walk_truncated(&a);
		a.len = 0;
	}

	/* a full 40 KB transfer of the smallest frames */
	{
		struct walk_stats st = { { 0 } };
		struct pktspec p = { .pkt_len = 14, .rate = 4 };

		while (a.len + 40 <= 40960)
			agg_add(&a, &p);
		walk_all(&a, &st);
		CHECK(st.frames == 1024, "%lu frames in a full buffer", st.frames);
		a.len = 0;
	}

	/* a length that points past the transfer ends the walk, counted once */
	{
		struct walk_stats st = { { 0 } };

		agg_add(&a, &good);
		agg_add(&a, &good);
		agg_add(&a, &good);
		a.len -= 8;
		walk_all(&a, &st);
		CHECK(st.frames == 2 && st.n[RTL8814A_RX_BAD_CHAIN] == 1, "cut aggregate: %lu frames, %lu chain breaks",
			st.frames, st.n[RTL8814A_RX_BAD_CHAIN]);
	}
	free(a.b);
}

/* ---- random aggregates ---- */

static void rand_spec(struct t_rng *r, struct pktspec *s)
{
	static const u16 lens[] = { 0, 1, 4, 9, 10, 13, 14, 15, 24, 60, 1500, 1538, 11454, 11455, 16383 };
	u32 k = t_below(r, 100);

	memset(s, 0, sizeof(*s));
	s->pkt_len = (k < 60) ? 14 + t_below(r, 1600) : lens[t_below(r, ARRAY_SIZE(lens))];
	if (k >= 95)
		s->pkt_len = t_below(r, 16384);
	s->drvinfo = t_below(r, 10) ? (t_below(r, 2) ? 4 : 0) : t_below(r, 16);
	s->shift = t_below(r, 4) ? 0 : t_below(r, 4);
	s->physt = t_below(r, 20) ? (s->drvinfo == 4) : t_below(r, 2);
	s->crc = !t_below(r, 12);
	s->icv = !t_below(r, 25);
	s->c2h = !t_below(r, 10);
	s->rate = t_below(r, 15) ? t_below(r, 0x54) : t_below(r, 0x80);
}

void fuzz_agg_one(const u8 *data, size_t len)
{
	size_t i;

	for (i = 0; i < ARRAY_SIZE(cfgs); i++)
		walk(data, len, &cfgs[i], NULL);
}

static void fuzz_round(struct t_rng *r)
{
	struct aggbuf a = { 0 };
	struct pktspec s;
	u32 n = 1 + t_below(r, 12), mode = t_below(r, 10), i;

	if (mode == 0) {
		/* raw noise */
		a.len = t_below(r, 600);
		agg_room(&a, a.len);
		for (i = 0; i < a.len; i++)
			a.b[i] = (u8)t_rand(r);
	} else {
		for (i = 0; i < n; i++) {
			rand_spec(r, &s);
			if (a.len + 24 + 120 + 3 + s.pkt_len + 8 > 48000)
				break;
			s.nopad = (i == n - 1) && t_below(r, 2);
			agg_add(&a, &s);
		}
		if (mode <= 3 && a.len) {
			/* flip bits, mostly in descriptors */
			u32 flips = 1 + t_below(r, 6);

			for (i = 0; i < flips; i++) {
				size_t at = t_below(r, 3) ? (t_below(r, (u32)a.len) & ~(size_t)7) + t_below(r, 16)
					: t_below(r, (u32)a.len);

				if (at < a.len)
					a.b[at] ^= 1u << t_below(r, 8);
			}
		}
		if (mode == 4 && a.len)
			a.len = t_below(r, (u32)a.len + 1);	/* cut the transfer */
		if (mode == 5) {
			/* trailing garbage shorter than a descriptor */
			u32 extra = t_below(r, 25);

			agg_room(&a, extra);
			for (i = 0; i < extra; i++)
				a.b[a.len + i] = (u8)t_rand(r);
			a.len += extra;
		}
	}
	fuzz_agg_one(a.b, a.len);
	free(a.b);
}

void test_agg(unsigned long fuzz_iters, u64 seed)
{
	struct t_rng r = { seed ? seed : 0x9e3779b97f4a7c15ULL };
	unsigned long i;

	test_boundaries();
	for (i = 0; i < fuzz_iters; i++)
		fuzz_round(&r);
}
