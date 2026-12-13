/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors */
/* The walk over one closed block of a TPACKET_V3 ring; see core.h. */
#include "core.h"

#include <stdio.h>
#include <string.h>

/* struct tpacket_block_desc: version, offset_to_priv, then struct tpacket_hdr_v1 */
#define BLK_NUM_PKTS 12
#define BLK_FIRST 16
#define BLK_LEN 20
/* struct tpacket3_hdr */
#define FRM_NEXT 0
#define FRM_SEC 4
#define FRM_NSEC 8
#define FRM_SNAPLEN 12
#define FRM_LEN 16
#define FRM_STATUS 20
#define FRM_MAC 24

static uint32_t load32(const uint8_t *p)
{
	uint32_t v;

	memcpy(&v, p, sizeof(v));
	return v;
}

static uint16_t load16(const uint8_t *p)
{
	uint16_t v;

	memcpy(&v, p, sizeof(v));
	return v;
}

static int refuse(struct cap_error *e, int reason, int sentence, int64_t a, int64_t b, int64_t c, int64_t d,
		  int64_t f)
{
	e->reason = reason;
	e->sentence = sentence;
	e->frame_ok = 0;
	e->n[0] = a;
	e->n[1] = b;
	e->n[2] = c;
	e->n[3] = d;
	e->n[4] = f;
	return -1;
}

const char *cap_reason_name(int reason)
{
	switch (reason) {
	case CAP_BLOCK_LEN:
		return "block_len";
	case CAP_FIRST_OFFSET:
		return "first_offset";
	case CAP_CHAIN:
		return "chain";
	case CAP_FRAME_HEADER:
		return "frame_header";
	case CAP_FRAME_DATA:
		return "frame_data";
	case CAP_FRAME_LENGTHS:
		return "frame_lengths";
	default:
		return "";
	}
}

char *cap_describe(const struct cap_error *e, char *buf, size_t size)
{
	long long a = e->n[0], b = e->n[1], c = e->n[2], d = e->n[3], f = e->n[4];

	switch (e->sentence) {
	case CAP_S_BLOCK_IN_RING:
		snprintf(buf, size, "a block of %lld bytes at %lld in a ring of %lld", a, b, c);
		break;
	case CAP_S_BLK_LEN:
		snprintf(buf, size, "blk_len %lld in a block of %lld bytes", a, b);
		break;
	case CAP_S_FIRST:
		snprintf(buf, size, "first frame at %lld, block header %lld, blk_len %lld", a, b, c);
		break;
	case CAP_S_COUNT:
		snprintf(buf, size, "%lld frames in %lld bytes", a, b);
		break;
	case CAP_S_FRAME_HEADER:
		snprintf(buf, size, "frame %lld of %lld at %lld, blk_len %lld", a, b, c, d);
		break;
	case CAP_S_FRAME_DATA:
		snprintf(buf, size, "frame %lld: %lld bytes at %lld + %lld, blk_len %lld", a, b, c, d, f);
		break;
	case CAP_S_FRAME_LENGTHS:
		snprintf(buf, size, "frame %lld: %lld bytes stored of %lld", a, b, c);
		break;
	case CAP_S_NEXT:
		snprintf(buf, size, "frame %lld of %lld: next offset %lld, the frame takes %lld", a, b, c, d);
		break;
	case CAP_S_COUNT_IN_BLOCK:
		snprintf(buf, size, "%lld frames in a block of %lld bytes", a, b);
		break;
	case CAP_S_TABLE:
		snprintf(buf, size, "the table holds %lld words, %lld frames need %lld", a, b, c);
		break;
	case CAP_S_RANGE:
		snprintf(buf, size, "frame %lld lies %lld bytes into the ring, beyond a 32-bit table word", a, b);
		break;
	default:
		if (size)
			buf[0] = '\0';
		break;
	}
	return buf;
}

/* Python's base < 0 or base + block_bytes > len(ring) or block_bytes < 48, without an overflow */
static int block_in_ring(uint64_t ring_len, int64_t base, int64_t block_bytes)
{
	if (base < 0 || block_bytes < CAP_BLOCK_HDR || (uint64_t)base > ring_len ||
	    (uint64_t)block_bytes > ring_len - (uint64_t)base)
		return -1;
	return 0;
}

int cap_peek(const uint8_t *ring, uint64_t ring_len, int64_t base, int64_t block_bytes, uint32_t *count,
	     struct cap_error *e)
{
	uint32_t n;

	/* the whole block lies in the ring before anything is sized by the count its header claims */
	if (block_in_ring(ring_len, base, block_bytes) < 0)
		return refuse(e, CAP_BLOCK_LEN, CAP_S_BLOCK_IN_RING, block_bytes, base, (int64_t)ring_len, 0, 0);
	n = load32(ring + base + BLK_NUM_PKTS);
	if ((int64_t)n > block_bytes / CAP_FRAME_HDR)
		return refuse(e, CAP_CHAIN, CAP_S_COUNT_IN_BLOCK, n, block_bytes, 0, 0, 0);
	*count = n;
	return 0;
}

int cap_open(struct cap_walk *w, const uint8_t *ring, uint64_t ring_len, int64_t base, int64_t block_bytes,
	     struct cap_error *e)
{
	uint32_t count, first, used;

	if (block_in_ring(ring_len, base, block_bytes) < 0)
		return refuse(e, CAP_BLOCK_LEN, CAP_S_BLOCK_IN_RING, block_bytes, base, (int64_t)ring_len, 0, 0);
	count = load32(ring + base + BLK_NUM_PKTS);
	first = load32(ring + base + BLK_FIRST);
	used = load32(ring + base + BLK_LEN);
	if ((uint64_t)used > (uint64_t)block_bytes)
		return refuse(e, CAP_BLOCK_LEN, CAP_S_BLK_LEN, used, block_bytes, 0, 0, 0);
	if (first < CAP_BLOCK_HDR || first > used)
		return refuse(e, CAP_FIRST_OFFSET, CAP_S_FIRST, first, CAP_BLOCK_HDR, used, 0, 0);
	if (count > (used - first) / CAP_FRAME_HDR)
		return refuse(e, CAP_CHAIN, CAP_S_COUNT, count, used - first, 0, 0, 0);
	w->ring = ring;
	w->base = (uint64_t)base;
	w->off = first;
	w->used = used;
	w->count = count;
	w->i = 0;
	return 0;
}

int cap_next(struct cap_walk *w, struct cap_frame *f, struct cap_error *e)
{
	const uint8_t *p;
	uint64_t off = w->off, used = w->used, taken;
	uint32_t nxt, cap, wire, mac, it_len;

	if (w->i == w->count)
		return 0;
	if (off + CAP_FRAME_HDR > used)
		return refuse(e, CAP_FRAME_HEADER, CAP_S_FRAME_HEADER, w->i, w->count, (int64_t)off, (int64_t)used, 0);
	p = w->ring + w->base + off;
	nxt = load32(p + FRM_NEXT);
	cap = load32(p + FRM_SNAPLEN);
	wire = load32(p + FRM_LEN);
	mac = load16(p + FRM_MAC);
	taken = (uint64_t)mac + cap;
	if (mac < CAP_FRAME_HDR || off + taken > used)
		return refuse(e, CAP_FRAME_DATA, CAP_S_FRAME_DATA, w->i, cap, (int64_t)off, mac, (int64_t)used);
	if (cap > wire)
		return refuse(e, CAP_FRAME_LENGTHS, CAP_S_FRAME_LENGTHS, w->i, cap, wire, 0, 0);
	f->hdr = w->base + off;
	f->data = f->hdr + mac;
	f->cap = cap;
	f->wire = wire;
	f->sec = load32(p + FRM_SEC);
	f->nsec = load32(p + FRM_NSEC);
	f->status = load32(p + FRM_STATUS);
	f->shape = 0;
	/* the shape check: 8 stored bytes or more, version 0, 8 <= it_len <= the stored bytes. it_len is
	 * little-endian on every machine. */
	if (cap >= 8 && !p[mac]) {
		it_len = (uint32_t)p[mac + 2] | (uint32_t)p[mac + 3] << 8;
		if (it_len >= 8 && it_len <= cap)
			f->shape = it_len;
	}
	if (w->i + 1 < w->count) {
		if ((uint64_t)nxt < taken) {
			refuse(e, CAP_CHAIN, CAP_S_NEXT, w->i, w->count, nxt, (int64_t)taken, 0);
			e->frame_ok = 1;
			return -1;
		}
		w->off = off + nxt;
	}
	w->i++;
	return 1;
}

int64_t cap_harvest(const uint8_t *ring, uint64_t ring_len, int64_t base, int64_t block_bytes, uint8_t *table,
		    uint64_t items, uint64_t itemsize, struct cap_error *e)
{
	struct cap_walk w;
	struct cap_frame f;
	uint32_t row[CAP_WORDS];
	int got;

	if (cap_open(&w, ring, ring_len, base, block_bytes, e) < 0)
		return -1;
	if (itemsize != 4 || items < (uint64_t)CAP_WORDS * w.count)
		return refuse(e, CAP_TABLE, CAP_S_TABLE, (int64_t)items, w.count, (int64_t)CAP_WORDS * w.count, 0, 0);
	for (;;) {
		got = cap_next(&w, &f, e);
		if (got == 0)
			return w.count;
		if (got < 0 && !e->frame_ok)
			return -1;
		if (f.data > UINT32_MAX)
			return refuse(e, CAP_RANGE, CAP_S_RANGE, w.i - (got > 0), (int64_t)f.data, 0, 0, 0);
		row[0] = (uint32_t)f.data;
		row[1] = f.cap;
		row[2] = f.wire;
		row[3] = f.sec;
		row[4] = f.nsec;
		row[5] = f.status;
		row[6] = f.shape;
		row[7] = 0;
		/* on a refused link w.i still names this frame; after a good one it names the next */
		memcpy(table + (size_t)sizeof(row) * (w.i - (got > 0)), row, sizeof(row));
		if (got < 0)
			return -1;
	}
}

static void store32(uint8_t *p, uint32_t v)
{
	memcpy(p, &v, sizeof(v));
}

/* radiotap presence bits (include/net/ieee80211_radiotap.h) */
#define RT_P_SIGNAL	(1u << 5)
#define RT_P_AMPDU	(1u << 20)
#define RT_P_RADIOTAP_NS	(1u << 29)
#define RT_P_VENDOR_NS	(1u << 30)
#define RT_P_EXT	(1u << 31)
#define RT_P_WORDS	16

int cap_no_signal(const uint8_t *data, uint32_t cap, uint32_t wire)
{
	uint32_t it_len, off, word, first = 0, base = 0;
	int radiotap = 1, i;

	if (cap < 8)
		return CAP_NO_SIGNAL_NONE;
	it_len = (uint32_t)data[2] | (uint32_t)data[3] << 8;
	if (data[0] || it_len < 8 || it_len > wire || it_len > cap)
		return CAP_NO_SIGNAL_NONE;
	for (i = 0, off = 4; i < RT_P_WORDS; i++, off += 4) {
		if (off + 4 > it_len)
			return CAP_NO_SIGNAL_NONE;
		word = (uint32_t)data[off] | (uint32_t)data[off + 1] << 8 | (uint32_t)data[off + 2] << 16 |
		       (uint32_t)data[off + 3] << 24;
		if (i == 0)
			first = word;
		if (radiotap && base == 0 && (word & RT_P_SIGNAL))
			return CAP_NO_SIGNAL_NONE;
		if (!(word & RT_P_EXT))
			return (first & RT_P_AMPDU) ? CAP_NO_SIGNAL_AMPDU : CAP_NO_SIGNAL_UNKNOWN;
		if (word & RT_P_RADIOTAP_NS) {
			radiotap = 1;
			base = 0;
		} else if (word & RT_P_VENDOR_NS) {
			radiotap = 0;
			base = 0;
		} else {
			base += 32;
		}
	}
	return CAP_NO_SIGNAL_NONE;
}

void cap_records_begin(struct cap_records *r, int kind, int64_t limit, int64_t room)
{
	memset(r, 0, sizeof(*r));
	r->kind = kind;
	r->limit = limit;
	r->room = room;
}

int cap_records_next(struct cap_walk *w, struct cap_records *r, struct cap_piece *pieces, int max_pieces,
		     uint8_t *scratch, size_t scratch_size, uint64_t *bytes, struct cap_error *e)
{
	struct cap_frame f;
	const uint8_t *data;
	uint64_t size, ts, total = 0;
	size_t used = 0;
	uint32_t pad, it_len;
	int n = 0, got, how;

	while (!r->over) {
		if (r->limit <= 0) {
			r->over = 1;
			break;
		}
		if (n + CAP_PIECES_PER_FRAME > max_pieces ||
		    (r->kind == CAP_PCAPNG && used + CAP_SCRATCH_PER_FRAME > scratch_size))
			break;                  /* this call's share is full; the next one goes on */
		got = cap_next(w, &f, e);
		if (got < 0)
			return -1;
		if (got == 0) {
			r->over = 1;
			break;
		}
		data = w->ring + f.data;
		pad = (0u - f.cap) & 3u;
		size = r->kind == CAP_PCAP ? (uint64_t)16 + f.cap : (uint64_t)32 + f.cap + pad;
		if ((int64_t)(r->bytes + size) > r->room) {
			r->over = 1;            /* the record that would cross the room is not written */
			break;
		}
		if (r->kind == CAP_PCAP) {
			/* seconds, nanoseconds, bytes stored, bytes of the frame: as the kernel wrote them */
			pieces[n].base = w->ring + f.hdr + 4;
			pieces[n++].len = 16;
			if (f.cap) {
				pieces[n].base = data;
				pieces[n++].len = f.cap;
			}
		} else {
			uint8_t *head = scratch + used;

			ts = (uint64_t)f.sec * 1000000000u + f.nsec;
			store32(head, 6);                       /* enhanced packet block */
			store32(head + 4, (uint32_t)size);
			store32(head + 8, 0);                   /* interface 0 */
			store32(head + 12, (uint32_t)(ts >> 32));
			store32(head + 16, (uint32_t)ts);
			store32(head + 20, f.cap);
			store32(head + 24, f.wire);
			memset(head + 28, 0, pad);
			store32(head + 28 + pad, (uint32_t)size);
			used += CAP_SCRATCH_PER_FRAME;
			pieces[n].base = head;
			pieces[n++].len = 28;
			if (f.cap) {
				pieces[n].base = data;
				pieces[n++].len = f.cap;
			}
			pieces[n].base = head + 28;
			pieces[n++].len = pad + 4;
		}
		total += size;
		r->bytes += size;
		r->frames++;
		r->limit--;
		if (f.cap < f.wire)
			r->cut++;
		/* stored bytes that do not begin a radiotap header at all; judged where 4 bytes or more are
		 * stored. A frame the shape check passed is not asked again. */
		if (!f.shape && f.cap >= 4) {
			it_len = (uint32_t)data[2] | (uint32_t)data[3] << 8;
			if (data[0] || it_len < 8 || it_len > f.wire)
				r->malformed++;
		}
		how = cap_no_signal(data, f.cap, f.wire);
		if (how != CAP_NO_SIGNAL_NONE)
			r->no_signal++;
		if (how == CAP_NO_SIGNAL_AMPDU)
			r->no_signal_ampdu++;
	}
	*bytes = total;
	return n;
}

int cap_pieces_sent(struct cap_piece *pieces, int first, int n, size_t sent)
{
	while (first < n && sent >= pieces[first].len) {
		sent -= pieces[first].len;
		first++;
	}
	if (first < n && sent) {
		pieces[first].base = (const uint8_t *)pieces[first].base + sent;
		pieces[first].len -= sent;
	}
	return first;
}

int cap_layout(const uint8_t *table, uint64_t len, int *slots, int *values)
{
	if (len < 4 || (len - 4) % 4 || table[2] || table[3])
		return -1;
	if ((len - 4) / 4 > 4096)
		return -1;
	*slots = table[0] | table[1] << 8;
	*values = (int)((len - 4) / 4);
	return 0;
}

int cap_value(const uint8_t *table, int i, int slots, const uint8_t *header, uint64_t avail, int *slot,
	      int64_t *value)
{
	static const uint8_t size[] = {1, 1, 2, 4};     /* CAP_U8, CAP_S8, CAP_U16, CAP_U32 */
	const uint8_t *entry = table + 4 + 4 * (size_t)i, *p;
	uint32_t at = (uint32_t)entry[2] | (uint32_t)entry[3] << 8;
	uint32_t v;

	if (entry[0] >= slots || entry[1] > CAP_U32)
		return -1;
	if ((uint64_t)at + size[entry[1]] > avail)
		return -2;
	p = header + at;
	*slot = entry[0];
	switch (entry[1]) {
	case CAP_U8:
		*value = p[0];
		break;
	case CAP_S8:
		*value = p[0] < 128 ? p[0] : (int64_t)p[0] - 256;
		break;
	case CAP_U16:
		*value = (int64_t)((uint32_t)p[0] | (uint32_t)p[1] << 8);
		break;
	default:
		v = (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
		*value = (int64_t)v;
		break;
	}
	return 0;
}
