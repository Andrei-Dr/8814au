// SPDX-License-Identifier: GPL-2.0
/*
 * An injected frame that asks for none of the fields injection learned after
 * 31b3976ea (no TX flags or TX flags without RTS / CTS, no MCS sub-channel, no
 * VHT group): what the driver's own functions, cut out of a tree, make of it.
 * For each request of the shapes the common tools send (an empty header, TX
 * flags with and without NOACK, a retry count, a legacy rate, an MCS, a VHT
 * rate) on each band and tuned width, and for a group-addressed, a unicast and
 * a control frame: the rate the request resolves to, the attributes the
 * descriptor is filled from and the descriptor bytes the injection's fill
 * writes. make untouched compares the lines with the ones the same program
 * printed built from 31b3976ea (untouched.31b3976ea.txt), byte for byte.
 *
 * Only fields both trees have are set and printed; in a tree that has the
 * newer fields, those must come out as a frame that asked for none of them
 * gets them (no protection, no sub-channel, no group): that is checked here,
 * and a failure is a line on stderr and the exit status.
 */
#include <stdio.h>
#include <stdlib.h>

#include "shim.h"
#include "rtw_inject_raw.h"
#include "rtw_mgnt_agg.h"

#ifdef SHIM_INJECT_QUEUE
#include "rtw_inject_queue.h"
#endif
#include "desc_extract.h"
#define CONFIG_BEAMFORMING
#include "xmit_common.h"
#undef CONFIG_BEAMFORMING
#include "mlme_extract.h"

#ifdef SHIM_INJECT_QUEUE
#define FILL_ATTRIB(ad, at, pf, len, req, rate)	rtw_inject_fill_attrib(ad, at, pf, len, req, rate, QSLT_MGNT)
#else
#define FILL_ATTRIB(ad, at, pf, len, req, rate)	rtw_inject_fill_attrib(ad, at, pf, len, req, rate)
#endif

static unsigned long failures;

static const u8 group_frame[24] = {	/* a probe request to the broadcast address */
	0x40, 0x00, 0x00, 0x00, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x02, 0x00, 0x00, 0x00, 0x00, 0x01,
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x30, 0x12 };
static const u8 unicast_frame[24] = {	/* an action frame to one station */
	0xd0, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x02, 0x02, 0x00, 0x00, 0x00, 0x00, 0x01,
	0x02, 0x00, 0x00, 0x00, 0x00, 0x02, 0x70, 0x45 };
static const u8 ctl_frame[10] = {	/* an ACK */
	0xd4, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x02 };

static const struct { const char *name; const u8 *b; unsigned int len; } frames[] = {
	{ "group", group_frame, sizeof(group_frame) },
	{ "unicast", unicast_frame, sizeof(unicast_frame) },
	{ "ctl", ctl_frame, sizeof(ctl_frame) },
};

static void hex(const char *what, const u8 *b, unsigned int n)
{
	unsigned int i;

	printf(" %s", what);
	for (i = 0; i < n; i++)
		printf("%02x", b[i]);
}

static void one(const char *what, unsigned int band, unsigned int width, const struct rtw_inject_req *asked)
{
	unsigned int f;

	for (f = 0; f < sizeof(frames) / sizeof(frames[0]); f++) {
		_adapter ad = { .hal = { .current_band_type = (u8)band, .current_channel_bw = (u8)width, .tx_nss = 3,
					 .nCur40MhzPrimeSC = 1, .nCur80MhzPrimeSC = 1 } };
		struct rtw_inject_req req = *asked;
		struct rtw_inject_rate rate;
		struct xmit_frame xf;
		u8 room[TXDESC_OFFSET + WLANHDR_OFFSET + 64];
		u8 d[TXDESC_SIZE];
		struct pkt_attrib *a;
		int ret;

		printf("%s %s %s %s", band == BAND_ON_5G ? "5" : "2", width == CHANNEL_WIDTH_80 ? "80" :
		       width == CHANNEL_WIDTH_40 ? "40" : "20", frames[f].name, what);
		memset(&rate, 0, sizeof(rate));
		ret = rtw_inject_resolve_rate(&ad, &req, &rate, 0);
		if (ret) {
			printf(" refused %d\n", -ret);
			continue;
		}
		memset(room, 0, sizeof(room));
		memset(&xf, 0, sizeof(xf));		/* rtw_init_xmitframe(): every frame starts cleared */
		xf.buf_addr = room;
		memcpy(room + TXDESC_OFFSET, frames[f].b, frames[f].len);
		FILL_ATTRIB(&ad, &xf.attrib, room + TXDESC_OFFSET, frames[f].len, &req, &rate);
		a = &xf.attrib;
		memset(d, 0, sizeof(d));
		rtl8814au_fill_txdesc_inject(&ad, a, d);
		/*
		 * the rate (MGN_*, nss, bw, sgi, ldpc, stbc); the attributes (rate, raid, ht_en, bwmode, sgi, ldpc,
		 * stbc, retry_ctrl, pktlen, last_txcmdsz, seqnum, injected, qsel, retry_limit, keep_seq, ra, ta);
		 * the descriptor
		 */
		printf(" %u,%u,%u,%u,%u,%u %u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u", rate.rate, rate.nss, rate.bw,
		       rate.sgi, rate.ldpc, rate.stbc, a->rate, a->raid, a->ht_en, a->bwmode, a->sgi, a->ldpc, a->stbc,
		       a->retry_ctrl, a->pktlen, a->last_txcmdsz, a->seqnum, a->inject.injected, a->inject.qsel,
		       a->inject.retry_limit, a->inject.keep_seq);
		hex("", a->ra, ETH_ALEN);
		hex("", a->ta, ETH_ALEN);
		hex("", d, sizeof(d));
		printf("\n");
#ifdef RTW_INJECT_IGN_RTS
		/* the fields of the newer requests, as a frame that asked for none of them gets them */
		if (a->vcs_mode != NONE_VCS || a->inject.sc || a->txbf_g_id || a->txbf_p_aid || rate.sc ||
		    rate.group_id || rate.partial_aid) {
			failures++;
			fprintf(stderr, "untouched: %s %s: vcs_mode %u sc %u/%u group %u/%u partial_aid %u/%u\n",
				frames[f].name, what, a->vcs_mode, a->inject.sc, rate.sc, a->txbf_g_id, rate.group_id,
				a->txbf_p_aid, rate.partial_aid);
		}
#endif
	}
}

static void requests(unsigned int band, unsigned int width)
{
	static const u8 legacy[] = { 2, 4, 11, 22, 12, 18, 24, 36, 48, 72, 96, 108 };
	struct rtw_inject_req r;
	char what[96];
	unsigned int i, v;

	memset(&r, 0, sizeof(r));
	one("empty", band, width, &r);
	r.has_fcs = 1;
	one("fcs", band, width, &r);
	memset(&r, 0, sizeof(r));
	r.has_tx_flags = 1;
	one("txflags-0", band, width, &r);
	r.tx_flags = IEEE80211_RADIOTAP_F_TX_NOACK;
	one("txflags-noack", band, width, &r);
	for (v = 0; v <= 20; v += 5) {
		memset(&r, 0, sizeof(r));
		r.has_retries = 1;
		r.retries = (u8)v;
		snprintf(what, sizeof(what), "retries-%u", v);
		one(what, band, width, &r);
	}
	for (i = 0; i < sizeof(legacy); i++) {
		memset(&r, 0, sizeof(r));
		r.rate_kind = RTW_INJECT_RATE_LEGACY;
		r.legacy = legacy[i];
		snprintf(what, sizeof(what), "legacy-%u", legacy[i]);
		one(what, band, width, &r);
		r.has_tx_flags = 1;
		r.tx_flags = IEEE80211_RADIOTAP_F_TX_NOACK;
		snprintf(what, sizeof(what), "legacy-%u-noack", legacy[i]);
		one(what, band, width, &r);
	}
	for (i = 0; i < 32; i += 5)
		for (v = 0; v < 16; v++) {
			memset(&r, 0, sizeof(r));
			r.rate_kind = RTW_INJECT_RATE_HT;
			r.mcs = (u8)i;
			r.mcs_known = IEEE80211_RADIOTAP_MCS_HAVE_MCS | (v & 1 ? IEEE80211_RADIOTAP_MCS_HAVE_BW : 0) |
				      IEEE80211_RADIOTAP_MCS_HAVE_GI | IEEE80211_RADIOTAP_MCS_HAVE_FEC |
				      IEEE80211_RADIOTAP_MCS_HAVE_STBC;
			r.mcs_flags = (v & 2 ? IEEE80211_RADIOTAP_MCS_BW_40 : 0) | (v & 4 ? IEEE80211_RADIOTAP_MCS_SGI : 0) |
				      (v & 8 ? IEEE80211_RADIOTAP_MCS_FEC_LDPC | 1 << IEEE80211_RADIOTAP_MCS_STBC_SHIFT : 0);
			snprintf(what, sizeof(what), "mcs-%u-%x", i, v);
			one(what, band, width, &r);
		}
	for (i = 0; i < 10; i += 4)
		for (v = 0; v < 48; v++) {
			static const u8 bws[] = { 0, 1, 4 };

			memset(&r, 0, sizeof(r));
			r.rate_kind = RTW_INJECT_RATE_VHT;
			r.vht_known = IEEE80211_RADIOTAP_VHT_KNOWN_STBC | IEEE80211_RADIOTAP_VHT_KNOWN_GI |
				      (v & 1 ? IEEE80211_RADIOTAP_VHT_KNOWN_BANDWIDTH : 0);
			r.vht_flags = (v & 2 ? IEEE80211_RADIOTAP_VHT_FLAG_SGI : 0) | (v & 4 ? IEEE80211_RADIOTAP_VHT_FLAG_STBC : 0);
			r.vht_coding = v & 8 ? 1 : 0;
			r.vht_bw = bws[(v >> 4) % 3];
			r.vht_mcs_nss = (u8)(i << 4 | (1 + (v >> 4) % 3));
			snprintf(what, sizeof(what), "vht-%u-%x", i, v);
			one(what, band, width, &r);
		}
}

int main(void)
{
	unsigned int band, width;

	for (band = BAND_ON_2_4G; band <= BAND_ON_5G; band++)
		for (width = CHANNEL_WIDTH_20; width <= CHANNEL_WIDTH_80; width++)
			requests(band, width);
	if (failures)
		fprintf(stderr, "untouched: %lu frames got a newer field they did not ask for\n", failures);
	return failures ? 1 : 0;
}
