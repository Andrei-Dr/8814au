// SPDX-License-Identifier: GPL-2.0
/*
 * Tests of the frames the module parameter rtw_inject_raw lets the injection
 * entry send (rtw_inject_raw.h): usage inject_raw_test [iterations [seed]]
 *
 * The length rule for every length and parameter value against a second
 * reading of the rule written here. Then the driver's own readers of an
 * injected frame, cut out of its source, on frames of every length from one
 * byte up: each frame is placed the two ways the entry places it, in a
 * buffer of exactly the bytes that way has written or reserved, so that a
 * read of anything else is a sanitizer report, and what the readers took
 * from the frame is checked against the frame. The rate a radiotap header
 * asks for, resolved by the driver's own function for every value of the
 * fields it reads against a second reading of the rule. Then the injection
 * entry itself, cut out of the driver, on frames of every length from none
 * up placed every way it places them, in an skb and buffers of exactly the
 * bytes they hold. Last, that many random bus transfers of short frames
 * against the offsets they produced.
 */
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>

#include "shim.h"
#include "rtw_inject_raw.h"
#include "rtw_mgnt_agg.h"

static unsigned long t_checks, t_failures;

#define CHECK(cond) \
	do { \
		t_checks++; \
		if (!(cond)) { \
			t_failures++; \
			fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond); \
		} \
	} while (0)

#ifdef SHIM_INJECT_QUEUE
#include "rtw_inject_queue.h"
#endif
#include "desc_extract.h"
/*
 * The injection's own functions in the build the driver ships by default,
 * which writes the VHT group fields, and in one without them (make check
 * runs both); the management attribute code is the build without either.
 */
#ifndef INJECT_TEST_NO_BEAMFORMING
#define CONFIG_BEAMFORMING
#endif
#include "xmit_extract.h"
#undef CONFIG_BEAMFORMING
#include "mlme_extract.h"
#include "entry.h"
#include "entry_extract.h"

/* the room one frame has in a management buffer (rtw_monitor_xmit_one()) */
#define MAX_LEN	(XMIT_EXTBUF_ALLOC_SZ - TXDESC_OFFSET)

static uint64_t rnd_state;

static uint32_t rnd(void)
{
	rnd_state = rnd_state * 6364136223846793005ULL + 1442695040888963407ULL;
	return (uint32_t)(rnd_state >> 33);
}

/* the rule, read a second time: the bit lowers the floor to one byte and nothing else */
static bool want_len_ok(unsigned int len, unsigned int max, unsigned int raw)
{
	if (len > max || len == 0)
		return false;
	if (len >= 10)
		return true;
	return (raw & 1) != 0;
}

static void test_len_rule(void)
{
	static const unsigned int raws[] = { 0, 1, 2, 4, 6, 0x80000000u, ~1u, ~0u, 3, 0x10001 };
	static const unsigned int maxes[] = { MAX_LEN, 2048, 24, 11, 10, 9, 2, 1, 0 };
	unsigned int r, m, len;

	/* what the documentation of the parameter promises */
	CHECK(RTW_INJECT_RAW_SHORT == 1);
	CHECK(RTW_INJECT_MIN_FRAME_LEN == 10);
	CHECK(RTW_INJECT_RAW_MIN_FRAME_LEN == 1);

	/* off: as before the parameter existed */
	CHECK(!rtw_inject_len_ok(0, MAX_LEN, 0));
	CHECK(!rtw_inject_len_ok(1, MAX_LEN, 0));
	CHECK(!rtw_inject_len_ok(9, MAX_LEN, 0));
	CHECK(rtw_inject_len_ok(10, MAX_LEN, 0));
	CHECK(rtw_inject_len_ok(MAX_LEN, MAX_LEN, 0));
	CHECK(!rtw_inject_len_ok(MAX_LEN + 1, MAX_LEN, 0));

	/* on: one byte and up; no bytes and too many are refused all the same */
	CHECK(!rtw_inject_len_ok(0, MAX_LEN, RTW_INJECT_RAW_SHORT));
	CHECK(rtw_inject_len_ok(1, MAX_LEN, RTW_INJECT_RAW_SHORT));
	CHECK(rtw_inject_len_ok(9, MAX_LEN, RTW_INJECT_RAW_SHORT));
	CHECK(rtw_inject_len_ok(10, MAX_LEN, RTW_INJECT_RAW_SHORT));
	CHECK(rtw_inject_len_ok(MAX_LEN, MAX_LEN, RTW_INJECT_RAW_SHORT));
	CHECK(!rtw_inject_len_ok(MAX_LEN + 1, MAX_LEN, RTW_INJECT_RAW_SHORT));
	CHECK(!rtw_inject_len_ok(UINT_MAX, MAX_LEN, RTW_INJECT_RAW_SHORT));
	CHECK(!rtw_inject_len_ok(UINT_MAX, MAX_LEN, ~0u));

	/* the other bits of the parameter do not touch the length */
	CHECK(!rtw_inject_len_ok(9, MAX_LEN, ~(unsigned int)RTW_INJECT_RAW_SHORT));

	for (r = 0; r < sizeof(raws) / sizeof(raws[0]); r++)
		for (m = 0; m < sizeof(maxes) / sizeof(maxes[0]); m++)
			for (len = 0; len <= maxes[m] + 3; len++)
				CHECK(rtw_inject_len_ok(len, maxes[m], raws[r]) ==
				      want_len_ok(len, maxes[m], raws[r]));
}

enum { PLACE_OWN, PLACE_SHARED };

/* what the radiotap header of a frame asked for, as the entry's parser leaves it */
static void req_retries(struct rtw_inject_req *req, unsigned int form)
{
	switch (form % 5) {
	case 0:
		break;
	case 1:
		req->has_tx_flags = 1;
		req->tx_flags = IEEE80211_RADIOTAP_F_TX_NOACK;
		req->has_retries = 1;
		req->retries = 7;
		break;
	case 2:
		req->has_retries = 1;
		req->retries = (u8)rnd();
		break;
	case 3:
		req->has_tx_flags = 1;
		break;
	default:
		req->has_tx_flags = 1;
		req->tx_flags = 0x0001;
		req->has_retries = 1;
		req->retries = 200;
		break;
	}
}

static u8 want_retry_limit(const struct rtw_inject_req *req)
{
	if (req->has_tx_flags && (req->tx_flags & IEEE80211_RADIOTAP_F_TX_NOACK))
		return 0;
	if (req->has_retries)
		return req->retries > 63 ? 63 : req->retries;
	return req->has_tx_flags ? 12 : 0;
}

/* an RTS ahead of the frame gets a CTS: a unicast receiver (addr1) that waits for its ACK (no NOACK) */
static bool want_rts_answered(const struct rtw_inject_req *req, const u8 *frame, unsigned int len)
{
	return !(req->has_tx_flags && (req->tx_flags & 0x0008)) && len >= 10 && !(frame[4] & 0x01);
}

/* the header asks for an RTS that nobody would answer: the frame goes without it, counted */
static bool want_rts_ignored(const struct rtw_inject_req *req, const u8 *frame, unsigned int len)
{
	return req->has_tx_flags && (req->tx_flags & 0x0004) && !want_rts_answered(req, frame, len);
}

/*
 * The queue a frame is sent from is a field of its attributes only where
 * the driver chooses one per frame (rtw_inject_queue.h, which the Makefile
 * finds or not): without it, the entry and the readers take no queue.
 */
#ifdef SHIM_INJECT_QUEUE
#define FILL_ATTRIB(ad, at, pf, len, req, rate, qsel)	rtw_inject_fill_attrib(ad, at, pf, len, req, rate, qsel)
#else
#define FILL_ATTRIB(ad, at, pf, len, req, rate, qsel)	((void)(qsel), rtw_inject_fill_attrib(ad, at, pf, len, req, rate))
#endif

/*
 * What a frame of len bytes was handed to the HAL with: got is where the
 * descriptor says the frame starts, a the attributes the readers set.
 */
static void check_placed(const struct pkt_attrib *a, const u8 *got, const u8 *frame, unsigned int len,
			 const struct rtw_inject_req *req, const struct rtw_inject_rate *rate, u8 qsel)
{
	unsigned int fc, i;
	u16 want_seq = 0;

	/* the frame goes out as it came, in the length it came with */
	CHECK(!memcmp(got, frame, len));
	CHECK(a->pktlen == len);
	CHECK(a->last_txcmdsz == len);
	CHECK(a->inject.injected == 1);
	CHECK(a->inject.keep_seq == 1);
#ifdef SHIM_INJECT_QUEUE
	CHECK(a->inject.qsel == qsel);
#else
	(void)qsel;
#endif
	CHECK(a->retry_ctrl == _FALSE);
	CHECK(a->inject.retry_limit == want_retry_limit(req));

	/* a header field the frame does not carry reads as zero, a byte it carries as that byte */
	fc = (len > 0 ? frame[0] : 0) | (len > 1 ? frame[1] << 8 : 0);
	if (len >= 24 && (fc & 0x000c) != 0x0004)
		want_seq = (u16)(frame[22] | frame[23] << 8) >> 4;
	CHECK(a->seqnum == want_seq);
	for (i = 0; i < ETH_ALEN; i++) {
		CHECK(a->ra[i] == (4 + i < len ? frame[4 + i] : 0));
		CHECK(a->ta[i] == (10 + i < len ? frame[10 + i] : 0));
	}

	/* set for every frame, from what the header asked for, never what a frame before it left behind */
	CHECK(a->inject.sc == rate->sc);
	CHECK(a->vcs_mode == (!req->has_tx_flags ? NONE_VCS :
			      req->tx_flags & 0x0004 && want_rts_answered(req, frame, len) ? RTS_CTS :
			      req->tx_flags & 0x0002 ? CTS_TO_SELF : NONE_VCS));
#ifndef INJECT_TEST_NO_BEAMFORMING
	CHECK(a->txbf_g_id == rate->group_id);
	CHECK(a->txbf_p_aid == rate->partial_aid);
#else
	/* a build without the fields: the injection does not write them */
	CHECK(a->txbf_g_id == SHIM_STALE && a->txbf_p_aid == SHIM_STALE);
#endif

	/* the rate: the management default unless the header named one */
	if (req->rate_kind == RTW_INJECT_RATE_DEFAULT) {
		CHECK(a->rate == SHIM_DEFAULT_RATE);
		CHECK(a->raid == SHIM_DEFAULT_RAID);
		CHECK(!a->ht_en);
	} else {
		CHECK(a->rate == rate->rate);
		if (IS_HT_RATE(rate->rate) || IS_VHT_RATE(rate->rate)) {
			CHECK(a->ht_en);
			CHECK(a->bwmode == rate->bw);
			CHECK(a->sgi == rate->sgi);
			CHECK(a->ldpc == rate->ldpc);
			CHECK(a->stbc == rate->stbc);
		} else {
			CHECK(a->raid == (IS_CCK_RATE(rate->rate) ? SHIM_LEGACY_RAID_B : SHIM_LEGACY_RAID_G));
			CHECK(!a->ht_en);
		}
	}
}

/*
 * One frame of exactly len bytes, placed and read as the entry does it.
 * PLACE_OWN is the management buffer the frame has for itself
 * (rtw_monitor_xmit_one()): its first WLANHDR_OFFSET + TXDESC_OFFSET bytes
 * are cleared, then the frame is copied behind the descriptor's room.
 * PLACE_SHARED is a transfer that collects frames (rtw_mon_agg_append()):
 * rtl8814au_mgnt_agg_reserve() has made sure of a descriptor and of the
 * frame or a three-address header, whichever is longer, and the header room
 * is cleared when the frame is shorter. test_entry() runs the entry itself
 * on both. The buffer here ends where those bytes end, and starts as 0xa5
 * so that a field read from room nobody cleared does not read as zero by
 * luck.
 */
static void place_and_read(int how, const u8 *frame, unsigned int len, const struct rtw_inject_req *req,
			   const struct rtw_inject_rate *rate, u8 qsel)
{
	_adapter ad = { .hal = { .current_band_type = BAND_ON_5G, .current_channel_bw = CHANNEL_WIDTH_80, .tx_nss = 3 } };
	struct xmit_frame xf;
	unsigned int room;
	struct rtw_inject_req q;
	u8 *base, *pframe;

	if (how == PLACE_OWN) {
		room = TXDESC_OFFSET + (len > WLANHDR_OFFSET ? len : WLANHDR_OFFSET);
		base = malloc(room);
		if (!base)
			abort();
		memset(base, 0xa5, room);
		xf.buf_addr = base;
		memset(xf.buf_addr, 0, WLANHDR_OFFSET + TXDESC_OFFSET);
		pframe = xf.buf_addr + TXDESC_OFFSET;
		memcpy(pframe, frame, len);
	} else {
		/* the descriptor's place is PACKET_OFFSET_SZ behind what buf_addr is set to */
		room = PACKET_OFFSET_SZ + TXDESC_SIZE + (len < WLAN_HDR_A3_LEN ? WLAN_HDR_A3_LEN : len);
		base = malloc(room);
		if (!base)
			abort();
		memset(base, 0xa5, room);
		pframe = base + PACKET_OFFSET_SZ + TXDESC_SIZE;
		if (len < WLAN_HDR_A3_LEN)
			memset(pframe, 0, WLAN_HDR_A3_LEN);
		memcpy(pframe, frame, len);
		xf.buf_addr = pframe - TXDESC_OFFSET;
	}

	q = *req;
	FILL_ATTRIB(&ad, &xf.attrib, pframe, len, &q, rate, qsel);
	update_mgntframe_attrib_addr(&ad, &xf);

	check_placed(&xf.attrib, pframe, frame, len, req, rate, qsel);
	/* what it asked for and did not get: the RTS nobody answers, on top of what the fields said */
	CHECK(q.ignored == (req->ignored | (want_rts_ignored(req, frame, len) ? RTW_INJECT_IGN_RTS : 0)));
	free(base);
}

/*
 * RTS and CTS-to-self by receiver and ACK policy: an RTS for a unicast
 * frame that waits for its ACK; a frame to a group address, one with NOACK
 * or one with no receiver address goes without the RTS, counted; a
 * CTS-to-self for every frame that asks.
 */
static void test_rts(void)
{
	static const struct { u16 flags; u8 ra0; unsigned int len; u8 vcs; u8 ign; } c[] = {
		{ 0x0004, 0x00, 24, RTS_CTS, 0 },
		{ 0x0004, 0x01, 24, NONE_VCS, RTW_INJECT_IGN_RTS },
		{ 0x0004, 0x33, 24, NONE_VCS, RTW_INJECT_IGN_RTS },
		{ 0x000c, 0x00, 24, NONE_VCS, RTW_INJECT_IGN_RTS },
		{ 0x0004, 0x00, 9, NONE_VCS, RTW_INJECT_IGN_RTS },
		{ 0x0004, 0x00, 10, RTS_CTS, 0 },
		{ 0x0002, 0x00, 24, CTS_TO_SELF, 0 },
		{ 0x0002, 0x01, 24, CTS_TO_SELF, 0 },
		{ 0x000a, 0x00, 24, CTS_TO_SELF, 0 },
		{ 0x0002, 0x00, 4, CTS_TO_SELF, 0 },
		{ 0x0006, 0x00, 24, RTS_CTS, 0 },
		{ 0x0006, 0x01, 24, CTS_TO_SELF, RTW_INJECT_IGN_RTS },
		{ 0x000e, 0x00, 24, CTS_TO_SELF, RTW_INJECT_IGN_RTS },
		{ 0x0000, 0x01, 24, NONE_VCS, 0 },
	};
	_adapter ad = { .hal = { .current_band_type = BAND_ON_5G, .current_channel_bw = CHANNEL_WIDTH_80, .tx_nss = 3 } };
	struct rtw_inject_rate rate = { 0 };
	struct rtw_inject_req q;
	struct xmit_frame xf;
	u8 buf[TXDESC_OFFSET + WLANHDR_OFFSET + 24], *pframe;
	unsigned int i;

	for (i = 0; i < sizeof(c) / sizeof(c[0]); i++) {
		memset(buf, 0, sizeof(buf));
		memset(&xf, 0, sizeof(xf));
		xf.buf_addr = buf;
		pframe = buf + TXDESC_OFFSET;
		pframe[4] = c[i].ra0;
		memset(&q, 0, sizeof(q));
		q.has_tx_flags = 1;
		q.tx_flags = c[i].flags;
		FILL_ATTRIB(&ad, &xf.attrib, pframe, c[i].len, &q, &rate, QSLT_MGNT);
		CHECK(xf.attrib.vcs_mode == c[i].vcs);
		CHECK(q.ignored == c[i].ign);
	}
}

/* the rate forms a radiotap header can ask for, one of each kind that the resolver accepts */
static void req_rate(_adapter *ad, struct rtw_inject_req *req, struct rtw_inject_rate *rate, unsigned int form)
{
	static const u8 ht_raid[] = { RATEID_IDX_GN_N1SS, RATEID_IDX_GN_N2SS, RATEID_IDX_BGN_3SS };
	static const u8 vht_raid[] = { RATEID_IDX_VHT_1SS, RATEID_IDX_VHT_2SS, RATEID_IDX_VHT_3SS };
	struct pkt_attrib attrib;

	memset(rate, 0, sizeof(*rate));
	ad->hal.current_band_type = BAND_ON_5G;
	ad->hal.current_channel_bw = CHANNEL_WIDTH_80;
	ad->hal.tx_nss = 3;

	switch (form % 5) {
	case 0:
		return;
	case 1:
		req->rate_kind = RTW_INJECT_RATE_LEGACY;
		req->legacy = MGN_6M;
		break;
	case 2:
		ad->hal.current_band_type = BAND_ON_2_4G;
		ad->hal.current_channel_bw = CHANNEL_WIDTH_20;
		req->rate_kind = RTW_INJECT_RATE_LEGACY;
		req->legacy = MGN_1M;
		break;
	case 3:
		req->rate_kind = RTW_INJECT_RATE_HT;
		req->mcs_known = IEEE80211_RADIOTAP_MCS_HAVE_MCS | IEEE80211_RADIOTAP_MCS_HAVE_BW |
				 IEEE80211_RADIOTAP_MCS_HAVE_GI;
		req->mcs_flags = IEEE80211_RADIOTAP_MCS_BW_40 | IEEE80211_RADIOTAP_MCS_SGI;
		req->mcs = (u8)(rnd() % 24);
		break;
	default:
		req->rate_kind = RTW_INJECT_RATE_VHT;
		req->vht_known = IEEE80211_RADIOTAP_VHT_KNOWN_BANDWIDTH;
		/* 80 MHz, or a 40 or 20 MHz frame in a part of the 80 MHz channel */
		req->vht_bw = (u8)(rnd() % 2 ? 4 : 5 + rnd() % 6);
		req->vht_mcs_nss = (u8)((rnd() % 6) << 4 | (1 + rnd() % 3));
		req->vht_coding = IEEE80211_RADIOTAP_CODING_LDPC_USER0;
		/* a group id and partial AID, each known or not */
		req->vht_known |= (u16)((rnd() % 4) << 7);
		req->vht_group_id = (u8)(rnd() % 64);
		req->vht_partial_aid = (u16)(rnd() % 512);
		break;
	}
	/* protection asked for or not, whatever else the transmit flags say */
	if (req->has_tx_flags)
		req->tx_flags |= (u16)((rnd() % 4) << 1);

	CHECK(rtw_inject_resolve_rate(ad, req, rate, 0) == 0);

	/* the rate identifier follows the streams: the tables are indexed by them */
	if (req->rate_kind != RTW_INJECT_RATE_LEGACY) {
		CHECK(rate->nss >= 1 && rate->nss <= 3);
		memset(&attrib, 0, sizeof(attrib));
		rtw_inject_set_rate(ad, rate, &attrib);
		/* each table indexed by itself: gcc 13's object-size check takes a table picked by ?: for one with no room */
		CHECK(attrib.raid == (req->rate_kind == RTW_INJECT_RATE_HT ? ht_raid[rate->nss - 1] : vht_raid[rate->nss - 1]));
	}
}

static void test_readers(void)
{
	static const unsigned int more[] = { 63, 64, 65, 100, 1480, MAX_LEN - 1, MAX_LEN };
	/* frame control values that decide what is read: management, control, data, QoS data with four addresses */
	static const u16 fcs[] = { 0x0000, 0x0080, 0x00c4, 0x00d4, 0x0008, 0x0388, 0xffff };
	unsigned int len, n, i, form = 0;
	u8 *frame;

	for (n = 1; n <= 48 + sizeof(more) / sizeof(more[0]); n++) {
		len = n <= 48 ? n : more[n - 49];
		/* a buffer of exactly the frame: the test itself reads nothing behind it */
		frame = malloc(len);
		if (!frame)
			abort();

		for (form = 0; form < 5 * 5 * 8; form++) {
			_adapter ad = { .hal = { .current_band_type = BAND_ON_5G, .current_channel_bw = CHANNEL_WIDTH_80, .tx_nss = 3 } };
			struct rtw_inject_req req = { 0 };
			struct rtw_inject_rate rate;
			u8 qsel = (u8)(rnd() % 0x13);

			for (i = 0; i < len; i++)
				frame[i] = (u8)rnd();
			if (form % 8 < sizeof(fcs) / sizeof(fcs[0])) {
				frame[0] = fcs[form % 8] & 0xff;
				if (len > 1)
					frame[1] = fcs[form % 8] >> 8;
			}
			req_retries(&req, form / 8);
			req_rate(&ad, &req, &rate, form / 40);

			place_and_read(PLACE_OWN, frame, len, &req, &rate, qsel);
			place_and_read(PLACE_SHARED, frame, len, &req, &rate, qsel);
		}
		free(frame);
	}
}

/* the rates a radiotap RATE field can name, in its 500 kb/s units */
static bool want_legacy(u8 v)
{
	switch (v) {
	case 2: case 4: case 11: case 22:
	case 12: case 18: case 24: case 36: case 48: case 72: case 96: case 108:
		return true;
	default:
		return false;
	}
}

/*
 * The rate rule, read a second time: false for a request that is refused,
 * else *w is what the frame is sent with. A rate is refused when the 8814
 * cannot send exactly what was asked for on the channel it is tuned to.
 */
static bool want_rate(const struct rtw_inject_req *q, bool band_5g, u8 cur_bw, u8 tx_nss,
		      unsigned int raw, struct rtw_inject_rate *w)
{
	unsigned int mcs, nss, s;

	memset(w, 0, sizeof(*w));
	w->bw = CHANNEL_WIDTH_20;
	w->nss = 1;

	/*
	 * A group id (known bit 0x0080, 6 bits in the descriptor) and a partial
	 * AID (0x0100, 9 bits): sent with a VHT rate in a build that writes
	 * them, each one only when known; anything else asked for goes out as
	 * zero and counts as ignored.
	 */
	if (q->vht_known & 0x0180) {
		bool bf = true;

#ifdef INJECT_TEST_NO_BEAMFORMING
		bf = false;
#endif
		if (bf && q->rate_kind == RTW_INJECT_RATE_VHT &&
		    (!(q->vht_known & 0x0080) || q->vht_group_id < 64) &&
		    (!(q->vht_known & 0x0100) || q->vht_partial_aid < 512)) {
			w->group_id = q->vht_known & 0x0080 ? q->vht_group_id : 0;
			w->partial_aid = q->vht_known & 0x0100 ? q->vht_partial_aid : 0;
		} else {
			w->ignored |= RTW_INJECT_IGN_VHT_GROUP;
		}
	}

	switch (q->rate_kind) {
	case RTW_INJECT_RATE_LEGACY:
		if (!want_legacy(q->legacy))
			return false;
		/* 1, 2, 5.5 and 11 Mb/s are CCK rates: the 2.4 GHz band only */
		if (band_5g && (q->legacy == 2 || q->legacy == 4 || q->legacy == 11 || q->legacy == 22))
			return false;
		w->rate = q->legacy;
		return true;

	case RTW_INJECT_RATE_HT:
		if (q->mcs > 31)
			return false;
		w->rate = (u8)(MGN_MCS0 + q->mcs);
		w->nss = (u8)(q->mcs / 8 + 1);
		if ((q->mcs_known & 0x01) && (q->mcs_flags & 0x03) == 1)
			w->bw = CHANNEL_WIDTH_40;
		/*
		 * 20L and 20U: the lower half of a 40 MHz channel is descriptor
		 * sub-channel 2, the upper half 1 (the codes the driver gives a
		 * 20 MHz frame on a primary below or above); not tuned to 40 MHz,
		 * the primary channel as before, and counted as ignored
		 */
		if ((q->mcs_known & 0x01) && (q->mcs_flags & 0x03) >= 2) {
			if (cur_bw == CHANNEL_WIDTH_40)
				w->sc = (q->mcs_flags & 0x03) == 2 ? 2 : 1;
			else
				w->ignored |= RTW_INJECT_IGN_SUBCHANNEL;
		}
		w->sgi = (q->mcs_known & 0x04) && (q->mcs_flags & 0x04);
		w->ldpc = (q->mcs_known & 0x10) && (q->mcs_flags & 0x10);
		if (q->mcs_known & 0x20) {
			s = (q->mcs_flags >> 5) & 3;
			if (s && s != w->nss)
				return false;
			w->stbc = s != 0;
		}
		break;

	case RTW_INJECT_RATE_VHT:
		mcs = q->vht_mcs_nss >> 4;
		nss = q->vht_mcs_nss & 0x0f;
		/* VHT is a 5 GHz mode; bit 1 of the parameter lets it through on 2.4 GHz */
		if (!band_5g && !(raw & 2))
			return false;
		if (nss < 1 || nss > 4 || mcs > 9)
			return false;
		w->nss = (u8)nss;
		w->rate = (u8)(MGN_VHT1SS_MCS0 + (nss - 1) * 10 + mcs);
		if (q->vht_known & 0x0040) {
			/*
			 * The sideband codes place a narrower frame in a part of the
			 * channel the radio is tuned to, which must be the width the
			 * code is a part of: 2 and 3 the lower and upper half of 40
			 * MHz (sub-channel 2, 1), 5 and 6 the lower and upper 40 MHz
			 * of 80 (10, 9), 7 to 10 the 20 MHz quarters of 80 from the
			 * lowest (4, 2, 1, 3). 11 to 25 are 160 MHz and its parts.
			 */
			static const u8 sc_of[11] = { 0, 0, 2, 1, 0, 10, 9, 4, 2, 1, 3 };

			if (q->vht_bw == 1)
				w->bw = CHANNEL_WIDTH_40;
			else if (q->vht_bw == 4)
				w->bw = CHANNEL_WIDTH_80;
			else if (q->vht_bw == 2 || q->vht_bw == 3) {
				if (cur_bw != CHANNEL_WIDTH_40)
					return false;
				w->sc = sc_of[q->vht_bw];
			} else if (q->vht_bw >= 5 && q->vht_bw <= 10) {
				if (cur_bw != CHANNEL_WIDTH_80)
					return false;
				w->bw = q->vht_bw <= 6 ? CHANNEL_WIDTH_40 : CHANNEL_WIDTH_20;
				w->sc = sc_of[q->vht_bw];
			} else if (q->vht_bw != 0)
				return false;
		}
		/* the combinations the VHT rate tables leave out; bit 2 of the parameter lets them through */
		if (!(raw & 4)) {
			if (mcs == 9 && w->bw == CHANNEL_WIDTH_20 && nss != 3)
				return false;
			if (mcs == 6 && w->bw == CHANNEL_WIDTH_80 && nss == 3)
				return false;
		}
		w->sgi = (q->vht_known & 0x0004) && (q->vht_flags & 0x04);
		w->stbc = (q->vht_known & 0x0001) && (q->vht_flags & 0x01);
		w->ldpc = q->vht_coding & 0x01;
		break;

	default:
		return true;
	}

	/* streams on air against TX chains; no wider than the tuned channel, which is 80 MHz at most */
	if ((w->stbc ? 2u * w->nss : w->nss) > tx_nss)
		return false;
	if (w->bw != CHANNEL_WIDTH_20 && (w->bw > cur_bw || cur_bw > CHANNEL_WIDTH_80))
		return false;
	return true;
}

static void check_rate(_adapter *ad, const struct rtw_inject_req *q, unsigned int raw)
{
	static const u8 ht_raid[] = {
		RATEID_IDX_GN_N1SS, RATEID_IDX_GN_N2SS, RATEID_IDX_BGN_3SS, RATEID_IDX_BGN_4SS
	};
	static const u8 vht_raid[] = {
		RATEID_IDX_VHT_1SS, RATEID_IDX_VHT_2SS, RATEID_IDX_VHT_3SS, RATEID_IDX_VHT_4SS
	};
	struct rtw_inject_rate got = { 0 }, want;
	struct pkt_attrib attrib;
	bool ok = want_rate(q, ad->hal.current_band_type == BAND_ON_5G, ad->hal.current_channel_bw,
			    ad->hal.tx_nss, raw, &want);
	int ret = rtw_inject_resolve_rate(ad, q, &got, raw);

	CHECK((ret == 0) == ok);
	CHECK(ret == 0 || ret == -EINVAL);
	if (ret || !ok)
		return;

	CHECK(got.bw == want.bw);
	CHECK(got.nss == want.nss);
	CHECK(got.sc == want.sc);
	CHECK(got.group_id == want.group_id);
	CHECK(got.partial_aid == want.partial_aid);
	CHECK(got.ignored == want.ignored);
	if (q->rate_kind == RTW_INJECT_RATE_DEFAULT)
		return;
	CHECK(got.rate == want.rate);
	CHECK(!!got.sgi == !!want.sgi);
	CHECK(!!got.ldpc == !!want.ldpc);
	CHECK(!!got.stbc == !!want.stbc);

	/*
	 * What was accepted is a rate the descriptor has a code for, and its
	 * streams index the rate identifier tables: rtw_inject_set_rate()
	 * runs here on every accepted request, under the sanitizers.
	 */
	memset(&attrib, 0, sizeof(attrib));
	rtw_inject_set_rate(ad, &got, &attrib);
	CHECK(attrib.rate == got.rate);
	if (IS_HT_RATE(got.rate)) {
		CHECK(got.nss >= 1 && got.nss <= 4 && attrib.raid == ht_raid[(got.nss - 1) & 3]);
		CHECK(got.rate - MGN_MCS0 == (int)q->mcs);
	} else if (IS_VHT_RATE(got.rate)) {
		CHECK(got.nss >= 1 && got.nss <= 4 && attrib.raid == vht_raid[(got.nss - 1) & 3]);
	} else {
		CHECK(want_legacy(got.rate));
		CHECK(attrib.raid == (IS_CCK_RATE(got.rate) ? SHIM_LEGACY_RAID_B : SHIM_LEGACY_RAID_G));
	}
}

/*
 * The rate a radiotap header asks for, resolved by the driver's own
 * function for every value of the fields it reads, on both bands, every
 * tuned width, one to eight TX chains and every use of the parameter's bits
 * for rates.
 */
static void test_rates(void)
{
	static const u8 widths[] = { CHANNEL_WIDTH_20, CHANNEL_WIDTH_40, CHANNEL_WIDTH_80, CHANNEL_WIDTH_160 };
	static const u8 mcs_known[] = { 0x01, 0x04, 0x10, 0x20 };
	static const u16 vht_known[] = { 0x0001, 0x0004, 0x0040 };
	static const u8 vht_flags[] = { 0x00, 0x01, 0x04, 0x05 };
	static const u8 vht_bws[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 26, 255 };
	/* the parameter: off, each bit for rates alone, all but each, the bits that are not for rates, all bits */
	static const unsigned int raws[] = {
		0, RTW_INJECT_RAW_VHT_2G, RTW_INJECT_RAW_VHT_MCS, ~(unsigned int)RTW_INJECT_RAW_VHT_2G,
		~(unsigned int)RTW_INJECT_RAW_VHT_MCS, ~(unsigned int)(RTW_INJECT_RAW_VHT_2G | RTW_INJECT_RAW_VHT_MCS), ~0u
	};
	static const u8 chains[] = { 1, 2, 3, 4, 8 };
	unsigned int band, w, n, r, v, k, f, b, c, i;

	/* what the documentation of the parameter promises */
	CHECK(RTW_INJECT_RAW_VHT_2G == 2);
	CHECK(RTW_INJECT_RAW_VHT_MCS == 4);

	/* the rate codes fit the byte they are kept in */
	CHECK(MGN_VHT4SS_MCS9 <= 0xff);
	CHECK(MGN_VHT4SS_MCS9 - MGN_VHT1SS_MCS0 == 39);
	CHECK(MGN_MCS31 - MGN_MCS0 == 31);

	for (band = BAND_ON_2_4G; band <= BAND_ON_5G; band++)
	for (w = 0; w < sizeof(widths); w++)
	/* more chains than any chip has: the bounds on the streams hold without the chains bounding them */
	for (n = 0; n < sizeof(chains); n++)
	for (r = 0; r < sizeof(raws) / sizeof(raws[0]); r++) {
		_adapter ad = { .hal = { .current_band_type = (u8)band, .current_channel_bw = widths[w],
					 .tx_nss = chains[n] } };
		struct rtw_inject_req q = { 0 };

		/* no rate field */
		check_rate(&ad, &q, raws[r]);

		for (v = 0; v < 256; v++) {
			memset(&q, 0, sizeof(q));
			q.rate_kind = RTW_INJECT_RATE_LEGACY;
			q.legacy = (u8)v;
			check_rate(&ad, &q, raws[r]);
		}

		/* HT: the MCS indexes around the ones that exist, every use of the bits the resolver reads */
		for (v = 0; v < 44; v++)
		for (k = 0; k < 16; k++)
		for (f = 0; f < 128; f++) {
			memset(&q, 0, sizeof(q));
			q.rate_kind = RTW_INJECT_RATE_HT;
			q.mcs = (u8)(v < 42 ? v : v == 42 ? 127 : 255);
			q.mcs_known = IEEE80211_RADIOTAP_MCS_HAVE_MCS;
			for (i = 0; i < 4; i++)
				if (k & (1u << i))
					q.mcs_known |= mcs_known[i];
			q.mcs_flags = (u8)f;
			check_rate(&ad, &q, raws[r]);
		}

		/* VHT: every MCS and stream count the field can hold */
		for (v = 0; v < 256; v++)
		for (k = 0; k < 8; k++)
		for (f = 0; f < sizeof(vht_flags); f++)
		for (b = 0; b < sizeof(vht_bws); b++)
		for (c = 0; c < 2; c++) {
			memset(&q, 0, sizeof(q));
			q.rate_kind = RTW_INJECT_RATE_VHT;
			q.vht_mcs_nss = (u8)v;
			for (i = 0; i < 3; i++)
				if (k & (1u << i))
					q.vht_known |= vht_known[i];
			q.vht_flags = vht_flags[f];
			q.vht_bw = vht_bws[b];
			q.vht_coding = (u8)c;
			check_rate(&ad, &q, raws[r]);
		}
	}
}

/* the VHT group id and partial AID, every known combination around the widths, with every rate kind */
static void test_group(void)
{
	static const u8 gids[] = { 0, 1, 62, 63, 64, 200, 255 };
	static const u16 paids[] = { 0, 1, 510, 511, 512, 0x8000, 0xffff };
	unsigned int kind, k, g, p;

	for (kind = RTW_INJECT_RATE_DEFAULT; kind <= RTW_INJECT_RATE_VHT; kind++)
	for (k = 0; k < 4; k++)
	for (g = 0; g < sizeof(gids); g++)
	for (p = 0; p < sizeof(paids) / sizeof(paids[0]); p++) {
		_adapter ad = { .hal = { .current_band_type = BAND_ON_5G, .current_channel_bw = CHANNEL_WIDTH_80,
					 .tx_nss = 3 } };
		struct rtw_inject_req q = { 0 };

		q.rate_kind = (u8)kind;
		q.legacy = 12;
		q.mcs_known = IEEE80211_RADIOTAP_MCS_HAVE_MCS;
		q.vht_mcs_nss = 0x11;
		q.vht_known = (u16)(k << 7);
		q.vht_group_id = gids[g];
		q.vht_partial_aid = paids[p];
		check_rate(&ad, &q, 0);
	}
}

/*
 * One radiotap field as the iterator hands it over, read by the driver's
 * own reader: what it takes, and what it marks as asked for and not done.
 */
static void test_fields(void)
{
	static const u8 vht[12] = { 0xc5, 0x01, 0x05, 0x04, 0x92, 0, 0, 0, 0x01, 0x2a, 0x34, 0x01 };
	struct rtw_inject_req q, zero = { 0 };
	u8 arg[16];
	unsigned int idx, i, f;

	/* the flags: the FCS taken, the short preamble asked for and not done */
	for (f = 0; f < 256; f++) {
		memset(&q, 0, sizeof(q));
		arg[0] = (u8)f;
		rtw_inject_req_field(&q, IEEE80211_RADIOTAP_FLAGS, arg);
		CHECK(q.has_fcs == !!(f & 0x10));
		CHECK(q.ignored == (f & 0x02 ? RTW_INJECT_IGN_SHORT_PREAMBLE : 0));
	}

	memset(&q, 0, sizeof(q));
	arg[0] = 0x06;
	arg[1] = 0x80;
	rtw_inject_req_field(&q, IEEE80211_RADIOTAP_TX_FLAGS, arg);
	CHECK(q.has_tx_flags == 1 && q.tx_flags == 0x8006 && q.ignored == 0);

	/* HT: greenfield is asked for with its format bit known; an MCS field without an index is no request */
	for (f = 0; f < 4; f++) {
		memset(&q, 0, sizeof(q));
		arg[0] = (u8)(IEEE80211_RADIOTAP_MCS_HAVE_MCS | (f & 1 ? 0x08 : 0));
		arg[1] = (u8)(f & 2 ? 0x08 : 0);
		arg[2] = 7;
		rtw_inject_req_field(&q, IEEE80211_RADIOTAP_MCS, arg);
		CHECK(q.rate_kind == RTW_INJECT_RATE_HT && q.mcs == 7);
		CHECK(q.ignored == (f == 3 ? RTW_INJECT_IGN_HT_GREENFIELD : 0));
	}
	memset(&q, 0, sizeof(q));
	arg[0] = 0x08;
	arg[1] = 0x08;
	rtw_inject_req_field(&q, IEEE80211_RADIOTAP_MCS, arg);
	CHECK(!memcmp(&q, &zero, sizeof(q)));

	/* VHT: every byte the reader takes, at its offset in the field */
	memset(&q, 0, sizeof(q));
	rtw_inject_req_field(&q, IEEE80211_RADIOTAP_VHT, vht);
	CHECK(q.rate_kind == RTW_INJECT_RATE_VHT);
	CHECK(q.vht_known == 0x01c5 && q.vht_flags == 0x05 && q.vht_bw == 4 && q.vht_mcs_nss == 0x92);
	CHECK(q.vht_coding == 0x01 && q.vht_group_id == 0x2a && q.vht_partial_aid == 0x0134);
	CHECK(q.ignored == 0);

	/*
	 * Every other field of the first presence word: transmit power,
	 * antenna and RTS retries are asked for and not done, a field with no
	 * transmit meaning changes nothing
	 */
	for (idx = 0; idx < 32; idx++) {
		u8 want;

		if (idx == IEEE80211_RADIOTAP_FLAGS || idx == IEEE80211_RADIOTAP_RATE ||
		    idx == IEEE80211_RADIOTAP_TX_FLAGS || idx == IEEE80211_RADIOTAP_DATA_RETRIES ||
		    idx == IEEE80211_RADIOTAP_MCS || idx == IEEE80211_RADIOTAP_VHT)
			continue;
		want = idx >= 8 && idx <= 10 ? RTW_INJECT_IGN_TX_POWER : idx == 11 ? RTW_INJECT_IGN_ANTENNA :
		       idx == 16 ? RTW_INJECT_IGN_RTS_RETRIES : 0;
		for (i = 0; i < sizeof(arg); i++)
			arg[i] = (u8)rnd();
		memset(&q, 0, sizeof(q));
		rtw_inject_req_field(&q, idx, arg);
		CHECK(q.ignored == want);
		q.ignored = 0;
		CHECK(!memcmp(&q, &zero, sizeof(q)));
	}

	/*
	 * After the last field: the antenna field and the short-preamble flag,
	 * which every received header carries, count only in a header with the
	 * TX flags field; every other request counts either way.
	 */
	for (idx = 0; idx < 0x200; idx++) {
		memset(&q, 0, sizeof(q));
		q.ignored = (u8)idx;
		q.has_tx_flags = idx >> 8;
		rtw_inject_req_done(&q);
		CHECK(q.ignored == (q.has_tx_flags ? (u8)idx :
				    (u8)idx & ~(RTW_INJECT_IGN_ANTENNA | RTW_INJECT_IGN_SHORT_PREAMBLE)));
		CHECK(q.has_tx_flags == idx >> 8);
	}

	/* what each request is: one bit apiece, in the byte that keeps them */
	CHECK((RTW_INJECT_IGN_TX_POWER | RTW_INJECT_IGN_RTS_RETRIES | RTW_INJECT_IGN_ANTENNA |
	       RTW_INJECT_IGN_SHORT_PREAMBLE | RTW_INJECT_IGN_HT_GREENFIELD | RTW_INJECT_IGN_SUBCHANNEL |
	       RTW_INJECT_IGN_VHT_GROUP | RTW_INJECT_IGN_RTS) == 0xff);
}

/* a descriptor field, bit by bit: dword-aligned offset in bytes, first bit, width (all fields here are under 32 bits) */
static void desc_put(u8 *d, unsigned int off, unsigned int bit, unsigned int len, unsigned int v)
{
	unsigned int i, b;

	for (i = 0; i < len; i++) {
		b = bit + i;
		if (v >> i & 1)
			d[off + b / 8] |= (u8)(1u << (b % 8));
		else
			d[off + b / 8] &= (u8)~(1u << (b % 8));
	}
}

#define DESC_LEN	40

/*
 * The descriptor an injected frame gets, by the HAL's own fill, against
 * the field offsets read from the 8814A's descriptor layout a second time:
 * what a frame that asks for none of the new settings got before, plus the
 * sub-channel and the protection it asked for.
 */
static void test_desc(void)
{
	static const u8 tuned[] = { CHANNEL_WIDTH_20, CHANNEL_WIDTH_40, CHANNEL_WIDTH_80 };
	static const u8 scs[] = { 0, 1, 2, 3, 4, 9, 10 };
	unsigned int t, p40, p80, bw, s, v, band, x;
	u8 d[DESC_LEN], want[DESC_LEN];

	for (t = 0; t < sizeof(tuned); t++)
	for (p40 = 1; p40 <= 2; p40++)
	for (p80 = 1; p80 <= 2; p80++)
	for (bw = CHANNEL_WIDTH_20; bw <= tuned[t]; bw++)
	for (s = 0; s < sizeof(scs); s++)
	for (v = NONE_VCS; v <= CTS_TO_SELF; v++)
	for (band = BAND_ON_2_4G; band <= BAND_ON_5G; band++)
	for (x = 0; x < 8; x++) {
		_adapter ad = { .hal = { .current_band_type = (u8)band, .current_channel_bw = tuned[t], .tx_nss = 3,
					 .nCur40MhzPrimeSC = (u8)p40, .nCur80MhzPrimeSC = (u8)p80 } };
		struct pkt_attrib a = { 0 };
		unsigned int want_bw = 0, want_sc = 0;

		a.bwmode = (u8)bw;
		a.inject.sc = scs[s];
		a.vcs_mode = (u8)v;
		a.sgi = x & 1;
		a.ldpc = !!(x & 2);
		a.stbc = !!(x & 4);
		a.inject.retry_limit = (u8)(rnd() % 64);
		memset(d, 0, sizeof(d));
		rtl8814au_fill_txdesc_inject(&ad, &a, d);

		/* the bandwidth and sub-channel the HAL's mappings give the frame's width on this tuning */
		if (tuned[t] == CHANNEL_WIDTH_80)
			want_bw = bw == CHANNEL_WIDTH_80 ? 2 : bw == CHANNEL_WIDTH_40 ? 1 : 0;
		else if (tuned[t] == CHANNEL_WIDTH_40)
			want_bw = bw != CHANNEL_WIDTH_20;
		if (scs[s])
			want_sc = scs[s];
		else if (tuned[t] == CHANNEL_WIDTH_80 && bw == CHANNEL_WIDTH_40)
			want_sc = p80 == 1 ? 10 : 9;
		else if (tuned[t] == CHANNEL_WIDTH_80 && bw == CHANNEL_WIDTH_20)
			want_sc = p80 == 1 ? (p40 == 1 ? 4 : 2) : (p40 == 1 ? 1 : 3);
		else if (tuned[t] == CHANNEL_WIDTH_40 && bw == CHANNEL_WIDTH_20)
			want_sc = p40 == 2 ? 1 : 2;
		/* a 20 MHz frame that asked for no place: the fields stay as the descriptor was cleared */
		if (bw == CHANNEL_WIDTH_20 && !scs[s])
			want_bw = want_sc = 0;

		/* every field the fill writes, and nothing else in the descriptor */
		memset(want, 0, sizeof(want));
		desc_put(want, 12, 10, 1, 1);				/* no rate fallback */
		desc_put(want, 20, 5, 2, want_bw);
		desc_put(want, 20, 0, 4, want_sc);
		desc_put(want, 20, 4, 1, x & 1);			/* short guard interval */
		desc_put(want, 20, 7, 1, !!(x & 2));			/* LDPC */
		desc_put(want, 20, 8, 2, !!(x & 4));			/* STBC */
		desc_put(want, 16, 17, 1, 1);				/* the frame's own retry limit */
		desc_put(want, 16, 18, 6, a.inject.retry_limit);
		/* protection: RTS/CTS or CTS-to-self, 24 Mb/s falling back to the band's lowest rate; never the short RTS preamble */
		desc_put(want, 12, 12, 1, v == RTS_CTS);
		desc_put(want, 12, 11, 1, v == CTS_TO_SELF);
		desc_put(want, 16, 24, 5, v != NONE_VCS ? 0x08 : 0);
		desc_put(want, 16, 13, 4, v != NONE_VCS && band == BAND_ON_5G ? 4 : 0);
		CHECK(!memcmp(d, want, sizeof(want)));
	}
}

#define MAX_FRAMES	64

/* a frame's length: mostly the ones the parameter adds */
static u32 short_len(void)
{
	u32 r = rnd() % 16;

	if (r < 10)
		return 1 + rnd() % 9;
	if (r < 14)
		return 10 + rnd() % 30;
	return 40 + rnd() % 1900;
}

static bool fits(const struct rtw_mgnt_agg_layout *l, u32 len, u32 size)
{
	/* rtl8814au_mgnt_agg_reserve() */
	return rtw_mgnt_agg_layout_fits(l, TXDESC_SIZE, len < WLAN_HDR_A3_LEN ? WLAN_HDR_A3_LEN : len, size);
}

/* descriptors after the first frame's that start in the bus packet offset at is in */
static u32 starts_in_packet(const u32 *off, u32 n, u32 at, u32 bulk)
{
	u32 i, cnt = 0;

	for (i = 1; i < n; i++)
		if (off[i] / bulk == at / bulk)
			cnt++;
	return cnt;
}

/*
 * One random transfer that collects short frames, checked against the
 * offsets it produced: every frame and the header room that is cleared for
 * it lie inside the buffer and behind all the frames before it, and no bus
 * packet gets more descriptors than with frames of a valid length.
 */
static void test_transfer(void)
{
	static const u32 sizes[] = { XMIT_EXTBUF_SHARE_SZ, XMIT_EXTBUF_ALLOC_SZ, 4096 };
	static const u32 bulks[] = { 64, 512, 1024 };
	struct rtw_mgnt_agg_layout l;
	u32 off[MAX_FRAMES + 1], end[MAX_FRAMES + 1];
	u32 size = sizes[rnd() % 3], bulk = bulks[rnd() % 3];
	u32 dpp = 2 + rnd() % 14, max_frames = 2 + rnd() % (MAX_FRAMES - 1);
	u32 len = short_len(), n = 1, i;
	bool full = false;

	if (!rtw_mgnt_agg_can_share(TXDESC_OFFSET, TXDESC_SIZE, len, size))
		return;

	rtw_mgnt_agg_layout_open(&l, TXDESC_OFFSET, len, bulk);
	off[0] = 0;
	end[0] = l.tail;
	CHECK(l.tail == TXDESC_OFFSET + len);

	while (!full) {
		u32 at;

		len = short_len();
		if (!fits(&l, len, size))
			break;
		at = rtw_mgnt_agg_layout_next(&l);
		CHECK(starts_in_packet(off, n, at, bulk) < dpp);
		/* the header room that is cleared: inside the buffer, behind the frame before */
		CHECK(at >= end[n - 1]);
		CHECK(at + TXDESC_SIZE + WLAN_HDR_A3_LEN <= size);
		off[n] = at;
		end[n] = at + TXDESC_SIZE + len;
		n++;
		full = rtw_mgnt_agg_layout_add(&l, TXDESC_SIZE, len, bulk, dpp, n, max_frames);
		CHECK(l.tail == end[n - 1]);
		if (full)
			CHECK(n == max_frames ||
			      starts_in_packet(off, n, rtw_mgnt_agg_layout_next(&l), bulk) == dpp);
		else
			CHECK(n < max_frames &&
			      starts_in_packet(off, n, rtw_mgnt_agg_layout_next(&l), bulk) < dpp);
	}

	CHECK(n <= max_frames);
	CHECK(l.tail <= size);
	for (i = 0; i < n; i++) {
		CHECK(off[i] % 8 == 0);
		CHECK(end[i] <= size);
		if (i) {
			CHECK(off[i] >= end[i - 1]);
			CHECK(off[i] - end[i - 1] < 8);
			CHECK(starts_in_packet(off, n, off[i], bulk) <= dpp);
		}
	}
}

/*
 * The injection entry itself (rtw_monitor_xmit_one(), rtw_mon_agg_append(),
 * rtw_mon_xmit_drop(), cut out of the driver; entry.h has what they call).
 * Every way the entry places a frame or leaves it, for frames of every
 * length from none up, with and without an FCS, behind two lengths of
 * radiotap header, for every value of the parameter's three bits and for
 * rates the bits for rates decide. The skb holds exactly the frame's bytes,
 * and a read of anything behind the frame (its FCS included) is a failure;
 * the buffers hold exactly the room the driver gives a frame.
 */
enum { WAY_OWN, WAY_FIRST, WAY_SHARED, WAY_NO_ROOM, WAY_NO_BUF, WAY_CANNOT_TX, WAY_DOWN, WAY_CH_OUT, WAYS };
enum { FORM_MGNT, FORM_VHT_2G, FORM_VHT_MCS9_20, FORM_VHT_2G_MCS9_20, FORMS };

/* a rate the parameter's bits for rates decide: is it sent with raw? */
static bool entry_rate(_adapter *ad, struct rtw_inject_req *req, unsigned int form, unsigned int raw,
		       struct rtw_inject_rate *want)
{
	bool g = form == FORM_VHT_2G || form == FORM_VHT_2G_MCS9_20;
	bool mcs9 = form == FORM_VHT_MCS9_20 || form == FORM_VHT_2G_MCS9_20;

	ad->hal.current_band_type = g ? BAND_ON_2_4G : BAND_ON_5G;
	ad->hal.current_channel_bw = g ? CHANNEL_WIDTH_20 : CHANNEL_WIDTH_80;
	ad->hal.tx_nss = 3;
	memset(want, 0, sizeof(*want));
	if (form == FORM_MGNT)
		return true;

	/* one stream, 20 MHz: MCS 9 is the combination the standard leaves out */
	req->rate_kind = RTW_INJECT_RATE_VHT;
	req->vht_known = IEEE80211_RADIOTAP_VHT_KNOWN_BANDWIDTH;
	req->vht_bw = 0;
	req->vht_mcs_nss = (u8)((mcs9 ? 9 : 0) << 4 | 1);
	/* the attributes such a frame goes out with: as the resolver gives them with every bit set */
	CHECK(rtw_inject_resolve_rate(ad, req, want, 0x7) == 0);
	CHECK(want->rate == (mcs9 ? MGN_VHT1SS_MCS9 : MGN_VHT1SS_MCS0));
	return (!g || (raw & 0x2)) && (!mcs9 || (raw & 0x4));
}

static void entry_one(unsigned int total, bool fcs, unsigned int raw, unsigned int way, unsigned int form,
		      unsigned int rtap_len, bool vif)
{
	static const u16 fcs_vals[] = { 0x0000, 0x0080, 0x00c4, 0x00d4, 0x0008, 0x0388, 0xffff, 0x00b4 };
	_adapter ad = { .bup = 1, .hw_init = 1, .rfctl = { .oper_ch_in_set = 1 } };
	struct net_device primary = { .adapter = &ad }, other = { .adapter = &ad };
	struct xmit_buf first_buf = { 0 };
	struct xmit_frame first = { .pxmitbuf = &first_buf };
	struct rtw_inject_rate want_rate;
	struct sk_buff skb = { 0 };
	unsigned int len, i;
	bool len_valid, sent, waits;
	int ret, to;
	u8 *frame;

	shim_end_frame();
	memset(&shim, 0, sizeof(shim));
	shim.raw = raw;
	ad.pnetdev = &primary;
	req_retries(&shim.req, total + way);
	shim.req.has_fcs = fcs;
	/* something the header asked for and the driver does not do, on every third frame */
	shim.req.ignored = (total + form) % 3 ? 0 : RTW_INJECT_IGN_ANTENNA;
	sent = entry_rate(&ad, &shim.req, form, raw, &want_rate);
	/* and on others a group id no frame can carry, which the rate rules count as ignored */
	if ((total + form) % 3 == 1) {
		shim.req.vht_known |= IEEE80211_RADIOTAP_VHT_KNOWN_GROUP_ID;
		shim.req.vht_group_id = 99;
	}

	/* what the entry has to judge: the frame without the sender's FCS */
	len_valid = !fcs || total >= 4;
	len = len_valid ? total - (fcs ? 4 : 0) : 0;
	sent = sent && len_valid && want_len_ok(len, MAX_LEN, raw);

	skb.len = rtap_len + total;
	skb.data = shim_block(skb.len, 0);
	skb.data[2] = (u8)rtap_len;
	skb.end = rtap_len + len;
	frame = skb.data + rtap_len;
	for (i = 0; i < total; i++)
		frame[i] = (u8)rnd();
	if (total > 0)
		frame[0] = fcs_vals[(total + form) % 8] & 0xff;
	if (total > 1)
		frame[1] = fcs_vals[(total + form) % 8] >> 8;

	switch (way) {
	case WAY_FIRST:
		/* two buffers in flight besides the frame's own: it opens a transfer */
		ad.xmitpriv.mon_agg_inflight = 1;
		ad.xmitpriv.free_xmit_extbuf_cnt = NR_XMIT_EXTBUFF - 2;
		break;
	case WAY_NO_ROOM:
		shim.no_room = true;
		/* fall through */
	case WAY_SHARED:
		first.attrib.inject.qsel = QSLT_MGNT;
		ad.xmitpriv.mon_agg_open = 1;
		ad.xmitpriv.mon_agg_first = &first;
		/* the frame fills the transfer on every other try: it goes out at once */
		shim.full = way == WAY_SHARED && (total + form) % 2;
		break;
	case WAY_NO_BUF:
		shim.no_buf = true;
		break;
	case WAY_CANNOT_TX:
		ad.cannot_tx = 1;
		break;
	case WAY_DOWN:
		ad.bup = 0;
		break;
	case WAY_CH_OUT:
		/* the radio is on a channel the channel plan in force lacks: nothing is sent, whatever the parameter */
		ad.rfctl.oper_ch_in_set = 0;
		break;
	}

	ret = rtw_monitor_xmit_one(&skb, vif ? &other : &primary);

	/* the parameter is read once for the frame; nothing behind the frame is read */
	CHECK(shim.raw_reads == 1);
	CHECK(shim.past_end == 0);
	/* a frame refused by a rule has none of its bytes read: the rules come first */
	if (!sent || way == WAY_DOWN || way == WAY_CH_OUT)
		CHECK(shim.skb_reads == 0);
	/* every frame and buffer taken from the pool went to the HAL or back */
	CHECK(shim.frames == shim.frames_freed);
	CHECK(shim.bufs == shim.bufs_freed);

	/* a frame the rules let through and no buffer takes waits, still the caller's */
	waits = sent && way == WAY_NO_BUF;
	/* off the channel plan the frame is dropped and counted, never kept: no buffer was asked for */
	if (way == WAY_CH_OUT)
		CHECK(shim.frames == 0 && shim.bufs == 0);
	CHECK(ret == (waits ? RTW_MON_XMIT_NOBUF : RTW_MON_XMIT_DONE));
	CHECK(skb.freed == (waits ? 0u : 1u));
	sent = sent && way != WAY_NO_BUF && way != WAY_CANNOT_TX && way != WAY_DOWN && way != WAY_CH_OUT;

	if (sent) {
		to = way == WAY_FIRST ? SHIM_TO_FIRST : way == WAY_SHARED ? SHIM_TO_SHARED : SHIM_TO_OWN;
		CHECK(shim.to == to);
		CHECK(shim.got_len == len);
		CHECK(shim.got_frame_tag == MGNT_FRAMETAG);
		check_placed(&shim.got_attrib, shim.got, frame, len, &shim.req, &want_rate, QSLT_MGNT);
	} else {
		CHECK(shim.to == SHIM_TO_NONE);
	}
	/* a transfer that had no room for the frame went out first; one the frame filled, after it */
	CHECK(shim.agg_xmits == ((way == WAY_NO_ROOM || shim.full) && sent ? 1u : 0u));

	/*
	 * A placed frame is offered for its transmit stamp once, on the list of the
	 * buffer its transfer goes out in, before that transfer is handed on; a
	 * frame not placed, never (one that waits is offered when it is placed).
	 */
	CHECK(shim.holds == (sent ? 1u : 0u));
	if (sent) {
		CHECK(shim.hold_skb == &skb);
		CHECK(shim.hold_head == (way == WAY_SHARED ? (uintptr_t)&first_buf.inject_tstamp : shim.own_head));
		if (way == WAY_SHARED && shim.full)
			CHECK(shim.held_at_agg_xmit == 1);
		if (way != WAY_SHARED)
			CHECK(shim.held_at_xmit == 1);
	}

	/* counted on the netdev it came through: sent, or dropped unless it waits */
	CHECK(ad.xmitpriv.tx_pkts == (sent && !vif ? 1u : 0u));
	CHECK(ad.xmitpriv.tx_bytes == (sent && !vif ? len : 0u));
	CHECK(other.stats.tx_packets == (sent && vif ? 1u : 0u));
	CHECK(other.stats.tx_bytes == (sent && vif ? len : 0u));
	CHECK(primary.stats.tx_packets == 0 && primary.stats.tx_bytes == 0);
	CHECK(ad.xmitpriv.tx_drop == (!sent && !waits && !vif ? 1u : 0u));
	CHECK(shim.vif_drop == (!sent && !waits && vif ? 1u : 0u));
	/* a frame sent without what it asked for counts once; one that waits counts when it goes */
	CHECK(ad.xmitpriv.tx_inject_req_ignored ==
	      (sent && (shim.req.ignored || (shim.req.vht_known & IEEE80211_RADIOTAP_VHT_KNOWN_GROUP_ID) ||
		      want_rts_ignored(&shim.req, frame, len)) ? 1 : 0));

	shim_end_frame();
}

static void test_entry(void)
{
	static const unsigned int more[] = { 1480, MAX_LEN - 1, MAX_LEN, MAX_LEN + 1, MAX_LEN + 2, MAX_LEN + 3,
					     MAX_LEN + 4, MAX_LEN + 5 };
	unsigned int n, total, fcs, raw, way, form;

	for (n = 0; n <= 70 + sizeof(more) / sizeof(more[0]); n++) {
		total = n <= 70 ? n : more[n - 71];
		for (fcs = 0; fcs < 2; fcs++)
			for (raw = 0; raw < 8; raw++)
				for (way = 0; way < WAYS; way++)
					for (form = 0; form < FORMS; form++)
						entry_one(total, fcs, raw, way, form, (n + way) % 2 ? 16 : 8,
							  (n + raw + form) % 2);
	}
}

/*
 * "parse": a header written by someone else (the SDK's own builder, in
 * python/tests) read the way the driver reads it. Each line on stdin is
 * "<tuned width MHz> <2|5 GHz> <radiotap header and frame, in hex>"; each
 * field of the header is found as the kernel's radiotap iterator finds it
 * (its alignment and size, include/net/ieee80211_radiotap.h, in presence
 * order) and handed to the driver's own field reader, then the request is
 * finished, the rate resolved and the attributes filled by the driver's
 * own functions. Each answer is one line: "refused <errno>" or the values
 * the descriptor takes from the request.
 */
static const struct { u8 align, size; } rtap_ns[] = {
	[0] = { 8, 8 }, [1] = { 1, 1 }, [2] = { 1, 1 }, [3] = { 2, 4 }, [4] = { 2, 2 }, [5] = { 1, 1 },
	[6] = { 1, 1 }, [7] = { 2, 2 }, [8] = { 2, 2 }, [9] = { 2, 2 }, [10] = { 1, 1 }, [11] = { 1, 1 },
	[12] = { 1, 1 }, [13] = { 1, 1 }, [14] = { 2, 2 }, [15] = { 2, 2 }, [16] = { 1, 1 }, [17] = { 1, 1 },
	[19] = { 1, 3 }, [20] = { 4, 8 }, [21] = { 2, 12 },
};

static int unhex(const char *s, u8 *out, unsigned int room)
{
	unsigned int n = 0, v;

	while (s[0] && s[1] && s[0] != '\n') {
		if (n == room || sscanf(s, "%2x", &v) != 1)
			return -1;
		out[n++] = (u8)v;
		s += 2;
	}
	return (int)n;
}

/* the requests by the names api/radiotap.json gives them (tx.ignored), "-" for none */
static void print_ignored(u8 ign)
{
	static const struct { u8 bit; const char *name; } n[] = {
		{ RTW_INJECT_IGN_TX_POWER, "tx_power" }, { RTW_INJECT_IGN_RTS_RETRIES, "rts_retries" },
		{ RTW_INJECT_IGN_ANTENNA, "antenna" }, { RTW_INJECT_IGN_SHORT_PREAMBLE, "short_preamble" },
		{ RTW_INJECT_IGN_HT_GREENFIELD, "ht_greenfield" }, { RTW_INJECT_IGN_SUBCHANNEL, "subchannel" },
		{ RTW_INJECT_IGN_VHT_GROUP, "vht_group" }, { RTW_INJECT_IGN_RTS, "rts" },
	};
	const char *sep = " ";
	unsigned int i;

	for (i = 0; i < sizeof(n) / sizeof(n[0]); i++) {
		if (ign & n[i].bit) {
			printf("%s%s", sep, n[i].name);
			sep = ",";
		}
	}
	printf("%s\n", *sep == ' ' ? " -" : "");
}

static int parse_one(unsigned int width, unsigned int ghz, const u8 *buf, unsigned int n)
{
	_adapter ad = { .hal = { .current_band_type = ghz == 5 ? BAND_ON_5G : BAND_ON_2_4G, .tx_nss = 3 } };
	struct rtw_inject_rate rate;
	struct rtw_inject_req req;
	struct xmit_frame xf;
	u8 room[TXDESC_OFFSET + WLANHDR_OFFSET + 64];
	unsigned int it_len, off, bit;
	u32 present;
	int ret;

	ad.hal.current_channel_bw = width == 80 ? CHANNEL_WIDTH_80 : width == 40 ? CHANNEL_WIDTH_40 : CHANNEL_WIDTH_20;
	if (n < 8 || buf[0] != 0)
		return -1;
	it_len = buf[2] | buf[3] << 8;
	present = (u32)buf[4] | (u32)buf[5] << 8 | (u32)buf[6] << 16 | (u32)buf[7] << 24;
	if (it_len < 8 || it_len > n || n - it_len > 64 || (present & 0x80000000u))
		return -1;
	memset(&req, 0, sizeof(req));
	off = 8;
	for (bit = 0; bit < 22; bit++) {
		if (!(present & (1u << bit)))
			continue;
		if (!rtap_ns[bit].size)
			return -1;		/* the kernel's iterator stops at a field it does not know */
		off = (off + rtap_ns[bit].align - 1) & ~(rtap_ns[bit].align - 1u);
		if (off + rtap_ns[bit].size > it_len)
			return -1;
		rtw_inject_req_field(&req, bit, buf + off);
		off += rtap_ns[bit].size;
	}
	rtw_inject_req_done(&req);
	memset(&rate, 0, sizeof(rate));
	ret = rtw_inject_resolve_rate(&ad, &req, &rate, 0);
	if (ret) {
		printf("refused %d\n", -ret);
		return 0;
	}
	memset(room, 0, sizeof(room));
	memset(&xf, 0, sizeof(xf));
	xf.buf_addr = room;
	memcpy(room + TXDESC_OFFSET, buf + it_len, n - it_len);
	FILL_ATTRIB(&ad, &xf.attrib, room + TXDESC_OFFSET, n - it_len, &req, &rate, QSLT_MGNT);
	printf("vcs %s sc %u bw %u rate %u group_id %u partial_aid %u ignored",
	       xf.attrib.vcs_mode == RTS_CTS ? "rts" : xf.attrib.vcs_mode == CTS_TO_SELF ? "cts" : "none",
	       rate.sc, rate.bw, rate.rate, rate.group_id, rate.partial_aid);
	print_ignored((u8)(req.ignored | rate.ignored));
	return 0;
}

static int parse_lines(void)
{
	char line[1024];
	u8 buf[512];
	unsigned int width, ghz;
	int pos, n;

	while (fgets(line, sizeof(line), stdin)) {
		if (sscanf(line, "%u %u %n", &width, &ghz, &pos) != 2 || (n = unhex(line + pos, buf, sizeof(buf))) < 0 ||
		    parse_one(width, ghz, buf, (unsigned int)n) < 0) {
			printf("bad line\n");
			continue;
		}
	}
	return 0;
}

int main(int argc, char **argv)
{
	static const u8 le[2] = { 0x34, 0x12 };
	unsigned long iters, i;

	if (argc > 1 && !strcmp(argv[1], "parse"))
		return parse_lines();
	iters = argc > 1 ? strtoul(argv[1], NULL, 0) : 20000;

	rnd_state = argc > 2 ? strtoull(argv[2], NULL, 0) : 0;

	/* shim.h reads the frame's 16-bit fields as the host stores them */
	if (shim_le16_at(le) != 0x1234) {
		fprintf(stderr, "inject_raw_test: little-endian build hosts only\n");
		return 2;
	}

	test_len_rule();
	test_fields();
	test_readers();
	test_rates();
	test_group();
	test_rts();
	test_desc();
	test_entry();
	for (i = 0; i < iters; i++)
		test_transfer();

	printf("inject_raw_test: %lu checks, %lu failures\n", t_checks, t_failures);
	return t_failures != 0;
}
