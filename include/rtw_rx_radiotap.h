/* SPDX-License-Identifier: GPL-2.0 */
/*
 * The radiotap header of a received frame, built from plain values.
 *
 * Monitor mode pushes this header in front of every frame, into headroom
 * reserved when the frame's buffer is allocated. Keeping the builder free of
 * driver state has two uses: its longest output is a constant the allocation
 * can be tied to (RTW_RX_RTAP_MAX_LEN), and tools/rx-parser-test can run it
 * in user space over every combination of fields and check the result with a
 * radiotap parser of its own.
 *
 * Layout: the fields mac80211 emits for the same information, in the same
 * order. When per-chain signal values are known, each chain gets a presence
 * word of its own (antenna signal + antenna index) and the common antenna
 * field is left out, exactly as mac80211 does.
 *
 * Where the caller hands in the frame's quality values (rtw_rx_quality.h;
 * only where the user asked for them), they follow all of that in a vendor
 * namespace: bit 30 of the last presence word, one more presence word that
 * is the vendor's, and behind the last field a header of six bytes (OUI,
 * sub-namespace, the length of what follows) and the block. A reader that
 * does not know the namespace skips it by that length, as radiotap asks.
 */
#ifndef __RTW_RX_RADIOTAP_H__
#define __RTW_RX_RADIOTAP_H__

#ifdef __KERNEL__
#include <linux/types.h>
#include <linux/string.h>
#else
#include "rxparse_host.h"
#endif
#include "rtw_rx_quality.h"

#define RTW_RX_RTAP_CHAINS	4

/*
 * The longest header rtw_rx_rtap_build() writes: 8 bytes of radiotap header,
 * 4 presence words for the chains, flags, rate, channel, signal, RX flags,
 * A-MPDU status, VHT and 4 chains of 2 bytes. The tests check that no input
 * exceeds it and that one reaches it.
 */
#define RTW_RX_RTAP_MAX_LEN	64

/*
 * The quality block: a vendor namespace under the OUI of the chip's maker
 * (the one the driver knows the maker's information elements by), in a
 * sub-namespace of this driver's. One field, bit 0 of the namespace's
 * presence word, RTW_RX_RTAP_QUAL_LEN bytes, aligned to 2:
 *
 *    0  u16  valid       bit RTW_RX_QUAL_V_* set: that value is a measurement
 *    2  s8   snr[4]      per receive path, 0.5 dB
 *    6  s8   evm[4]      per spatial stream, 0.5 dB
 *   10  s8   sig_evm     of the signal field (legacy OFDM), 0.5 dB
 *   11  s8   cfo_short[2]  paths A and B, 312.5 kHz / 128
 *   13  s8   cfo_tail[2]   paths A and B, 312.5 kHz / 128
 *   15  u8   0
 *
 * A value whose bit is clear reads 0 and means nothing. With the block a
 * header is at most RTW_RX_RTAP_QUAL_MAX_LEN bytes: the longest without it,
 * the vendor's presence word, the namespace header and the block.
 */
#define RTW_RX_RTAP_OUI_0		0x00
#define RTW_RX_RTAP_OUI_1		0xe0
#define RTW_RX_RTAP_OUI_2		0x4c
#define RTW_RX_RTAP_QUAL_SUBNS		0x14
#define RTW_RX_RTAP_QUAL_FIELD		0
#define RTW_RX_RTAP_QUAL_LEN		16
#define RTW_RX_RTAP_QUAL_MAX_LEN	90

/* radiotap presence bits used here */
#define RTW_RTAP_FLAGS		1
#define RTW_RTAP_RATE		2
#define RTW_RTAP_CHANNEL	3
#define RTW_RTAP_DBM_ANTSIGNAL	5
#define RTW_RTAP_ANTENNA	11
#define RTW_RTAP_RX_FLAGS	14
#define RTW_RTAP_MCS		19
#define RTW_RTAP_AMPDU_STATUS	20
#define RTW_RTAP_VHT		21
#define RTW_RTAP_NAMESPACE	29	/* radiotap namespace: field numbering restarts */
#define RTW_RTAP_VENDOR_NAMESPACE	30	/* a vendor namespace: its header lies here, the next presence word is its own */
#define RTW_RTAP_EXT		31	/* another presence word follows */

/* channel flags */
#define RTW_RTAP_CHAN_CCK	0x0020
#define RTW_RTAP_CHAN_OFDM	0x0040
#define RTW_RTAP_CHAN_2GHZ	0x0080
#define RTW_RTAP_CHAN_5GHZ	0x0100
#define RTW_RTAP_CHAN_DYN	0x0400

/* RX descriptor rate codes: CCK 0..3, OFDM 4..11, HT MCS0..31, VHT 1..4 SS MCS0..9 */
#define RTW_RTAP_RATE_CCK_LAST	0x03
#define RTW_RTAP_RATE_OFDM_LAST	0x0b
#define RTW_RTAP_RATE_HT_FIRST	0x0c
#define RTW_RTAP_RATE_HT_LAST	0x2b
#define RTW_RTAP_RATE_VHT_FIRST	0x2c
#define RTW_RTAP_RATE_VHT_LAST	0x53

/* bandwidth, as CHANNEL_WIDTH_* */
#define RTW_RTAP_BW_20		0
#define RTW_RTAP_BW_40		1
#define RTW_RTAP_BW_80		2
#define RTW_RTAP_BW_160		3

struct rtw_rx_rtap {
	u16 chan_freq;		/* MHz */
	u16 chan_band;		/* RTW_RTAP_CHAN_2GHZ or RTW_RTAP_CHAN_5GHZ */
	u8 flags;		/* radiotap flags field, as is */
	u8 rate;		/* RX descriptor rate code */
	u8 have_bw;		/* bw is known (a PHY status covers this PPDU) */
	u8 bw;			/* RTW_RTAP_BW_* */
	u8 have_signal;		/* signal is known */
	s8 signal;		/* dBm, combined over the chains */
	u8 in_ampdu;		/* MPDU of an A-MPDU whose first MPDU was seen */
	u32 ampdu_ref;
	u8 chain_mask;		/* chains whose chain_signal is known: bit n for chain n */
	s8 chain_signal[RTW_RX_RTAP_CHAINS];	/* dBm */
	const struct rtw_rx_qual *qual;	/* the frame's quality values, NULL for a header without them */
};

static inline void rtw_rx_rtap_put16(u8 *p, u16 v)
{
	p[0] = (u8)v;
	p[1] = (u8)(v >> 8);
}

static inline void rtw_rx_rtap_put32(u8 *p, u32 v)
{
	p[0] = (u8)v;
	p[1] = (u8)(v >> 8);
	p[2] = (u8)(v >> 16);
	p[3] = (u8)(v >> 24);
}

/*
 * Write the header into buf, which holds RTW_RX_RTAP_MAX_LEN bytes, or
 * RTW_RX_RTAP_QUAL_MAX_LEN where the quality values are handed in, and
 * return its length. Rate codes past RTW_RTAP_RATE_VHT_LAST are reported
 * without a rate field; chain bits past RTW_RX_RTAP_CHAINS are ignored.
 */
static inline unsigned int rtw_rx_rtap_build(const struct rtw_rx_rtap *in, u8 *buf)
{
	/* legacy rates in 500 kb/s: CCK 1, 2, 5.5, 11, then OFDM 6..54 */
	static const u8 legacy_rate[12] = { 2, 4, 11, 22, 12, 18, 24, 36, 48, 72, 96, 108 };
	u32 present = (1u << RTW_RTAP_FLAGS) | (1u << RTW_RTAP_CHANNEL) | (1u << RTW_RTAP_RX_FLAGS);
	u8 chains = in->chain_mask & ((1u << RTW_RX_RTAP_CHAINS) - 1);
	unsigned int words = 1, len, i, left;
	const struct rtw_rx_qual *qual = in->qual;
	/* NOT WIRED YET: the values are not written, as the driver writes none of them today */
	unsigned int vendor = 0;
	u16 chan_flags = in->chan_band;
	u16 known;

	memset(buf, 0, vendor ? RTW_RX_RTAP_QUAL_MAX_LEN : RTW_RX_RTAP_MAX_LEN);

	for (i = 0; i < RTW_RX_RTAP_CHAINS; i++)
		if (chains & (1u << i))
			words++;
	len = 4 + 4 * (words + vendor);

	/* flags */
	buf[len++] = in->flags;

	/* rate: legacy rates only; the byte also aligns the channel field */
	if (in->rate <= RTW_RTAP_RATE_OFDM_LAST) {
		present |= 1u << RTW_RTAP_RATE;
		buf[len] = legacy_rate[in->rate];
		chan_flags |= in->rate <= RTW_RTAP_RATE_CCK_LAST ? RTW_RTAP_CHAN_CCK : RTW_RTAP_CHAN_OFDM;
	} else {
		chan_flags |= RTW_RTAP_CHAN_DYN;
	}
	len++;

	/* channel: frequency, flags */
	rtw_rx_rtap_put16(buf + len, in->chan_freq);
	rtw_rx_rtap_put16(buf + len + 2, chan_flags);
	len += 4;

	/* dBm antenna signal */
	if (in->have_signal) {
		present |= 1u << RTW_RTAP_DBM_ANTSIGNAL;
		buf[len++] = (u8)in->signal;
	}

	/* antenna: only when no chain reports its own */
	if (!chains) {
		present |= 1u << RTW_RTAP_ANTENNA;
		buf[len++] = 0;
	}

	/* RX flags: u16 */
	len = (len + 1) & ~1u;
	len += 2;

	/*
	 * MCS: known, flags, index. The RX descriptor and PHY status carry
	 * no GI, FEC or STBC for this chip, so only the index and, when a
	 * PHY status covers the PPDU, the bandwidth are claimed known.
	 */
	if (in->rate >= RTW_RTAP_RATE_HT_FIRST && in->rate <= RTW_RTAP_RATE_HT_LAST) {
		present |= 1u << RTW_RTAP_MCS;
		buf[len] = 0x02;	/* MCS index known */
		if (in->have_bw && in->bw <= RTW_RTAP_BW_40) {
			buf[len] |= 0x01;	/* bandwidth known */
			buf[len + 1] = in->bw;
		}
		buf[len + 2] = in->rate - RTW_RTAP_RATE_HT_FIRST;
		len += 3;
	}

	/*
	 * A-MPDU status: reference number (u32), flags, delimiter CRC,
	 * reserved. The chip reports no last-subframe or delimiter CRC
	 * information, so the flags claim nothing.
	 */
	if (in->in_ampdu) {
		present |= 1u << RTW_RTAP_AMPDU_STATUS;
		len = (len + 3) & ~3u;
		rtw_rx_rtap_put32(buf + len, in->ampdu_ref);
		len += 8;
	}

	/*
	 * VHT: known (u16), flags, bandwidth, mcs_nss[4], coding, group ID,
	 * partial AID (u16). Only the bandwidth can be known; a single-user
	 * PPDU is described in user 0.
	 */
	if (in->rate >= RTW_RTAP_RATE_VHT_FIRST && in->rate <= RTW_RTAP_RATE_VHT_LAST) {
		u8 idx = in->rate - RTW_RTAP_RATE_VHT_FIRST;

		present |= 1u << RTW_RTAP_VHT;
		len = (len + 1) & ~1u;
		known = in->have_bw ? 0x0040 : 0;
		rtw_rx_rtap_put16(buf + len, known);
		if (in->have_bw) {
			if (in->bw == RTW_RTAP_BW_40)
				buf[len + 3] = 1;
			else if (in->bw == RTW_RTAP_BW_80)
				buf[len + 3] = 4;
			else if (in->bw == RTW_RTAP_BW_160)
				buf[len + 3] = 11;
		}
		buf[len + 4] = (u8)(((idx % 10) << 4) | (idx / 10 + 1));
		len += 12;
	}

	/* per chain: dBm antenna signal, antenna index */
	left = words - 1;
	for (i = 0; i < RTW_RX_RTAP_CHAINS; i++) {
		if (!(chains & (1u << i)))
			continue;
		buf[len++] = (u8)in->chain_signal[i];
		buf[len++] = (u8)i;
	}

	/* the quality values: the namespace header (OUI, sub-namespace, length), then the block */
	if (vendor) {
		len = (len + 1) & ~1u;
		buf[len] = RTW_RX_RTAP_OUI_0;
		buf[len + 1] = RTW_RX_RTAP_OUI_1;
		buf[len + 2] = RTW_RX_RTAP_OUI_2;
		buf[len + 3] = RTW_RX_RTAP_QUAL_SUBNS;
		rtw_rx_rtap_put16(buf + len + 4, RTW_RX_RTAP_QUAL_LEN);
		len += 6;
		rtw_rx_rtap_put16(buf + len, qual->valid);
		for (i = 0; i < RTW_RX_QUAL_PATHS; i++) {
			buf[len + 2 + i] = (u8)qual->snr[i];
			buf[len + 6 + i] = (u8)qual->evm[i];
		}
		buf[len + 10] = (u8)qual->sig_evm;
		for (i = 0; i < RTW_RX_QUAL_CFO_PATHS; i++) {
			buf[len + 11 + i] = (u8)qual->cfo_short[i];
			buf[len + 13 + i] = (u8)qual->cfo_tail[i];
		}
		len += RTW_RX_RTAP_QUAL_LEN;
	}

	/* presence words: the common fields, then one word per chain; the last of them names the vendor's, which follows */
	if (left)
		present |= (1u << RTW_RTAP_EXT) | (1u << RTW_RTAP_NAMESPACE);
	else if (vendor)
		present |= (1u << RTW_RTAP_EXT) | (1u << RTW_RTAP_VENDOR_NAMESPACE);
	rtw_rx_rtap_put32(buf + 4, present);
	for (i = 1; i < words; i++) {
		present = (1u << RTW_RTAP_DBM_ANTSIGNAL) | (1u << RTW_RTAP_ANTENNA);
		if (--left)
			present |= (1u << RTW_RTAP_EXT) | (1u << RTW_RTAP_NAMESPACE);
		else if (vendor)
			present |= (1u << RTW_RTAP_EXT) | (1u << RTW_RTAP_VENDOR_NAMESPACE);
		rtw_rx_rtap_put32(buf + 4 + 4 * i, present);
	}
	if (vendor)
		rtw_rx_rtap_put32(buf + 4 + 4 * words, 1u << RTW_RX_RTAP_QUAL_FIELD);

	/* version 0, pad 0, length */
	rtw_rx_rtap_put16(buf + 2, (u16)len);
	return len;
}

#endif /* __RTW_RX_RADIOTAP_H__ */
