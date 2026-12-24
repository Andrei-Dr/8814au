// SPDX-License-Identifier: GPL-2.0
/*
 * Host test of the quality values of a monitor frame (SNR per path, EVM per
 * stream, frequency offset). It compiles the headers the module is built
 * from: include/rtw_rx_quality.h, which reads the values out of the bytes of
 * a PHY status, and include/rtw_rx_radiotap.h, which puts them behind the
 * radiotap fields of the frame in a vendor namespace.
 *
 * What it holds:
 *   - the values are read only where the user asked and an interface takes
 *     monitor frames: never for a station or an access point alone;
 *   - a value is given only where it is a measurement: none for a frame
 *     without a PHY status, for a CCK frame or for a rate code that is none;
 *     a ratio and an offset only for a path that is on; an error vector only
 *     for a stream the rate has and the chip measured; the signal field's
 *     only for legacy OFDM;
 *   - each value is the byte of the PHY status the vendor's parser reads it
 *     from, and no other byte of the status changes anything;
 *   - a header without the values is, byte for byte, what it was, and no
 *     longer than RTW_RX_RTAP_MAX_LEN;
 *   - a header with them is that header with the vendor namespace behind it:
 *     a reader that knows nothing of the namespace skips it by its length and
 *     ends at the end of the header, and the block holds the values where
 *     the header file says;
 *   - the longest header with the values is RTW_RX_RTAP_QUAL_MAX_LEN bytes.
 */
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rtw_rx_radiotap.h"

static int failures, checks;

#define CHECK(cond, ...) do { \
	checks++; \
	if (!(cond)) { \
		failures++; \
		printf("FAIL %s:%d: ", __func__, __LINE__); \
		printf(__VA_ARGS__); \
		printf("\n"); \
	} \
} while (0)

/* where the vendor's parser reads each value: written out here, not taken from the header under test */
enum { SNR_A = 15, SNR_B = 16, SNR_C = 21, SNR_D = 22, EVM_A = 13, EVM_B = 14, EVM_C = 19, EVM_D = 20, SIG_EVM = 25,
       CFO_SHORT_A = 5, CFO_SHORT_B = 6, CFO_TAIL_A = 9, CFO_TAIL_B = 10, PHYST_LEN = 28 };
static const u8 snr_at[4] = { SNR_A, SNR_B, SNR_C, SNR_D };
static const u8 evm_at[4] = { EVM_A, EVM_B, EVM_C, EVM_D };

/* a PHY status whose every byte differs and is no "not measured" mark */
static void physt_fill(u8 *p, u8 seed)
{
	unsigned int i;

	for (i = 0; i < PHYST_LEN; i++)
		p[i] = (u8)(seed + 7 * i + 1) == 0x80 ? 0x7f : (u8)(seed + 7 * i + 1);
}

/* the streams of a rate code, by the list of codes: OFDM 4..11, HT MCS 0..31 from 0x0c, VHT 10 per stream from 0x2c */
static unsigned int streams_of(unsigned int rate)
{
	if (rate >= 0x0c && rate <= 0x2b)
		return (rate - 0x0c) / 8 + 1;
	if (rate >= 0x2c && rate <= 0x53)
		return (rate - 0x2c) / 10 + 1;
	return 0;
}

static void expect(const u8 *p, unsigned int rate, unsigned int paths, struct rtw_rx_qual *e)
{
	unsigned int i;

	memset(e, 0, sizeof(*e));
	if (!p || rate <= 3 || rate > 0x53)
		return;
	for (i = 0; i < 4; i++) {
		if (paths & (1u << i)) {
			e->snr[i] = (s8)p[snr_at[i]];
			e->valid |= (u16)(1u << i);
		}
		if (i < streams_of(rate) && p[evm_at[i]] != 0x80) {
			e->evm[i] = (s8)p[evm_at[i]];
			e->valid |= (u16)(1u << (4 + i));
		}
	}
	if (rate >= 4 && rate <= 0x0b && p[SIG_EVM] != 0x80) {
		e->sig_evm = (s8)p[SIG_EVM];
		e->valid |= 1u << 8;
	}
	for (i = 0; i < 2; i++) {
		if (!(paths & (1u << i)))
			continue;
		e->cfo_short[i] = (s8)p[CFO_SHORT_A + i];
		e->cfo_tail[i] = (s8)p[CFO_TAIL_A + i];
		e->valid |= (u16)((1u << (9 + i)) | (1u << (11 + i)));
	}
}

static bool qual_eq(const struct rtw_rx_qual *a, const struct rtw_rx_qual *b)
{
	return a->valid == b->valid && !memcmp(a->snr, b->snr, 4) && !memcmp(a->evm, b->evm, 4) && a->sig_evm == b->sig_evm &&
	       !memcmp(a->cfo_short, b->cfo_short, 2) && !memcmp(a->cfo_tail, b->cfo_tail, 2);
}

static void decode(const u8 *p, unsigned int rate, unsigned int paths, struct rtw_rx_qual *q)
{
	/* the PHY status in a heap buffer of exactly the bytes the header says it reads: ASan sees one read past them */
	u8 *heap = p ? malloc(RTW_RX_QUAL_PHYST_LEN) : NULL;

	if (p)
		memcpy(heap, p, RTW_RX_QUAL_PHYST_LEN);
	memset(q, 0xa5, sizeof(*q));
	rtw_rx_qual_decode(heap, (u8)rate, (u8)paths, q);
	free(heap);
}

static void test_decode(void)
{
	u8 p[PHYST_LEN];
	struct rtw_rx_qual q, e;
	unsigned int rate, paths, i;

	physt_fill(p, 0x11);
	for (rate = 0; rate < 256; rate++) {
		CHECK(rtw_rx_qual_streams((u8)rate) == streams_of(rate), "rate 0x%02x has %u streams, want %u", rate,
		      rtw_rx_qual_streams((u8)rate), streams_of(rate));
		for (paths = 0; paths < 256; paths += paths < 16 ? 1 : 0x1f) {
			decode(p, rate, paths, &q);
			expect(p, rate, paths, &e);
			CHECK(qual_eq(&q, &e), "rate 0x%02x paths 0x%02x: valid 0x%04x snr %d %d %d %d evm %d %d %d %d sig %d cfo %d %d %d %d, want valid 0x%04x",
			      rate, paths, q.valid, q.snr[0], q.snr[1], q.snr[2], q.snr[3], q.evm[0], q.evm[1], q.evm[2], q.evm[3], q.sig_evm,
			      q.cfo_short[0], q.cfo_short[1], q.cfo_tail[0], q.cfo_tail[1], e.valid);
			decode(NULL, rate, paths, &q);
			memset(&e, 0, sizeof(e));
			CHECK(qual_eq(&q, &e), "rate 0x%02x paths 0x%02x without a PHY status: valid 0x%04x", rate, paths, q.valid);
		}
	}
	CHECK(RTW_RX_QUAL_PHYST_LEN <= PHYST_LEN, "the header reads %d bytes of a PHY status of %d", RTW_RX_QUAL_PHYST_LEN, PHYST_LEN);

	/* the values that are measurements at the most: 4 paths, 4 streams */
	decode(p, 0x53, 0xf, &q);
	CHECK(q.valid == 0x1eff, "a 4-stream VHT frame on 4 paths has valid 0x%04x, want 0x1eff", q.valid);
	decode(p, 0x04, 0xf, &q);
	CHECK(q.valid == 0x1f0f, "a 6 Mb/s frame on 4 paths has valid 0x%04x, want 0x1f0f", q.valid);

	/* the chip's mark of an error vector it did not measure, stream by stream and for the signal field */
	for (i = 0; i < 4; i++) {
		physt_fill(p, 0x11);
		p[evm_at[i]] = 0x80;
		decode(p, 0x53, 0xf, &q);
		CHECK(q.valid == (0x1eff & ~(1u << (4 + i))) && q.evm[i] == 0, "stream %u not measured: valid 0x%04x, its value %d", i, q.valid, q.evm[i]);
	}
	physt_fill(p, 0x11);
	p[SIG_EVM] = 0x80;
	decode(p, 0x0b, 0xf, &q);
	CHECK(q.valid == 0x1e0f && q.sig_evm == 0, "signal field not measured: valid 0x%04x, its value %d", q.valid, q.sig_evm);

	/* the smallest and the largest value are values */
	physt_fill(p, 0x11);
	p[SNR_A] = 0x80; p[SNR_D] = 0x7f; p[CFO_SHORT_B] = 0x80; p[CFO_TAIL_A] = 0x81; p[EVM_C] = 0x81;
	decode(p, 0x53, 0xf, &q);
	CHECK(q.valid == 0x1eff && q.snr[0] == -128 && q.snr[3] == 127 && q.cfo_short[1] == -128 && q.cfo_tail[0] == -127 && q.evm[2] == -127,
	      "extreme bytes: valid 0x%04x snr %d %d cfo %d %d evm %d", q.valid, q.snr[0], q.snr[3], q.cfo_short[1], q.cfo_tail[0], q.evm[2]);

	/* no other byte of the status changes the result */
	for (rate = 4; rate <= 0x53; rate += 9) {
		physt_fill(p, 0x33);
		decode(p, rate, 0xf, &e);
		for (i = 0; i < PHYST_LEN; i++) {
			bool read = i == SNR_A || i == SNR_B || i == SNR_C || i == SNR_D || i == CFO_SHORT_A || i == CFO_SHORT_B ||
				    i == CFO_TAIL_A || i == CFO_TAIL_B;
			unsigned int s;

			for (s = 0; s < streams_of(rate); s++)
				read = read || i == evm_at[s];
			read = read || (rate <= 0x0b && i == SIG_EVM);
			if (i >= RTW_RX_QUAL_PHYST_LEN)
				continue;
			p[i] ^= 0x55;
			decode(p, rate, 0xf, &q);
			CHECK(qual_eq(&q, &e) == !read, "rate 0x%02x: byte %u of the PHY status %s", rate, i,
			      read ? "is read and changes nothing" : "is no value and changes the result");
			p[i] ^= 0x55;
		}
	}
}

/* the walk reads the values only where the user asked and an interface takes monitor frames */
static void test_wanted(void)
{
	unsigned int i;

	for (i = 0; i < 8; i++) {
		bool on = i & 1, monitor = i & 2, vif = i & 4;

		CHECK(rtw_rx_qual_wanted(on, monitor, vif) == (on && (monitor || vif)),
		      "asked %d, monitor mode %d, a monitor vif %d: the values are %s", on, monitor, vif,
		      rtw_rx_qual_wanted(on, monitor, vif) ? "read" : "not read");
	}
}

/* radiotap fields 0..21: size and alignment (radiotap.org defined fields) */
static const struct { u8 size, align; } field[22] = {
	{ 8, 8 }, { 1, 1 }, { 1, 1 }, { 4, 2 }, { 2, 2 }, { 1, 1 }, { 1, 1 }, { 2, 2 }, { 2, 2 }, { 2, 2 }, { 1, 1 },
	{ 1, 1 }, { 1, 1 }, { 1, 1 }, { 2, 2 }, { 2, 2 }, { 1, 1 }, { 1, 1 }, { 8, 4 }, { 3, 1 }, { 8, 4 }, { 12, 2 },
};

static u16 get16(const u8 *p) { return (u16)(p[0] | (p[1] << 8)); }
static u32 get32(const u8 *p) { return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24); }

struct walked {
	unsigned int len, words;
	unsigned int vendors;		/* vendor namespaces met */
	unsigned int vhdr;		/* offset of the last one's header */
	unsigned int vword;		/* index of its presence word */
	unsigned int vlen;		/* its skip length */
	u32 oui;
	u8 subns;
};

/*
 * A reader that knows the radiotap fields and no vendor's, as the kernel's
 * iterator walks a header: the fields of each presence word in bit order;
 * behind a word with bit 29 the numbering starts again; at bit 30 a
 * namespace header of six bytes aligned to 2, whose length is skipped, and
 * the next presence word is the vendor's and names nothing known.
 */
static const char *walk(const u8 *b, unsigned int avail, struct walked *o)
{
	unsigned int words = 0, off, w, bit;
	bool vendor_word = false;
	u32 present;

	memset(o, 0, sizeof(*o));
	if (avail < 8 || b[0] || b[1])
		return "no radiotap header";
	o->len = get16(b + 2);
	if (o->len > avail)
		return "length past the buffer";
	do {
		if (4 + 4 * (words + 1) > o->len)
			return "presence words past the header";
		present = get32(b + 4 + 4 * words++);
	} while (present & (1u << 31));
	o->words = words;
	off = 4 + 4 * words;
	for (w = 0; w < words; w++) {
		present = get32(b + 4 + 4 * w);
		if ((present & (1u << 29)) && (present & (1u << 30)))
			return "a word names both namespaces";
		if ((present & (3u << 29)) && !(present & (1u << 31)))
			return "a namespace bit without a word to follow";
		if ((present & (1u << 31)) && !(present & (3u << 29)))
			return "extended presence word without a namespace";
		if (vendor_word) {
			/* a vendor's word: nothing of it is known, its data was skipped by the length */
			o->vword = w;
			vendor_word = false;
			if (present & (7u << 29))
				return "the vendor's word goes on";
			continue;
		}
		for (bit = 0; bit < 29; bit++) {
			if (!(present & (1u << bit)))
				continue;
			if (bit >= ARRAY_SIZE(field))
				return "unknown field";
			off = (off + field[bit].align - 1) & ~(unsigned int)(field[bit].align - 1);
			off += field[bit].size;
			if (off > o->len)
				return "field past the header";
		}
		if (present & (1u << 30)) {
			off = (off + 1) & ~1u;
			if (off + 6 > o->len)
				return "namespace header past the header";
			o->vendors++;
			o->vhdr = off;
			o->oui = ((u32)b[off] << 16) | ((u32)b[off + 1] << 8) | b[off + 2];
			o->subns = b[off + 3];
			o->vlen = get16(b + off + 4);
			off += 6 + o->vlen;
			if (off > o->len)
				return "namespace data past the header";
			vendor_word = true;
		}
	}
	if (vendor_word)
		return "no presence word for the vendor";
	if (off != o->len)
		return "length does not match the fields";
	return NULL;
}

static unsigned int max_plain, max_qual;

static void one(const struct rtw_rx_rtap *in, const struct rtw_rx_qual *q)
{
	u8 *a = malloc(RTW_RX_RTAP_MAX_LEN), *b = malloc(RTW_RX_RTAP_QUAL_MAX_LEN), c[RTW_RX_RTAP_QUAL_MAX_LEN];
	struct rtw_rx_rtap with = *in;
	struct walked wa, wb;
	const char *why;
	unsigned int la, lb, last, i;
	const u8 *v;
	u32 word;

	/* without the values: the buffer of old, and no vendor namespace */
	memset(a, 0xa5, RTW_RX_RTAP_MAX_LEN);
	la = rtw_rx_rtap_build(in, a);
	CHECK(la <= RTW_RX_RTAP_MAX_LEN, "a header without the values of %u bytes", la);
	why = walk(a, la, &wa);
	CHECK(!why && wa.vendors == 0 && wa.len == la, "a header without the values: %s, %u vendor namespaces", why ? why : "walked", wa.vendors);
	if (la > max_plain)
		max_plain = la;

	with.qual = q;
	memset(b, 0xa5, RTW_RX_RTAP_QUAL_MAX_LEN);
	lb = rtw_rx_rtap_build(&with, b);
	CHECK(lb <= RTW_RX_RTAP_QUAL_MAX_LEN, "a header with the values of %u bytes", lb);
	if (lb > max_qual)
		max_qual = lb;
	why = walk(b, lb, &wb);
	CHECK(!why, "a header with the values: %s", why ? why : "");
	if (why || lb > RTW_RX_RTAP_QUAL_MAX_LEN) {
		free(a);
		free(b);
		return;
	}
	CHECK(wb.vendors == 1 && wb.words == wa.words + 1 && wb.vword == wb.words - 1, "%u vendor namespaces, %u presence words (%u without), the vendor's is word %u",
	      wb.vendors, wb.words, wa.words, wb.vword);
	CHECK(wb.oui == 0x00e04c && wb.subns == RTW_RX_RTAP_QUAL_SUBNS && wb.vlen == 16 && RTW_RX_RTAP_QUAL_LEN == 16,
	      "namespace %06x/%u with %u bytes", wb.oui, wb.subns, wb.vlen);
	CHECK(!(wb.vhdr & 1) && wb.vhdr == ((la + 4 + 1) & ~1u) && lb == wb.vhdr + 6 + 16, "namespace header at %u of %u bytes (%u without the values)",
	      wb.vhdr, lb, la);
	word = get32(b + 4 + 4 * wb.vword);
	CHECK(word == 1u, "the vendor's presence word is 0x%08x", word);

	/* the block */
	v = b + wb.vhdr + 6;
	CHECK(get16(v) == q->valid && !memcmp(v + 2, q->snr, 4) && !memcmp(v + 6, q->evm, 4) && (s8)v[10] == q->sig_evm &&
	      !memcmp(v + 11, q->cfo_short, 2) && !memcmp(v + 13, q->cfo_tail, 2) && v[15] == 0,
	      "the block does not hold the values handed in (valid 0x%04x, read 0x%04x)", q->valid, get16(v));
	for (i = la + 4; i < wb.vhdr; i++)
		CHECK(b[i] == 0, "padding byte %u ahead of the namespace header is 0x%02x", i, b[i]);

	/* take the namespace out again: what is left is the header without the values */
	last = 4 + 4 * (wa.words - 1);
	memcpy(c, b, 4 + 4 * wa.words);
	memcpy(c + 4 + 4 * wa.words, b + 4 + 4 * wb.words, la - (4 + 4 * wa.words));
	word = get32(c + last);
	CHECK((word & (3u << 30)) == (3u << 30) && !(word & (1u << 29)), "the last word ahead of the vendor's is 0x%08x", word);
	word &= ~(3u << 30);
	c[last + 3] = (u8)(word >> 24);
	c[2] = (u8)la;
	c[3] = (u8)(la >> 8);
	CHECK(!memcmp(c, a, la), "the fields ahead of the namespace are not those of the header without the values");

	free(a);
	free(b);
}

static void test_build(void)
{
	static const u8 rates[] = { 0x00, 0x03, 0x04, 0x0b, 0x0c, 0x2b, 0x2c, 0x53, 0x54, 0xff };
	struct rtw_rx_rtap in;
	struct rtw_rx_qual q;
	unsigned int r, chains, flags, n = 0;

	for (r = 0; r < ARRAY_SIZE(rates); r++) {
		for (chains = 0; chains < 32; chains++) {
			for (flags = 0; flags < 8; flags++) {
				memset(&in, 0, sizeof(in));
				in.chan_freq = 5180;
				in.chan_band = RTW_RTAP_CHAN_5GHZ;
				in.flags = 0x10;
				in.rate = rates[r];
				in.have_signal = flags & 1;
				in.signal = -40;
				in.in_ampdu = (flags >> 1) & 1;
				in.ampdu_ref = 0x01020304;
				in.have_bw = (flags >> 2) & 1;
				in.bw = RTW_RTAP_BW_80;
				in.chain_mask = (u8)chains;
				in.chain_signal[0] = -41; in.chain_signal[1] = -42; in.chain_signal[2] = -43; in.chain_signal[3] = -44;
				/* values that differ byte by byte, and from one header to the next */
				n++;
				q.valid = (u16)(0x1fff & (n * 2654435761u >> 7));
				q.snr[0] = (s8)(n + 1); q.snr[1] = (s8)(n + 2); q.snr[2] = (s8)(n + 3); q.snr[3] = (s8)(n + 4);
				q.evm[0] = (s8)(0 - n - 5); q.evm[1] = (s8)(0 - n - 6); q.evm[2] = (s8)(0 - n - 7); q.evm[3] = (s8)(0 - n - 8);
				q.sig_evm = (s8)(n + 9);
				q.cfo_short[0] = (s8)(n + 10); q.cfo_short[1] = (s8)(n + 11);
				q.cfo_tail[0] = (s8)(n + 12); q.cfo_tail[1] = (s8)(n + 13);
				one(&in, &q);
			}
		}
	}
	CHECK(max_plain == RTW_RX_RTAP_MAX_LEN, "the longest header without the values has %u bytes, RTW_RX_RTAP_MAX_LEN is %u", max_plain,
	      RTW_RX_RTAP_MAX_LEN);
	CHECK(max_qual == RTW_RX_RTAP_QUAL_MAX_LEN, "the longest header with the values has %u bytes, RTW_RX_RTAP_QUAL_MAX_LEN is %u", max_qual,
	      RTW_RX_RTAP_QUAL_MAX_LEN);
}

/* the values of a frame as they reach a capture: from the bytes of its PHY status to the bytes of the block */
static void test_end_to_end(void)
{
	u8 p[PHYST_LEN], buf[RTW_RX_RTAP_QUAL_MAX_LEN];
	struct rtw_rx_rtap in;
	struct rtw_rx_qual q;
	struct walked w;
	const char *why;
	const u8 *v;

	physt_fill(p, 0x51);
	p[EVM_B] = 0x80;
	rtw_rx_qual_decode(p, 0x2c + 10, 0x5, &q);	/* 2 streams, paths A and C on */
	memset(&in, 0, sizeof(in));
	in.rate = 0x2c + 10;
	in.qual = &q;
	rtw_rx_rtap_build(&in, buf);
	why = walk(buf, sizeof(buf), &w);
	CHECK(!why && w.vendors == 1, "%s", why ? why : "no vendor namespace");
	if (why || w.vendors != 1)
		return;
	v = buf + w.vhdr + 6;
	CHECK(get16(v) == 0x0a15, "valid 0x%04x, want 0x0a15: ratio of paths A and C, error vector of stream 1, both offsets of path A", get16(v));
	CHECK(v[2] == p[SNR_A] && v[3] == 0 && v[4] == p[SNR_C] && v[5] == 0, "ratios %02x %02x %02x %02x", v[2], v[3], v[4], v[5]);
	CHECK(v[6] == p[EVM_A] && v[7] == 0 && v[8] == 0 && v[9] == 0 && v[10] == 0, "error vectors %02x %02x %02x %02x, signal field %02x", v[6], v[7], v[8], v[9], v[10]);
	CHECK(v[11] == p[CFO_SHORT_A] && v[12] == 0 && v[13] == p[CFO_TAIL_A] && v[14] == 0, "offsets %02x %02x %02x %02x", v[11], v[12], v[13], v[14]);
}

int main(void)
{
	test_decode();
	test_wanted();
	test_build();
	test_end_to_end();

	if (failures) {
		printf("%d of %d checks failed\n", failures, checks);
		return 1;
	}
	printf("rx-quality-test: %d checks passed\n", checks);
	return 0;
}
