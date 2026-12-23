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
#include "rtw_rx_frame.h"
#include "rtw_rx_mon_walk.h"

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

/* where the generator put a packet: what the parser must find, whatever it reads from the descriptor */
struct pktmeta {
	size_t desc_off, data_off, end_off;
	u16 pkt_len;
	u8 c2h;
	u8 pattern;	/* payload is the test pattern */
};

struct aggbuf {
	u8 *b;
	size_t len, cap;
	struct pktmeta *meta;	/* dropped (nmeta = 0) when bytes are changed behind the generator's back */
	size_t nmeta, capmeta;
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

/* when set, writes a packet's payload in place of the test pattern (the corpus) */
static void (*agg_payload_hook)(u8 *payload, size_t len, const struct pktspec *s);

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
	if (agg_payload_hook)
		agg_payload_hook(d + RTL8814A_RXD_SIZE + (size_t)s->drvinfo * 8 + s->shift, s->pkt_len, s);
	a->len += total;

	/* an aggregate restarted at a.len = 0, or cut: forget the packets behind this one */
	while (a->nmeta && a->meta[a->nmeta - 1].desc_off >= off)
		a->nmeta--;
	if (a->nmeta == a->capmeta) {
		a->capmeta = a->capmeta * 2 + 16;
		a->meta = realloc(a->meta, a->capmeta * sizeof(*a->meta));
		if (!a->meta)
			abort();
	}
	a->meta[a->nmeta].desc_off = off;
	a->meta[a->nmeta].data_off = off + RTL8814A_RXD_SIZE + (size_t)s->drvinfo * 8 + s->shift;
	a->meta[a->nmeta].end_off = off + RTL8814A_RXD_SIZE + body;
	a->meta[a->nmeta].pkt_len = s->pkt_len & 0x3fff;
	a->meta[a->nmeta].c2h = s->c2h & 1;
	a->meta[a->nmeta].pattern = !agg_payload_hook;
	a->nmeta++;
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

static void walk(const u8 *src, size_t len, const struct cfg *c, struct walk_stats *st,
	const struct aggbuf *spec)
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
				size_t k, body;
				const struct pktmeta *pm = NULL;

				/*
				 * The generator knows where it put this packet's
				 * payload and what is in it: the span must be that
				 * one, not merely one the model agrees with.
				 */
				for (k = 0; spec && k < spec->nmeta; k++)
					if (spec->meta[k].desc_off == (size_t)(pkt.desc - buf)) {
						pm = &spec->meta[k];
						break;
					}
				if (pm && pm->end_off <= len) {
					CHECK((size_t)(pkt.data - buf) == pm->data_off, "payload at %zd, generated at %zu",
						pkt.data - buf, pm->data_off);
					CHECK(pkt.len == pm->pkt_len - ((!pm->c2h && !c->keep_fcs) ? c->fcs_len : 0),
						"payload of %u bytes for a length field of %u", pkt.len, pm->pkt_len);
					CHECK(!!pkt.is_c2h == pm->c2h, "packet kind");
					body = pm->data_off - pm->desc_off - RTL8814A_RXD_SIZE;
					for (k = 0; pm->pattern && k < pkt.len; k++)
						if (copy[k] != pay_byte(pm->desc_off, body + k))
							break;
					CHECK(!pm->pattern || k == pkt.len, "payload byte %zu is not the generated one", k);
				}
				t_exact_free(copy, pkt.len);
			}
			CHECK(!!pkt.is_c2h == (res == RTL8814A_RX_C2H), "kind flag");
			if (res == RTL8814A_RX_C2H)
				CHECK(!pkt.crc_err && !pkt.icv_err, "corrupt firmware report handed on");
			if (res == RTL8814A_RX_FRAME) {
				CHECK(pkt.rate <= RTL8814A_RX_RATE_MAX, "rate 0x%x handed on", pkt.rate);
				CHECK(pkt.len >= 10u + (c->keep_fcs ? c->fcs_len : 0), "frame of %u bytes handed on", pkt.len);
				/*
				 * The mark the receive path reads: a walk for a monitor interface
				 * (keep_fcs), and the FCS bytes it left. A walk that only passes
				 * errors (the test mode) marks nothing, and the frames of a walk
				 * for no monitor go to their interface as they are.
				 */
				CHECK(pkt.for_monitor == c->keep_fcs, "frame marked %u by a walk that keeps the FCS: %u",
				      pkt.for_monitor, c->keep_fcs);
				CHECK(pkt.fcs_kept == (c->keep_fcs ? c->fcs_len : 0), "%u FCS bytes said kept, the walk kept %u",
				      pkt.fcs_kept, c->keep_fcs ? c->fcs_len : 0);
				if (!c->keep_fcs)
					CHECK(rtw_rx_mon_walk_fix(0, pkt.for_monitor, pkt.crc_err, pkt.icv_err, pkt.fcs_kept)
					      == RTW_RX_MON_WALK_ASIS, "a frame of a walk for no monitor changed at its interface");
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

/*
 * The same transfer walked for a monitor interface and for any other. Each
 * frame the first walk hands on is, at an interface that is not a monitor
 * (rtw_rx_mon_walk_fix()), what the second walk makes of its packet: dropped
 * for the same error, or the same bytes once the kept FCS is off. At a
 * monitor interface it stays as the first walk handed it on.
 */
static void walk_other(const u8 *buf, size_t len, const struct cfg *mon, const struct cfg *other)
{
	struct rtl8814a_rx_agg am, ao;
	struct rtl8814a_rx_pkt pm, po;
	enum rtl8814a_rx_res rm, ro;
	enum rtw_rx_mon_walk_res f;
	u32 got;

	rtl8814a_rx_agg_init(&am, buf, (u32)len, mon->fcs_len, mon->keep_fcs, mon->pass_errors);
	rtl8814a_rx_agg_init(&ao, buf, (u32)len, other->fcs_len, other->keep_fcs, other->pass_errors);
	for (;;) {
		rm = rtl8814a_rx_agg_next(&am, &pm);
		ro = rtl8814a_rx_agg_next(&ao, &po);
		if (rm == RTL8814A_RX_END || ro == RTL8814A_RX_END) {
			CHECK(rm == ro, "one walk ended, the other goes on with %d", rm == RTL8814A_RX_END ? ro : rm);
			break;
		}
		CHECK(pm.desc == po.desc, "the two walks read different packets");
		if (rm != RTL8814A_RX_FRAME) {
			CHECK(ro == rm, "a packet the walk for a monitor skips (%d) is %d for the other", rm, ro);
			continue;
		}
		CHECK(rtw_rx_mon_walk_fix(1, pm.for_monitor, pm.crc_err, pm.icv_err, pm.fcs_kept) == RTW_RX_MON_WALK_ASIS,
		      "a frame at a monitor interface changed");
		f = rtw_rx_mon_walk_fix(0, pm.for_monitor, pm.crc_err, pm.icv_err, pm.fcs_kept);
		switch (ro) {
		case RTL8814A_RX_FRAME:
			got = pm.len - (f == RTW_RX_MON_WALK_TRIM ? pm.fcs_kept : 0);
			CHECK(f == RTW_RX_MON_WALK_ASIS || f == RTW_RX_MON_WALK_TRIM,
			      "a frame the other walk hands on is dropped (%d)", f);
			CHECK(pm.data == po.data && got == po.len, "%u bytes once fixed, the other walk hands on %u", got, po.len);
			break;
		case RTL8814A_RX_CRC_ERR:
			CHECK(f == RTW_RX_MON_WALK_CRC_ERR, "an FCS error the other walk drops gives %d", f);
			break;
		case RTL8814A_RX_ICV_ERR:
			CHECK(f == RTW_RX_MON_WALK_ICV_ERR, "an ICV error the other walk drops gives %d", f);
			break;
		default:
			CHECK(0, "a frame the walk for a monitor hands on is %d for the other", ro);
			break;
		}
	}
}

/* the walks for a monitor interface beside the walks for any other, with and without an FCS appended */
static const struct cfg mon_fcs = { 4, 1, 1 }, other_fcs = { 4, 0, 0 }, mon_nofcs = { 0, 1, 1 }, other_nofcs = { 0, 0, 0 };

static void walk_all(const struct aggbuf *a, struct walk_stats *st)
{
	size_t i;

	for (i = 0; i < ARRAY_SIZE(cfgs); i++)
		walk(a->b, a->len, &cfgs[i], i == 0 ? st : NULL, a);
	walk_other(a->b, a->len, &mon_fcs, &other_fcs);
	walk_other(a->b, a->len, &mon_nofcs, &other_nofcs);
}

/* every prefix of the aggregate: a transfer cut anywhere */
static void walk_truncated(const struct aggbuf *a)
{
	size_t n, i;

	for (n = 0; n <= a->len; n++) {
		for (i = 0; i < ARRAY_SIZE(cfgs); i++)
			walk(a->b, n, &cfgs[i], NULL, a);
		walk_other(a->b, n, &mon_fcs, &other_fcs);
	}
}

/*
 * rtw_rx_mon_walk_fix() over every input: the interface's mode, the walk's
 * mark, the two errors and the FCS bytes kept. Only a marked frame at an
 * interface that is not a monitor changes; an FCS error goes first, as in
 * the walk.
 */
static void test_mon_walk_table(void)
{
	static const u8 kept[] = { 0, 4 };
	unsigned int rx_mon, mark, crc, icv, k;
	enum rtw_rx_mon_walk_res f, want;

	for (rx_mon = 0; rx_mon < 2; rx_mon++)
		for (mark = 0; mark < 2; mark++)
			for (crc = 0; crc < 2; crc++)
				for (icv = 0; icv < 2; icv++)
					for (k = 0; k < ARRAY_SIZE(kept); k++) {
						if (rx_mon || !mark)
							want = RTW_RX_MON_WALK_ASIS;
						else if (crc)
							want = RTW_RX_MON_WALK_CRC_ERR;
						else if (icv)
							want = RTW_RX_MON_WALK_ICV_ERR;
						else
							want = kept[k] ? RTW_RX_MON_WALK_TRIM : RTW_RX_MON_WALK_ASIS;
						f = rtw_rx_mon_walk_fix(rx_mon, mark, crc, icv, kept[k]);
						CHECK(f == want, "interface monitor %u, mark %u, FCS error %u, ICV error %u, %u FCS bytes: %d, want %d",
						      rx_mon, mark, crc, icv, kept[k], f, want);
					}
}

static unsigned int pipe_lost;

/*
 * One completed bulk-in transfer, as the completion handler treats it: the
 * rule decides whether it is walked at all. Returns 1 when it was.
 */
static int pipe_xfer(u8 *prev_full, const u8 *src, size_t len, size_t bufsz, struct walk_stats *st,
	const struct aggbuf *spec)
{
	int goes_on = rtl8814a_rx_xfer_goes_on(prev_full, (u32)len, (u32)bufsz);

	/* the handler's count of the transfers that were given up with something in them */
	pipe_lost += rtl8814a_rx_xfer_lost(goes_on, (u32)len);
	if (goes_on)
		return 0;
	/* shorter than a descriptor: the handler counts it and walks nothing */
	if (len >= RTL8814A_RXD_SIZE)
		walk(src, len, &cfgs[0], st, spec);
	return 1;
}

/*
 * One bulk-in transfer that completed with an error, as the completion
 * handler treats it: it is never walked, and it moves the pipe's state
 * (@overran: the status says the host dropped bytes it received).
 */
static int pipe_err(u8 *prev_full, size_t len, int overran)
{
	rtl8814a_rx_xfer_cut(prev_full, (u32)len, overran);
	return 0;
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
	free(a.meta);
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

		walk(z, i, &sta, NULL, NULL);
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

	/* a full RX buffer of the smallest frames: 40K, and the 60K of the default build */
	{
		static const size_t bufsz[] = { 40960, 61440 };
		size_t n;

		for (n = 0; n < ARRAY_SIZE(bufsz); n++) {
			struct walk_stats st = { { 0 } };
			struct pktspec p = { .pkt_len = 14, .rate = 4 };

			while (a.len + 40 <= bufsz[n])
				agg_add(&a, &p);
			CHECK(a.len == bufsz[n], "%zu bytes built", a.len);
			walk_all(&a, &st);
			CHECK(st.frames == bufsz[n] / 40, "%lu frames in a full %zu-byte buffer", st.frames, bufsz[n]);
			a.len = 0;
		}
	}

	/*
	 * A transfer the chip made longer than the RX buffer: the host fills
	 * the buffer and delivers the rest as the next transfer. The first
	 * walk loses the packet that was cut, once, and nothing before it.
	 * The second starts in the middle of that packet.
	 */
	{
		const size_t bufsz = 61440;
		struct walk_stats st = { { 0 } }, st2 = { { 0 } };
		struct pktspec p = { .pkt_len = 1500, .drvinfo = 4, .physt = 1, .rate = 0x2c };
		struct rtl8814a_rx_agg agg;
		struct rtl8814a_rx_pkt pkt;
		enum rtl8814a_rx_res res;
		unsigned long whole = 0;
		size_t cut_at, inner;
		u8 *rest;

		/* past the 48K threshold, then one maximum-size MPDU across the end of the buffer */
		while (a.len < 52000) {
			agg_add(&a, &p);
			whole++;
		}
		cut_at = a.len;
		p.pkt_len = RTL8814A_RX_MAX_PKT_LEN;
		agg_add(&a, &p);
		CHECK(a.len > bufsz && cut_at < bufsz - 64, "aggregate of %zu bytes, last packet at %zu", a.len, cut_at);

		walk(a.b, bufsz, &cfgs[0], &st, &a);
		CHECK(st.frames == whole && st.n[RTL8814A_RX_BAD_CHAIN] == 1,
			"buffer-full part: %lu of %lu frames, %lu chain breaks", st.frames, whole, st.n[RTL8814A_RX_BAD_CHAIN]);

		/* the rest is test-pattern payload: no descriptor, and the walk says so at its first step */
		rest = t_exact(a.b + bufsz, a.len - bufsz);
		rtl8814a_rx_agg_init(&agg, rest, (u32)(a.len - bufsz), 4, 0, 0);
		res = rtl8814a_rx_agg_next(&agg, &pkt);
		CHECK(rtl8814a_rx_res_not_desc(res), "rest of a cut packet: first result %d", res);
		t_exact_free(rest, a.len - bufsz);
		walk(a.b + bufsz, a.len - bufsz, &cfgs[0], &st2, NULL);
		CHECK(st2.frames == 0 && st2.c2h == 0, "rest of a cut packet: %lu frames, %lu reports handed on",
			st2.frames, st2.c2h);

		/*
		 * It is a sign only. A sender chooses the payload, so the bytes
		 * behind the cut can be a whole packet of their own: that rest
		 * starts with a descriptor like any other and its frame is handed
		 * on. Counting cannot tell it apart; only the first walk's lost
		 * packet and the full buffer show that it happened.
		 */
		inner = bufsz - (cut_at + RTL8814A_RXD_SIZE + 32);	/* payload offset that lands on the cut */
		{
			struct aggbuf in = { 0 };
			struct pktspec q = { .pkt_len = 200, .drvinfo = 4, .physt = 1, .rate = 0x0b };

			agg_add(&in, &q);
			memcpy(a.b + cut_at + RTL8814A_RXD_SIZE + 32 + inner, in.b, in.len);
			a.nmeta = 0;	/* bytes changed behind the generator's back */
			rest = t_exact(a.b + bufsz, a.len - bufsz);
			rtl8814a_rx_agg_init(&agg, rest, (u32)(a.len - bufsz), 4, 0, 0);
			res = rtl8814a_rx_agg_next(&agg, &pkt);
			CHECK(res == RTL8814A_RX_FRAME && !rtl8814a_rx_res_not_desc(res) && pkt.len == 196,
				"packet inside the cut packet: result %d, %u bytes", res, pkt.len);
			t_exact_free(rest, a.len - bufsz);
			free(in.b);
			free(in.meta);
		}

		/*
		 * So the transfer that completes behind a full one is not
		 * walked: neither the rest of the cut packet nor a packet a
		 * sender put inside it is handed on. The transfer after it
		 * starts with a packet again.
		 */
		{
			struct walk_stats s3 = { { 0 } };
			struct aggbuf nx = { 0 };
			u8 prev_full = 0;

			agg_add(&nx, &good);
			agg_add(&nx, &good);
			CHECK(pipe_xfer(&prev_full, a.b, bufsz, bufsz, &s3, NULL), "full transfer: not walked");
			CHECK(!pipe_xfer(&prev_full, a.b + bufsz, a.len - bufsz, bufsz, &s3, NULL),
				"rest of a full transfer: walked");
			CHECK(s3.frames == whole && s3.c2h == 0 && s3.n[RTL8814A_RX_BAD_CHAIN] == 1,
				"full transfer and its rest: %lu of %lu frames, %lu reports, %lu chain breaks",
				s3.frames, whole, s3.c2h, s3.n[RTL8814A_RX_BAD_CHAIN]);
			CHECK(pipe_xfer(&prev_full, nx.b, nx.len, bufsz, &s3, &nx), "transfer behind the rest: not walked");
			CHECK(s3.frames == whole + 2, "transfer behind the rest: %lu frames, want %lu", s3.frames, whole + 2);
			free(nx.b);
			free(nx.meta);
		}
		a.len = 0;
	}

	/*
	 * Which transfers of a pipe are walked: all but the ones that complete
	 * behind a full one. A full one behind a full one goes on in the next
	 * as well; one of no bytes ends a transfer that was exactly as long as
	 * the buffer, and is the rest that is skipped.
	 */
	{
		/*
		 * lost: the skipped ones that held something. Not the transfer
		 * of no bytes that ends an exact fit, nor one too short for a
		 * descriptor; a descriptor's length is enough.
		 */
		static const struct {
			size_t bufsz;
			size_t len[5];
			u8 walked[5];
			unsigned int n;
			unsigned int lost;
		} seq[] = {
			{ 61440, { 100, 200, 300 }, { 1, 1, 1 }, 3, 0 },
			{ 61440, { 61440, 72, 300 }, { 1, 0, 1 }, 3, 1 },
			{ 61440, { 61440, 0, 300, 61440, 8 }, { 1, 0, 1, 1, 0 }, 5, 0 },
			{ 61440, { 61440, 61440, 61440, 16, 40 }, { 1, 0, 0, 0, 1 }, 5, 2 },
			{ 61440, { 61439, 300, 61432, 40 }, { 1, 1, 1, 1 }, 4, 0 },
			{ 40960, { 40960, 300, 40952, 40 }, { 1, 0, 1, 1 }, 4, 1 },
			{ 40960, { 300, 40960, 40960, 40 }, { 1, 1, 0, 0 }, 4, 2 },
			{ 61440, { 61440, 24, 61440, 23 }, { 1, 0, 1, 0 }, 4, 1 },
		};
		struct pktspec p = { .pkt_len = 14, .rate = 4 };
		size_t n;

		/* any bytes do: only the lengths decide */
		while (a.len < 61440)
			agg_add(&a, &p);
		for (n = 0; n < ARRAY_SIZE(seq); n++) {
			u8 prev_full = 0;

			pipe_lost = 0;
			for (i = 0; i < seq[n].n; i++)
				CHECK(pipe_xfer(&prev_full, a.b, seq[n].len[i], seq[n].bufsz, NULL, NULL)
					== seq[n].walked[i], "pipe %zu, transfer %u of %zu bytes: want walked %d",
					n, i, seq[n].len[i], seq[n].walked[i]);
			CHECK(pipe_lost == seq[n].lost, "pipe %zu: %u transfers counted as lost, want %u",
				n, pipe_lost, seq[n].lost);
		}

		/*
		 * The chip is initialized again behind a full transfer (a
		 * suspend, a power save): the first transfer after that is a
		 * whole one and is walked. A stop of the pipe alone is no
		 * event here: the transfer behind it is still skipped.
		 */
		{
			u8 prev_full = 0;

			pipe_lost = 0;
			CHECK(pipe_xfer(&prev_full, a.b, 61440, 61440, NULL, NULL), "full transfer: not walked");
			rtl8814a_rx_xfer_restart(&prev_full);
			CHECK(pipe_xfer(&prev_full, a.b, 300, 61440, NULL, NULL),
				"first transfer after the chip was initialized again: not walked");
			CHECK(pipe_xfer(&prev_full, a.b, 61440, 61440, NULL, NULL), "full transfer: not walked");
			CHECK(!pipe_xfer(&prev_full, a.b, 300, 61440, NULL, NULL),
				"transfer behind a full one, the chip not initialized again: walked");
			CHECK(pipe_lost == 1, "%u transfers counted as lost, want 1", pipe_lost);
		}

		/*
		 * A transfer that ends in an error after some of its bytes
		 * came, or with a status that says the host dropped bytes it
		 * received, is a cut: the chip's next bytes may be the rest of
		 * a packet, and the transfer that completes next is not walked.
		 * An error with nothing delivered and no dropped bytes moves
		 * nothing. A cut only ever sets the state: a failed transfer
		 * behind it leaves it set. The skip behind a cut is not one
		 * behind a full transfer and is not counted as one.
		 */
		{
			enum { OK, ERR, OVR };
			static const struct {
				u8 kind[6];
				size_t len[6];
				u8 walked[6];
				unsigned int n;
				unsigned int lost;
			} cut[] = {
				/* bytes, then an error: the next one is not walked, the one after it is */
				{ { OK, ERR, OK, OK }, { 300, 1024, 300, 300 }, { 1, 0, 0, 1 }, 4, 0 },
				/* an error with nothing delivered costs nothing */
				{ { OK, ERR, OK, OK }, { 300, 0, 300, 300 }, { 1, 0, 1, 1 }, 4, 0 },
				/* the host dropped what it received: a cut whatever the length */
				{ { OK, OVR, OK, OK }, { 300, 0, 300, 300 }, { 1, 0, 0, 1 }, 4, 0 },
				/* behind a full one, an error with nothing delivered keeps the skip */
				{ { OK, ERR, OK, OK }, { 61440, 0, 300, 300 }, { 1, 0, 0, 1 }, 4, 1 },
				/* set only: a second failed transfer with nothing delivered does not clear it */
				{ { OK, ERR, ERR, OK, OK }, { 300, 512, 0, 300, 300 }, { 1, 0, 0, 0, 1 }, 5, 0 },
				/* behind a full one, an error after bytes: the skip is the cut's */
				{ { OK, ERR, OK, OK }, { 61440, 512, 300, 300 }, { 1, 0, 0, 1 }, 4, 0 },
				/* a full one behind a cut: skipped, and the one behind it too */
				{ { OK, ERR, OK, OK, OK }, { 300, 512, 61440, 300, 300 }, { 1, 0, 0, 0, 1 }, 5, 1 },
				/* the transfer of no bytes behind a cut is the skipped one */
				{ { OK, ERR, OK, OK }, { 300, 512, 0, 300 }, { 1, 0, 0, 1 }, 4, 0 },
			};
			size_t m;

			for (m = 0; m < ARRAY_SIZE(cut); m++) {
				u8 prev_full = 0;

				pipe_lost = 0;
				for (i = 0; i < cut[m].n; i++) {
					int w = cut[m].kind[i] == OK ?
						pipe_xfer(&prev_full, a.b, cut[m].len[i], 61440, NULL, NULL) :
						pipe_err(&prev_full, cut[m].len[i], cut[m].kind[i] == OVR);

					CHECK(w == cut[m].walked[i], "cut %zu, transfer %u (%s, %zu bytes): want walked %d",
					      m, i, cut[m].kind[i] == OK ? "no error" : cut[m].kind[i] == OVR ?
					      "bytes dropped" : "error", cut[m].len[i], cut[m].walked[i]);
				}
				CHECK(pipe_lost == cut[m].lost, "cut %zu: %u transfers counted as lost behind a full one, want %u",
				      m, pipe_lost, cut[m].lost);
			}

			/* the chip initialized again behind a cut: the first transfer is walked */
			{
				u8 prev_full = 0;

				pipe_err(&prev_full, 512, 0);
				rtl8814a_rx_xfer_restart(&prev_full);
				CHECK(pipe_xfer(&prev_full, a.b, 300, 61440, NULL, NULL),
				      "first transfer after the chip was initialized again behind a cut: not walked");
			}
		}
		a.len = 0;
	}

	/* which results say "this was no descriptor" */
	{
		static const struct { enum rtl8814a_rx_res res; int not_desc; } r[] = {
			{ RTL8814A_RX_END, 0 }, { RTL8814A_RX_FRAME, 0 }, { RTL8814A_RX_C2H, 0 },
			{ RTL8814A_RX_BAD_DRVINFO, 1 }, { RTL8814A_RX_BAD_LEN, 1 }, { RTL8814A_RX_BAD_RATE, 1 },
			{ RTL8814A_RX_BAD_PHYST, 1 }, { RTL8814A_RX_CRC_ERR, 0 }, { RTL8814A_RX_ICV_ERR, 0 },
			{ RTL8814A_RX_RUNT, 0 }, { RTL8814A_RX_BAD_CHAIN, 1 },
		};
		size_t n;

		for (n = 0; n < ARRAY_SIZE(r); n++)
			CHECK(!!rtl8814a_rx_res_not_desc(r[n].res) == r[n].not_desc, "result %d", r[n].res);
		CHECK(ARRAY_SIZE(r) == RTL8814A_RX_BAD_CHAIN + 1, "a result without a row");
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
	free(a.meta);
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
		walk(data, len, &cfgs[i], NULL, NULL);
}

static void fuzz_round(struct t_rng *r)
{
	struct aggbuf a = { 0 };
	struct pktspec s;
	u32 n = 1 + t_below(r, 12), mode = t_below(r, 10), i;

	if (mode == 0) {
		/* raw noise */
		a.len = t_below(r, 600);
		a.nmeta = 0;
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
			a.nmeta = 0;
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
	if (a.nmeta)
		walk_all(&a, NULL);
	else
		fuzz_agg_one(a.b, a.len);
	free(a.b);
	free(a.meta);
}

void test_agg(unsigned long fuzz_iters, u64 seed)
{
	struct t_rng r = { seed ? seed : 0x9e3779b97f4a7c15ULL };
	unsigned long i;

	test_boundaries();
	test_mon_walk_table();
	for (i = 0; i < fuzz_iters; i++)
		fuzz_round(&r);
}

/* ---- a corpus for the driver's rx_selftest proc node (debug builds) ---- */

/*
 * The same aggregates, written to files with what each must lead to, for a
 * replay through the real RX path on hardware. The payloads are 802.11
 * frames nothing reacts to: a transmitter and a BSSID no network has, no
 * authentication, association, deauthentication or action frames, and no
 * firmware report of a known ID with a length its handler would accept.
 * Behind them come management frames written out one by one (see
 * corpus_mgmt()).
 *
 * manifest.txt: "B <file> <class> <bytes>" per transfer, then its "E <mode>
 * <counter>=<n>..." lines (what ethtool -S must move by in monitor and in
 * station mode) and its "F <bytes> <crc32>" lines (the frames a monitor
 * capture must show, in order). Class "all" is replayed in both modes,
 * "monitor" in monitor mode only, "bss" on an associated interface with the
 * addresses of the "A <name> <address>" lines replaced (and in monitor mode
 * as it is).
 */
static struct t_rng corpus_rng;

static void corpus_payload(u8 *p, size_t len, const struct pktspec *s)
{
	static const u8 fc[][2] = {
		{ 0x08, 0x02 },	/* data from the DS */
		{ 0x88, 0x02 },	/* QoS data */
		{ 0x88, 0x82 },	/* QoS data with HT Control */
		{ 0x08, 0x03 },	/* data, four addresses */
		{ 0x48, 0x02 },	/* null */
		{ 0x08, 0x42 },	/* protected data */
		{ 0x40, 0x00 },	/* probe request */
		{ 0x60, 0x00 },	/* timing advertisement: fixed fields, and no handler */
		{ 0x40, 0x04 },	/* probe request, more fragments */
		{ 0xb4, 0x00 },	/* RTS */
		{ 0x84, 0x00 },	/* block ack request */
		{ 0xd4, 0x00 },	/* ACK */
		{ 0xc4, 0x00 },	/* CTS */
		{ 0x09, 0x02 },	/* protocol version 1 */
		{ 0x3c, 0x00 },	/* extension frame (and no firmware report ID, should a bit flip make it one) */
	};
	static const u8 c2h_id[] = { 0x7e, 0x7e, 0x0c, 0xfe, 0x04, 0x0d };
	static const u8 c2h_max[] = { 60, 255, 3, 11, 5, 4 };	/* longest payload still harmless */
	u8 hdr[30];
	size_t i;
	u32 k;

	for (i = 0; i < len; i++)
		p[i] = (u8)(0x30 + (i % 61));

	if (s->c2h) {
		k = t_below(&corpus_rng, ARRAY_SIZE(c2h_id));
		if (len >= 1)
			p[0] = c2h_id[k];
		/* a known ID with enough payload for its handler: make it an unknown one */
		if (len >= 1 && len > 2u + c2h_max[k])
			p[0] = 0x7e;
		return;
	}

	k = t_below(&corpus_rng, ARRAY_SIZE(fc));
	memset(hdr, 0, sizeof(hdr));
	hdr[0] = fc[k][0];
	hdr[1] = fc[k][1];
	/* RA: broadcast for the management frames, else a station that does not exist */
	memset(hdr + 4, (hdr[0] & 0x0c) == 0 ? 0xff : 0x00, 6);
	if ((hdr[0] & 0x0c) != 0) {
		hdr[4] = 0x02;
		hdr[9] = 0x01;
	}
	hdr[10] = 0x02; hdr[15] = 0x02;	/* TA 02:00:00:00:00:02 */
	hdr[16] = 0x02; hdr[21] = 0x03;	/* address 3 02:00:00:00:00:03 */
	memcpy(p, hdr, len < sizeof(hdr) ? len : sizeof(hdr));
}

/* ---- received management frames, for the same replay ---- */

static void corpus_write(const char *dir, FILE *mf, unsigned int idx, const char *class, const struct aggbuf *a);

/*
 * Frames with the lengths the handlers of received management frames must
 * not trust: action frames whose body ends before the fields of their
 * category and action code, beacons and probe responses whose last element
 * is shorter than what its reader takes from it.
 *
 * Two kinds. Class "all": from a transmitter no network has, to the
 * broadcast address, so that every interface takes them up to the handler
 * and nothing answers. Class "bss": the same from the access point the
 * interface is associated with. The corpus cannot know that address, nor
 * the interface's own: it writes the two placeholders below (manifest
 * lines "A"), and whoever replays the class puts the real addresses in
 * their place.
 */
static const u8 corpus_bc[6] = { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff };
static const u8 corpus_nobody[6] = { 0x02, 0x00, 0x00, 0x00, 0x00, 0x03 };
static const u8 corpus_own[6] = { 0x02, 0x00, 0x00, 0x00, 0x00, 0xa1 };	/* placeholder: the interface */
static const u8 corpus_ap[6] = { 0x02, 0x00, 0x00, 0x00, 0x00, 0xb5 };	/* placeholder: its access point */

static const u8 *corpus_frame;	/* the frame the next packet carries; 4 bytes of FCS follow it */

static void corpus_frame_payload(u8 *p, size_t len, const struct pktspec *s)
{
	size_t i;

	(void)s;
	for (i = 0; i < len; i++)
		p[i] = (u8)(0x30 + (i % 61));
	memcpy(p, corpus_frame, len - 4);
}

static void corpus_add_frame(struct aggbuf *a, const u8 *f, size_t len)
{
	static unsigned int n;
	struct pktspec s;

	memset(&s, 0, sizeof(s));
	s.pkt_len = (u16)(len + 4);
	s.rate = (u8)(4 + n++ % 12);
	corpus_frame = f;
	agg_add(a, &s);
}

static size_t corpus_mgmt_hdr(u8 *f, u8 fc0, const u8 *ra, const u8 *ta)
{
	static u16 seq;

	memset(f, 0, 24);
	f[0] = fc0;
	memcpy(f + 4, ra, 6);
	memcpy(f + 10, ta, 6);
	memcpy(f + 16, ta, 6);
	seq = (seq + 1) & 0xfff;
	f[22] = (u8)(seq << 4);	/* fragment 0 */
	f[23] = (u8)(seq >> 4);
	return 24;
}

struct corpus_action {
	u8 category, action;
	u8 pass;	/* also the shortest body its handler takes, and one byte more */
};

/*
 * The action frames of a list, each with every body length from none to
 * one short of what rtw_rx_action_min_body() asks for it, 12 to a transfer.
 */
static void corpus_actions(const char *dir, FILE *mf, unsigned int *idx, const char *class, struct aggbuf *a,
	const struct corpus_action *list, size_t n, const u8 *ra, const u8 *ta)
{
	u8 f[24 + 16];
	size_t i, k, len, max, count = 0;

	a->len = 0;
	for (i = 0; i < n; i++) {
		max = rtw_rx_action_min_body(list[i].category, list[i].action);
		max = list[i].pass ? max + 1 : max - 1;
		for (len = 0; len <= max; len++) {
			corpus_mgmt_hdr(f, i % 5 == 4 ? 0xe0 : 0xd0, ra, ta);	/* some as action no ack */
			f[24] = list[i].category;
			f[25] = list[i].action;
			for (k = 2; k < 16; k++)
				f[24 + k] = (u8)(0x60 + k);	/* no OUI anything knows */
			corpus_add_frame(a, f, 24 + len);
			if (++count % 12 == 0) {
				corpus_write(dir, mf, (*idx)++, class, a);
				a->len = 0;
			}
		}
	}
	if (a->len)
		corpus_write(dir, mf, (*idx)++, class, a);
}

/* elements that end a beacon with less than their reader takes; each is the last element of its frame */
static const struct { u8 id, len; u8 body[8]; } corpus_tail[] = {
	{ 61, 1, { 6 } },				/* HT operation: no width byte */
	{ 61, 0, { 0 } },				/* HT operation: nothing */
	{ 199, 0, { 0 } },				/* operating mode notification: nothing */
	{ 221, 5, { 0x00, 0x50, 0xf2, 0x02, 0x01 } },	/* a vendor element that ends inside the WMM OUI and subtype */
	{ 221, 3, { 0x00, 0x50, 0xf2 } },		/* a vendor element that is its OUI */
	{ 5, 1, { 0 } },				/* TIM: the DTIM count alone */
	{ 42, 0, { 0 } },				/* ERP: nothing */
	{ 221, 8, { 0x50, 0x6f, 0x9a, 0x09, 12, 1, 0, 0x33 } },	/* Wi-Fi Direct: a Notice of Absence of one byte */
	{ 221, 7, { 0x50, 0x6f, 0x9a, 0x09, 12, 0, 0 } },	/* Wi-Fi Direct: an empty Notice of Absence */
	{ 192, 1, { 1 } },				/* VHT operation: the width alone */
	{ 3, 0, { 0 } },				/* DSSS parameter set: nothing */
};

/*
 * A beacon or probe response (fc0) that ends with element t of
 * corpus_tail. Its HT capabilities element is one byte short on purpose:
 * rtw_get_bcn_keys() then gives up on the frame, so one sent in the name
 * of the associated access point is not taken for a change of that
 * network, and the per-element handlers still walk it.
 */
static size_t corpus_beacon(u8 *f, u8 fc0, const u8 *ta, size_t t)
{
	size_t n = corpus_mgmt_hdr(f, fc0, corpus_bc, ta), k;

	for (k = 0; k < 12; k++)
		f[n++] = (u8)(0x30 + k);	/* timestamp, interval, capability */
	f[n++] = 0;				/* SSID */
	f[n++] = 1;
	f[n++] = 'x';
	f[n++] = 45;				/* HT capabilities, 25 bytes */
	f[n++] = 25;
	memset(f + n, 0, 25);
	n += 25;
	f[n++] = corpus_tail[t].id;
	f[n++] = corpus_tail[t].len;
	memcpy(f + n, corpus_tail[t].body, corpus_tail[t].len);
	return n + corpus_tail[t].len;
}

static void corpus_mgmt(const char *dir, FILE *mf, unsigned int *idx, struct aggbuf *a)
{
	/* handlers that do nothing for a frame to the broadcast address from a station they do not know */
	static const struct corpus_action all[] = {
		{ 0, 4, 1 }, { 3, 0, 1 }, { 3, 1, 1 }, { 3, 2, 1 }, { 4, 0, 1 }, { 4, 5, 1 }, { 4, 9, 1 },
		{ 7, 1, 1 }, { 8, 1, 1 }, { 8, 0, 0 }, { 17, 0, 1 }, { 21, 1, 1 }, { 0x7f, 9, 1 }, { 0x30, 0, 1 },
	};
	/*
	 * To the interface from its access point: categories that need no
	 * protection on a link with management frame protection, and a
	 * whole frame only where the handler of a station does nothing
	 * with it (SM power save, a vendor frame of an unknown OUI).
	 */
	static const struct corpus_action bss[] = {
		{ 4, 0, 0 }, { 4, 5, 0 }, { 4, 9, 0 }, { 7, 1, 1 }, { 21, 1, 0 }, { 21, 2, 0 }, { 0x7f, 9, 1 },
	};
	u8 f[24 + 12 + 3 + 27 + 2 + 8 + 4];
	size_t t, k, n;

	fprintf(mf, "A own %02x%02x%02x%02x%02x%02x\n", corpus_own[0], corpus_own[1], corpus_own[2],
		corpus_own[3], corpus_own[4], corpus_own[5]);
	fprintf(mf, "A ap %02x%02x%02x%02x%02x%02x\n", corpus_ap[0], corpus_ap[1], corpus_ap[2],
		corpus_ap[3], corpus_ap[4], corpus_ap[5]);
	agg_payload_hook = corpus_frame_payload;

	corpus_actions(dir, mf, idx, "all", a, all, ARRAY_SIZE(all), corpus_bc, corpus_nobody);
	a->len = 0;
	for (t = 0; t < ARRAY_SIZE(corpus_tail); t++) {
		n = corpus_beacon(f, 0x80, corpus_nobody, t);
		corpus_add_frame(a, f, n);
		n = corpus_beacon(f, 0x50, corpus_nobody, t);
		corpus_add_frame(a, f, n);
		/* and with the element cut by the end of the frame */
		if (corpus_tail[t].len)
			corpus_add_frame(a, f, n - 1);
	}
	corpus_write(dir, mf, (*idx)++, "all", a);

	corpus_actions(dir, mf, idx, "bss", a, bss, ARRAY_SIZE(bss), corpus_own, corpus_ap);
	/*
	 * update_beacon_info() runs for one beacon in 16 of the access
	 * point's: 16 of each in a row, so that every kind gets its turn.
	 */
	for (t = 0; t < ARRAY_SIZE(corpus_tail); t++) {
		a->len = 0;
		for (k = 0; k < 16; k++) {
			n = corpus_beacon(f, 0x80, corpus_ap, t);
			corpus_add_frame(a, f, n);
		}
		corpus_write(dir, mf, (*idx)++, "bss", a);
	}
}

static u32 crc32_ieee(const u8 *p, size_t len)
{
	u32 crc = 0xffffffffu;
	size_t i;
	int b;

	for (i = 0; i < len; i++) {
		crc ^= p[i];
		for (b = 0; b < 8; b++)
			crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1)));
	}
	return ~crc;
}

enum { C_AGG_CHAIN, C_DRVINFO, C_LEN, C_RATE, C_PHYST, C_RUNT, C_CRC, C_ICV, C_C2H_DESC, C_C2H_LEN,
	C_HDR_SHORT, C_MGMT_FRAG, C_MGMT_SHORT, C_DATA_SHORT, C_GROUP_TA, C_NUM };
static const char *const counter_name[C_NUM] = {
	"rx_drop_agg_chain", "rx_drop_desc_drvinfo", "rx_drop_desc_len", "rx_drop_desc_rate",
	"rx_drop_desc_physt", "rx_drop_runt", "rx_skip_crc_err", "rx_skip_icv_err", "rx_skip_c2h_desc",
	"rx_skip_c2h_len", "rx_drop_hdr_short", "rx_drop_mgmt_frag", "rx_drop_mgmt_short", "rx_drop_data_short",
	"rx_drop_group_ta",
};

/* what the driver counts for this transfer, and in monitor mode hands to the stack */
static void corpus_expect(FILE *mf, const u8 *buf, size_t len, const struct cfg *c, const char *mode)
{
	unsigned long n[C_NUM] = { 0 };
	struct model_out m;
	size_t off = 0;
	int dead = 0, i, monitor = c->keep_fcs;
	const u8 *d;
	u8 is_c2h;

	while (model_next(buf, len, &off, &dead, c, &m)) {
		d = buf + m.desc_off;
		is_c2h = (d[11] >> 4) & 1;
		switch (m.res) {
		case RTL8814A_RX_BAD_CHAIN: n[C_AGG_CHAIN]++; break;
		case RTL8814A_RX_BAD_DRVINFO: n[is_c2h ? C_C2H_DESC : C_DRVINFO]++; break;
		case RTL8814A_RX_BAD_LEN: n[is_c2h ? C_C2H_DESC : C_LEN]++; break;
		case RTL8814A_RX_BAD_RATE: n[C_RATE]++; break;
		case RTL8814A_RX_BAD_PHYST: n[C_PHYST]++; break;
		case RTL8814A_RX_RUNT: n[C_RUNT]++; break;
		case RTL8814A_RX_CRC_ERR: n[is_c2h ? C_C2H_DESC : C_CRC]++; break;
		case RTL8814A_RX_ICV_ERR: n[is_c2h ? C_C2H_DESC : C_ICV]++; break;
		case RTL8814A_RX_C2H: {
			struct rtl8814a_c2h c2h;

			if (rtl8814a_c2h_parse(buf + m.data_off, m.len, &c2h) != RTL8814A_C2H_OK)
				n[C_C2H_LEN]++;
			break;
		}
		case RTL8814A_RX_FRAME:
			if (monitor && bits(d, 0, 14, 1)) {
				/*
				 * The parser hands a frame with an FCS error on in monitor mode,
				 * and the interface gets it only when it asked (iw dev <if> set
				 * monitor fcsfail). The corpus is for an interface that did not.
				 */
				n[C_CRC]++;
			} else if (monitor) {
				fprintf(mf, "F %u %08x\n", m.len, crc32_ieee(buf + m.data_off, m.len));
			} else {
				const u8 *f = buf + m.data_off;
				struct rtw_rx_hdr h;

				switch (rtw_rx_hdr_parse(f, m.len, &h)) {
				case RTW_RX_HDR_SHORT: n[C_HDR_SHORT]++; break;
				case RTW_RX_HDR_MGMT_SHORT: n[C_MGMT_SHORT]++; break;
				case RTW_RX_HDR_DATA_SHORT: n[C_DATA_SHORT]++; break;
				case RTW_RX_HDR_GROUP_TA: n[C_GROUP_TA]++; break;
				case RTW_RX_HDR_OK:
					if (h.type != RTW_RX_FTYPE_MGMT)
						break;
					/* a management fragment: More Fragments or a fragment number */
					if ((f[1] & 0x04) || (f[22] & 0x0f))
						n[C_MGMT_FRAG]++;
					/*
					 * an action frame (or action no ack) that gets to OnAction(), which is one
					 * to the broadcast address or to the interface: its body must hold what
					 * the handler of its category and action code reads
					 */
					else if (((f[0] & 0xf0) == 0xd0 || (f[0] & 0xf0) == 0xe0)
						 && (!memcmp(f + 4, corpus_bc, 6) || !memcmp(f + 4, corpus_own, 6))
						 && !rtw_rx_action_body_ok(f + 24, m.len - 24))
						n[C_MGMT_SHORT]++;
					break;
				default:
					break;
				}
			}
			break;
		default:
			break;
		}
	}
	fprintf(mf, "E %s", mode);
	for (i = 0; i < C_NUM; i++)
		fprintf(mf, " %s=%lu", counter_name[i], n[i]);
	fputc('\n', mf);
}

static void corpus_write(const char *dir, FILE *mf, unsigned int idx, const char *class, const struct aggbuf *a)
{
	static const struct cfg sta = { 4, 0, 0 }, mon = { 4, 1, 1 };
	char path[512];
	FILE *f;

	snprintf(path, sizeof(path), "%s/b%03u.bin", dir, idx);
	f = fopen(path, "wb");
	if (!f || fwrite(a->b, 1, a->len, f) != a->len) {
		perror(path);
		exit(2);
	}
	fclose(f);
	fprintf(mf, "B b%03u.bin %s %zu\n", idx, class, a->len);
	corpus_expect(mf, a->b, a->len, &mon, "monitor");
	corpus_expect(mf, a->b, a->len, &sta, "sta");
	/* and the parser itself must agree with all of it */
	walk_all(a, NULL);
}

void corpus_agg(const char *dir, u64 seed)
{
	struct t_rng r = { seed ? seed : 0x452821e638d01377ULL };
	struct aggbuf a = { 0 };
	struct pktspec s;
	char path[512];
	unsigned int idx = 0, i, n, k;
	FILE *mf;

	snprintf(path, sizeof(path), "%s/manifest.txt", dir);
	mf = fopen(path, "w");
	if (!mf) {
		perror(path);
		exit(2);
	}
	corpus_rng.s = r.s ^ 0x5851f42d4c957f2dULL;
	agg_payload_hook = corpus_payload;

	/* every length around the frame and header minimums, alone and well-formed otherwise */
	for (i = 1; i <= 40; i++) {
		a.len = 0;
		for (k = 0; k < 12; k++) {
			memset(&s, 0, sizeof(s));
			s.pkt_len = (u16)i;
			s.rate = (u8)(4 + k);
			s.drvinfo = (k & 1) ? 4 : 0;
			s.physt = s.drvinfo == 4;
			agg_add(&a, &s);
		}
		corpus_write(dir, mf, idx++, "all", &a);
	}
	/* mixed aggregates: every kind of bad descriptor between good frames */
	for (i = 0; i < 120; i++) {
		a.len = 0;
		n = 2 + t_below(&r, 14);
		for (k = 0; k < n; k++) {
			rand_spec(&r, &s);
			if (s.pkt_len > 2000 && t_below(&r, 8))
				s.pkt_len = (u16)(14 + t_below(&r, 400));
			if (a.len + 24 + 120 + 3 + s.pkt_len + 8 > 38000)
				break;
			s.nopad = (k == n - 1) && t_below(&r, 2);
			agg_add(&a, &s);
		}
		if (!t_below(&r, 6) && a.len > 40)
			a.len -= 1 + t_below(&r, 30);	/* a transfer cut short */
		corpus_write(dir, mf, idx++, "all", &a);
	}
	/* the same with bits flipped in the descriptors: monitor mode only */
	for (i = 0; i < 160; i++) {
		a.len = 0;
		n = 2 + t_below(&r, 10);
		for (k = 0; k < n; k++) {
			rand_spec(&r, &s);
			if (s.pkt_len > 600)
				s.pkt_len = (u16)(14 + t_below(&r, 400));
			agg_add(&a, &s);
		}
		n = 1 + t_below(&r, 5);
		for (k = 0; k < n; k++) {
			size_t at = (t_below(&r, (u32)a.len) & ~(size_t)7) + t_below(&r, 16);

			if (at < a.len)
				a.b[at] ^= (u8)(1u << t_below(&r, 8));
		}
		a.nmeta = 0;
		corpus_write(dir, mf, idx++, "monitor", &a);
	}
	corpus_mgmt(dir, mf, &idx, &a);
	agg_payload_hook = NULL;
	fclose(mf);
	free(a.b);
	free(a.meta);
	printf("%u transfers written to %s\n", idx, dir);
}
