// SPDX-License-Identifier: GPL-2.0
/*
 * The monitor-mode radiotap builder (include/rtw_rx_radiotap.h) over every
 * combination of rate, bandwidth, A-MPDU state and RX chain mask.
 *
 * Each header is written into a heap buffer of exactly RTW_RX_RTAP_MAX_LEN
 * bytes and then read back by a radiotap parser written for this test from
 * the radiotap field table (sizes and alignments below), which must consume
 * exactly the announced length and find every value that went in. Without
 * per-chain values the header must also equal, byte for byte, what the
 * driver emitted before the builder existed (old_header).
 */
#include "t.h"
#include "rtw_rx_radiotap.h"

/* radiotap fields 0..21: size and alignment (radiotap.org defined fields) */
static const struct { u8 size, align; } field[22] = {
	{ 8, 8 },	/* 0 TSFT */
	{ 1, 1 },	/* 1 flags */
	{ 1, 1 },	/* 2 rate */
	{ 4, 2 },	/* 3 channel */
	{ 2, 2 },	/* 4 FHSS */
	{ 1, 1 },	/* 5 dBm antenna signal */
	{ 1, 1 },	/* 6 dBm antenna noise */
	{ 2, 2 },	/* 7 lock quality */
	{ 2, 2 },	/* 8 TX attenuation */
	{ 2, 2 },	/* 9 dB TX attenuation */
	{ 1, 1 },	/* 10 dBm TX power */
	{ 1, 1 },	/* 11 antenna */
	{ 1, 1 },	/* 12 dB antenna signal */
	{ 1, 1 },	/* 13 dB antenna noise */
	{ 2, 2 },	/* 14 RX flags */
	{ 2, 2 },	/* 15 TX flags */
	{ 1, 1 },	/* 16 RTS retries */
	{ 1, 1 },	/* 17 data retries */
	{ 8, 4 },	/* 18 XChannel */
	{ 3, 1 },	/* 19 MCS */
	{ 8, 4 },	/* 20 A-MPDU status */
	{ 12, 2 },	/* 21 VHT */
};

struct parsed {
	unsigned int len, words;
	u32 present0;
	int have_rate, have_signal, have_antenna, have_mcs, have_ampdu, have_vht;
	u8 flags, rate, antenna;
	s8 signal;
	u16 freq, chan_flags, rx_flags;
	u8 mcs[3];
	u8 ampdu[8];
	u8 vht[12];
	unsigned int nchains;
	s8 chain_signal[8];
	u8 chain_antenna[8];
};

static u16 get16(const u8 *p) { return (u16)(p[0] | (p[1] << 8)); }
static u32 get32(const u8 *p) { return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24); }

/* returns 0 and a reason on a malformed header */
static const char *parse(const u8 *b, unsigned int avail, struct parsed *p)
{
	unsigned int words = 0, off, w, bit;
	u32 present;

	memset(p, 0, sizeof(*p));
	if (avail < 8)
		return "shorter than a radiotap header";
	if (b[0] != 0 || b[1] != 0)
		return "version or pad not 0";
	p->len = get16(b + 2);
	if (p->len > avail)
		return "length past the buffer";
	do {
		if (4 + 4 * (words + 1) > p->len)
			return "presence words past the header";
		present = get32(b + 4 + 4 * words);
		words++;
		if ((present & (1u << 31)) && !(present & (1u << 29)))
			return "extended presence word without a namespace";
	} while (present & (1u << 31));
	p->words = words;
	p->present0 = get32(b + 4);

	off = 4 + 4 * words;
	for (w = 0; w < words; w++) {
		present = get32(b + 4 + 4 * w);
		if (w > 0 && (present & 0x1fffffffu) != ((1u << 5) | (1u << 11)))
			return "chain word with other fields than signal and antenna";
		for (bit = 0; bit < 29; bit++) {
			const u8 *f;

			if (!(present & (1u << bit)))
				continue;
			if (bit >= ARRAY_SIZE(field))
				return "unknown field";
			off = (off + field[bit].align - 1) & ~(unsigned int)(field[bit].align - 1);
			if (off + field[bit].size > p->len)
				return "field past the header";
			f = b + off;
			off += field[bit].size;
			if (w > 0) {
				if (bit == 5)
					p->chain_signal[p->nchains] = (s8)f[0];
				else
					p->chain_antenna[p->nchains++] = f[0];
				continue;
			}
			switch (bit) {
			case 1: p->flags = f[0]; break;
			case 2: p->have_rate = 1; p->rate = f[0]; break;
			case 3: p->freq = get16(f); p->chan_flags = get16(f + 2); break;
			case 5: p->have_signal = 1; p->signal = (s8)f[0]; break;
			case 11: p->have_antenna = 1; p->antenna = f[0]; break;
			case 14: p->rx_flags = get16(f); break;
			case 19: p->have_mcs = 1; memcpy(p->mcs, f, 3); break;
			case 20: p->have_ampdu = 1; memcpy(p->ampdu, f, 8); break;
			case 21: p->have_vht = 1; memcpy(p->vht, f, 12); break;
			default: return "field this driver never emits";
			}
		}
	}
	if (off != p->len)
		return "length does not match the fields";
	return NULL;
}

/* the header as the driver built it before rtw_rx_rtap_build(): combined signal, antenna 0 */
static unsigned int old_header(const struct rtw_rx_rtap *in, u8 *hdr_buf)
{
	static const u8 data_rate[] = {
		2, 4, 11, 22,
		12, 18, 24, 36, 48, 72, 96, 108,
		0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15,
		16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31,
		0, 1, 2, 3, 4, 5, 6, 7, 8, 9,
		0, 1, 2, 3, 4, 5, 6, 7, 8, 9,
		0, 1, 2, 3, 4, 5, 6, 7, 8, 9,
		0, 1, 2, 3, 4, 5, 6, 7, 8, 9,
	};
	u32 present = 0;
	u16 rt_len = 8, tmp;
	u8 have_phy = in->have_bw, bw = in->bw, nss;

	memset(hdr_buf, 0, 64);
	present |= 1u << 1;
	hdr_buf[rt_len] = in->flags;
	rt_len += 1;
	if (in->rate <= 0x0b) {
		present |= 1u << 2;
		hdr_buf[rt_len] = data_rate[in->rate];
	}
	rt_len += 1;
	present |= 1u << 3;
	hdr_buf[rt_len] = (u8)in->chan_freq;
	hdr_buf[rt_len + 1] = (u8)(in->chan_freq >> 8);
	rt_len += 2;
	tmp = in->chan_band;
	if (in->rate <= 0x0b)
		tmp |= in->rate <= 0x03 ? 0x0020 : 0x0040;
	else
		tmp |= 0x0400;
	hdr_buf[rt_len] = (u8)tmp;
	hdr_buf[rt_len + 1] = (u8)(tmp >> 8);
	rt_len += 2;
	if (have_phy) {
		present |= 1u << 5;
		hdr_buf[rt_len] = (u8)in->signal;
		rt_len += 1;
	}
	present |= 1u << 11;
	hdr_buf[rt_len] = 0;
	rt_len += 1;
	if (rt_len & 1)
		rt_len++;
	present |= 1u << 14;
	rt_len += 2;
	if (in->rate >= 0x0c && in->rate <= 0x2b) {
		present |= 1u << 19;
		hdr_buf[rt_len] |= 0x02;
		if (have_phy && bw <= 1) {
			hdr_buf[rt_len] |= 0x01;
			hdr_buf[rt_len + 1] |= (bw & 0x03);
		}
		rt_len += 2;
		hdr_buf[rt_len] = data_rate[in->rate];
		rt_len += 1;
	}
	if (in->in_ampdu) {
		rt_len = (rt_len + 3) & ~3;
		present |= 1u << 20;
		hdr_buf[rt_len] = (u8)in->ampdu_ref;
		hdr_buf[rt_len + 1] = (u8)(in->ampdu_ref >> 8);
		hdr_buf[rt_len + 2] = (u8)(in->ampdu_ref >> 16);
		hdr_buf[rt_len + 3] = (u8)(in->ampdu_ref >> 24);
		rt_len += 8;
	}
	if (in->rate >= 0x2c && in->rate <= 0x53) {
		present |= 1u << 21;
		if (rt_len & 1)
			rt_len++;
		tmp = have_phy ? 0x0040 : 0;
		hdr_buf[rt_len] = (u8)tmp;
		rt_len += 3;
		if (have_phy) {
			if (bw == 1)
				hdr_buf[rt_len] = 1;
			else if (bw == 2)
				hdr_buf[rt_len] = 4;
			else if (bw == 3)
				hdr_buf[rt_len] = 11;
		}
		rt_len += 1;
		nss = (u8)((in->rate - 0x2c) / 10 + 1);
		hdr_buf[rt_len] = (u8)((data_rate[in->rate] << 4) | nss);
		rt_len += 4;
		rt_len += 4;
	}
	hdr_buf[2] = (u8)rt_len;
	hdr_buf[3] = (u8)(rt_len >> 8);
	hdr_buf[4] = (u8)present;
	hdr_buf[5] = (u8)(present >> 8);
	hdr_buf[6] = (u8)(present >> 16);
	hdr_buf[7] = (u8)(present >> 24);
	return rt_len;
}

static unsigned int max_len_seen;
static FILE *pcap;

static void pcap_frame(const u8 *hdr, unsigned int len)
{
	/* a null data frame behind the header, so that a dissector has something to decode */
	static const u8 frame[24] = {
		0x48, 0x01, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x01, 0x02, 0x00, 0x00, 0x00, 0x00, 0x02,
		0x02, 0x00, 0x00, 0x00, 0x00, 0x01, 0x10, 0x00,
	};
	u32 rec[4] = { 0, 0, len + sizeof(frame), len + sizeof(frame) };

	fwrite(rec, sizeof(rec), 1, pcap);
	fwrite(hdr, len, 1, pcap);
	fwrite(frame, sizeof(frame), 1, pcap);
}

static void one(const struct rtw_rx_rtap *in)
{
	u8 *buf = malloc(RTW_RX_RTAP_MAX_LEN);
	u8 old[64];
	struct parsed p;
	const char *err;
	unsigned int len, oldlen, i, n = 0;
	u8 chains = in->chain_mask & 0x0f;
	int ht = in->rate >= 0x0c && in->rate <= 0x2b, vht = in->rate >= 0x2c && in->rate <= 0x53;

	if (!buf)
		abort();
	memset(buf, 0xa5, RTW_RX_RTAP_MAX_LEN);
	len = rtw_rx_rtap_build(in, buf);
	CHECK(len <= RTW_RX_RTAP_MAX_LEN, "header of %u bytes", len);
	if (len > max_len_seen)
		max_len_seen = len;

	err = parse(buf, len, &p);
	CHECK(!err, "rate 0x%02x bw %u/%u ampdu %u chains 0x%x: %s",
		in->rate, in->have_bw, in->bw, in->in_ampdu, in->chain_mask, err ? err : "");
	if (!err) {
		CHECK(p.len == len, "announced length %u, returned %u", p.len, len);
		CHECK(p.flags == in->flags, "flags");
		CHECK(p.freq == in->chan_freq, "frequency");
		CHECK((p.chan_flags & (RTW_RTAP_CHAN_2GHZ | RTW_RTAP_CHAN_5GHZ)) == in->chan_band, "band");
		CHECK(p.have_rate == (in->rate <= 0x0b), "rate presence at 0x%02x", in->rate);
		CHECK(!!(p.chan_flags & RTW_RTAP_CHAN_CCK) == (in->rate <= 0x03)
			&& !!(p.chan_flags & RTW_RTAP_CHAN_OFDM) == (in->rate >= 0x04 && in->rate <= 0x0b)
			&& !!(p.chan_flags & RTW_RTAP_CHAN_DYN) == (in->rate > 0x0b), "modulation flags at 0x%02x", in->rate);
		CHECK(p.have_signal == !!in->have_signal, "signal presence");
		if (p.have_signal)
			CHECK(p.signal == in->signal, "signal %d, want %d", p.signal, in->signal);
		CHECK(p.rx_flags == 0, "RX flags");
		CHECK(p.have_mcs == ht && p.have_vht == vht, "MCS/VHT presence at 0x%02x", in->rate);
		if (p.have_mcs) {
			CHECK(p.mcs[2] == in->rate - 0x0c, "MCS index");
			CHECK((p.mcs[0] & 0x02) && !!(p.mcs[0] & 0x01) == (in->have_bw && in->bw <= 1), "MCS known");
			if (p.mcs[0] & 0x01)
				CHECK((p.mcs[1] & 3) == in->bw, "MCS bandwidth");
		}
		if (p.have_vht) {
			static const u8 vht_bw[4] = { 0, 1, 4, 11 };

			CHECK(get16(p.vht) == (in->have_bw ? 0x0040 : 0), "VHT known");
			if (in->have_bw)
				CHECK(p.vht[3] == vht_bw[in->bw & 3], "VHT bandwidth %u for %u", p.vht[3], in->bw);
			CHECK((p.vht[4] >> 4) == (in->rate - 0x2c) % 10 && (p.vht[4] & 0x0f) == (in->rate - 0x2c) / 10 + 1,
				"VHT MCS/NSS 0x%02x at rate 0x%02x", p.vht[4], in->rate);
			CHECK(!p.vht[5] && !p.vht[6] && !p.vht[7], "VHT users 1..3");
		}
		CHECK(p.have_ampdu == !!in->in_ampdu, "A-MPDU presence");
		if (p.have_ampdu)
			CHECK(get32(p.ampdu) == in->ampdu_ref && get16(p.ampdu + 4) == 0, "A-MPDU reference");

		/* one extended word per valid chain, in chain order, and then no common antenna field */
		for (i = 0; i < 4; i++) {
			if (!(chains & (1u << i)))
				continue;
			CHECK(n < p.nchains && p.chain_antenna[n] == i && p.chain_signal[n] == in->chain_signal[i],
				"chain %u: entry %u of %u", i, n, p.nchains);
			n++;
		}
		CHECK(p.nchains == n && p.words == 1 + n, "%u chain entries in %u words, want %u", p.nchains, p.words, n);
		CHECK(p.have_antenna == (n == 0), "common antenna field with %u chains", n);
		if (pcap)
			pcap_frame(buf, len);
	}

	/* nothing changes for a frame without per-chain values */
	if (!chains && !!in->have_signal == !!in->have_bw) {
		oldlen = old_header(in, old);
		CHECK(oldlen == len && !memcmp(old, buf, len),
			"rate 0x%02x bw %u/%u ampdu %u: differs from the header before the builder (%u vs %u bytes)",
			in->rate, in->have_bw, in->bw, in->in_ampdu, len, oldlen);
	}
	free(buf);
}

void test_rtap(const char *pcap_path)
{
	struct rtw_rx_rtap in;
	unsigned int rate, bwk, ampdu, mask, sig;

	if (pcap_path) {
		/* pcap, microsecond timestamps, LINKTYPE_IEEE802_11_RADIOTAP */
		static const u32 gh[6] = { 0xa1b2c3d4, 0x00040002, 0, 0, 65535, 127 };

		pcap = fopen(pcap_path, "wb");
		if (!pcap) {
			perror(pcap_path);
			exit(2);
		}
		fwrite(gh, sizeof(gh), 1, pcap);
	}

	for (rate = 0; rate <= 0x56; rate++) {
		for (bwk = 0; bwk < 5; bwk++) {	/* no PHY status, then 20/40/80/160 */
			for (ampdu = 0; ampdu < 2; ampdu++) {
				for (mask = 0; mask < 16; mask++) {
					for (sig = 0; sig < 2; sig++) {
						memset(&in, 0, sizeof(in));
						in.rate = (u8)rate;
						in.have_bw = bwk > 0;
						in.bw = bwk ? (u8)(bwk - 1) : 0;
						in.in_ampdu = (u8)ampdu;
						in.ampdu_ref = 0x01020304u + rate;
						/* chains only with a PHY status, never for CCK */
						if (mask && (!in.have_bw || rate <= 0x03))
							continue;
						in.chain_mask = (u8)mask;
						in.chain_signal[0] = -41;
						in.chain_signal[1] = -52;
						in.chain_signal[2] = -63;
						in.chain_signal[3] = -109;
						in.have_signal = in.have_bw && sig;
						if (!in.have_bw && sig)
							continue;
						in.signal = -47;
						in.flags = (rate & 1) ? 0x10 : 0x50;
						in.chan_freq = (rate & 2) ? 5180 : 2437;
						in.chan_band = (rate & 2) ? RTW_RTAP_CHAN_5GHZ : RTW_RTAP_CHAN_2GHZ;
						one(&in);
					}
				}
			}
		}
	}
	/* chain bits past the fourth are not chains */
	memset(&in, 0, sizeof(in));
	in.rate = 0x2c;
	in.have_bw = 1;
	in.chain_mask = 0xf0;
	one(&in);

	CHECK(max_len_seen == RTW_RX_RTAP_MAX_LEN, "longest header %u bytes, RTW_RX_RTAP_MAX_LEN is %u",
		max_len_seen, RTW_RX_RTAP_MAX_LEN);
	if (pcap)
		fclose(pcap);
}
