// SPDX-License-Identifier: GPL-2.0
/*
 * Tests of the station transmit-side reporting helpers: usage sta_info_test
 * Runs fixed cases, then the rate decoder over every input, the report
 * request rules over random sequences and the chain rule over each input's
 * range, each against an independent statement of the rule.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t u8;
typedef int8_t s8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int16_t s16;	/* include/cmn_info/rtw_sta_info.h */
typedef bool boolean;

#include "rtw_zero_keep.h"
#include "rtw_tx_rate_info.h"
#include "rtw_txrpt_req.h"
#include "rtw_chain_signal.h"
#include "rtw_sta_session.h"
#include "rtw_rx_bar.h"
#include "rtw_sta_flags.h"
#include "cmn_info/rtw_sta_info.h"
#include "rtw_sta_nss.h"

static unsigned long t_checks, t_failures;

#define CHECK(cond) \
	do { \
		t_checks++; \
		if (!(cond)) { \
			t_failures++; \
			if (t_failures <= 40) \
				fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond); \
		} \
	} while (0)

static bool rate_is(u8 rate, u8 rpt_bw, u8 link_bw, u8 kind, u8 mcs, u8 nss,
		    u8 bw, u8 sgi, u16 legacy)
{
	struct rtw_tx_rate_info r;

	memset(&r, 0xa5, sizeof(r));
	if (!rtw_tx_rate_decode(rate, rpt_bw, link_bw, &r))
		return false;
	return r.kind == kind && r.mcs == mcs && r.nss == nss && r.bw == bw
	       && r.sgi == sgi && r.legacy == legacy;
}

static void test_rate_fixed(void)
{
	struct rtw_tx_rate_info r;
	u8 untouched[sizeof(r)];

	/* CCK 1M and 11M, OFDM 6M and 54M: 20 MHz whatever the link is */
	CHECK(rate_is(0x00, 0xff, 2, RTW_TXR_LEGACY, 0, 1, 0, 0, 10));
	CHECK(rate_is(0x03, 0xff, 2, RTW_TXR_LEGACY, 0, 1, 0, 0, 110));
	CHECK(rate_is(0x04, 2, 2, RTW_TXR_LEGACY, 0, 1, 0, 0, 60));
	CHECK(rate_is(0x0b, 2, 2, RTW_TXR_LEGACY, 0, 1, 0, 0, 540));
	/* the short GI bit means nothing on a legacy rate */
	CHECK(rate_is(0x8b, 2, 2, RTW_TXR_LEGACY, 0, 1, 0, 0, 540));

	/* HT MCS0, MCS7, MCS15, MCS23, MCS31 */
	CHECK(rate_is(0x0c, 0xff, 1, RTW_TXR_HT, 0, 1, 1, 0, 0));
	CHECK(rate_is(0x13, 0xff, 0, RTW_TXR_HT, 7, 1, 0, 0, 0));
	CHECK(rate_is(0x9b, 0xff, 1, RTW_TXR_HT, 15, 2, 1, 1, 0));
	CHECK(rate_is(0x23, 0xff, 1, RTW_TXR_HT, 23, 3, 1, 0, 0));
	CHECK(rate_is(0x2b, 0xff, 1, RTW_TXR_HT, 31, 4, 1, 0, 0));
	/* an HT rate on an 80 MHz link is a 40 MHz frame */
	CHECK(rate_is(0x13, 0xff, 2, RTW_TXR_HT, 7, 1, 1, 0, 0));
	CHECK(rate_is(0x13, 2, 2, RTW_TXR_HT, 7, 1, 1, 0, 0));

	/* VHT 1SS MCS0, 1SS MCS9, 2SS MCS0, 3SS MCS9, 4SS MCS9 */
	CHECK(rate_is(0x2c, 0xff, 2, RTW_TXR_VHT, 0, 1, 2, 0, 0));
	CHECK(rate_is(0x35, 0xff, 2, RTW_TXR_VHT, 9, 1, 2, 0, 0));
	CHECK(rate_is(0x36, 0xff, 2, RTW_TXR_VHT, 0, 2, 2, 0, 0));
	CHECK(rate_is(0xc9, 0xff, 2, RTW_TXR_VHT, 9, 3, 2, 1, 0));
	CHECK(rate_is(0x53, 0xff, 3, RTW_TXR_VHT, 9, 4, 3, 0, 0));

	/* a reported width narrows the link's, never widens it */
	CHECK(rate_is(0x35, 0, 2, RTW_TXR_VHT, 9, 1, 0, 0, 0));
	CHECK(rate_is(0x35, 1, 2, RTW_TXR_VHT, 9, 1, 1, 0, 0));
	CHECK(rate_is(0x35, 3, 2, RTW_TXR_VHT, 9, 1, 2, 0, 0));
	CHECK(rate_is(0x35, 2, 0, RTW_TXR_VHT, 9, 1, 0, 0, 0));
	/* no reported width: 4 (80+80) and up do not count as one */
	CHECK(rate_is(0x35, 4, 2, RTW_TXR_VHT, 9, 1, 2, 0, 0));
	CHECK(rate_is(0x35, 7, 1, RTW_TXR_VHT, 9, 1, 1, 0, 0));
	/* link widths outside 20..160: 80+80 is 160, 5 and 10 MHz are 20 */
	CHECK(rate_is(0x35, 0xff, 4, RTW_TXR_VHT, 9, 1, 3, 0, 0));
	CHECK(rate_is(0x35, 0xff, 5, RTW_TXR_VHT, 9, 1, 0, 0, 0));
	CHECK(rate_is(0x35, 0xff, 6, RTW_TXR_VHT, 9, 1, 0, 0, 0));
	CHECK(rate_is(0x35, 0xff, 0xff, RTW_TXR_VHT, 9, 1, 0, 0, 0));

	/* past the last rate: refused, the output is not written */
	memset(&r, 0x5a, sizeof(r));
	memset(untouched, 0x5a, sizeof(untouched));
	CHECK(!rtw_tx_rate_decode(0x54, 0xff, 2, &r));
	CHECK(!rtw_tx_rate_decode(0x7f, 0xff, 2, &r));
	CHECK(!rtw_tx_rate_decode(0xff, 0xff, 2, &r));
	CHECK(!memcmp(&r, untouched, sizeof(r)));
}

/* every code, with and without short GI, against every width pair */
static void test_rate_all(void)
{
	static const u16 legacy[12] = { 10, 20, 55, 110, 60, 90, 120, 180, 240, 360, 480, 540 };
	unsigned int rate, rpt, link;

	for (rate = 0; rate < 256; rate++)
		for (rpt = 0; rpt < 256; rpt++)
			for (link = 0; link < 256; link++) {
				struct rtw_tx_rate_info r;
				unsigned int code = rate & 0x7f;
				unsigned int cap = link <= 3 ? link : link == 4 ? 3 : 0;
				unsigned int bw = rpt <= 3 && rpt < cap ? rpt : cap;
				bool ok;

				memset(&r, 0xa5, sizeof(r));
				ok = rtw_tx_rate_decode(rate, rpt, link, &r);
				if (code > 0x53) {
					CHECK(!ok);
					continue;
				}
				CHECK(ok);
				CHECK(r.bw <= 3 && r.bw <= cap);
				CHECK(r.nss >= 1 && r.nss <= 4);
				if (code < 12) {
					CHECK(r.kind == RTW_TXR_LEGACY);
					CHECK(r.legacy == legacy[code]);
					CHECK(r.bw == 0 && !r.sgi && !r.mcs && r.nss == 1);
				} else if (code < 0x2c) {
					CHECK(r.kind == RTW_TXR_HT);
					CHECK(r.mcs == code - 12 && r.mcs < 32);
					CHECK(r.nss == r.mcs / 8 + 1);
					CHECK(r.bw == (bw > 1 ? 1 : bw));
					CHECK(r.sgi == (rate >> 7) && !r.legacy);
				} else {
					CHECK(r.kind == RTW_TXR_VHT);
					CHECK(r.mcs == (code - 0x2c) % 10 && r.mcs <= 9);
					CHECK(r.nss == (code - 0x2c) / 10 + 1);
					CHECK(r.bw == bw);
					CHECK(r.sgi == (rate >> 7) && !r.legacy);
				}
			}
}

static bool rx_rate_is(u8 rate, u8 bw, u8 kind, u8 mcs, u8 nss, u8 out_bw,
		       u16 legacy)
{
	struct rtw_tx_rate_info r;

	memset(&r, 0xa5, sizeof(r));
	if (!rtw_rx_rate_decode(rtw_rx_rate_raw(rate, bw), &r))
		return false;
	return r.kind == kind && r.mcs == mcs && r.nss == nss && r.bw == out_bw
	       && !r.sgi && r.legacy == legacy;
}

/* does the word the receive path keeps for this pair decode to nothing, the output not written? */
static bool rx_rate_none(u8 rate, u8 bw)
{
	struct rtw_tx_rate_info r;
	u8 untouched[sizeof(r)];

	memset(&r, 0x5a, sizeof(r));
	memset(untouched, 0x5a, sizeof(untouched));
	return !rtw_rx_rate_decode(rtw_rx_rate_raw(rate, bw), &r)
	       && !memcmp(&r, untouched, sizeof(r));
}

/*
 * The word the receive path made per frame before the check of the pair
 * moved to the station dump, and its decoder, kept here as the reference:
 * the dump's answer is the same for every pair.
 */
static u16 ref_rx_rate_pack(u8 rate, u8 bw)
{
	u8 code = rate & 0x7f;

	if (code > 0x53 || bw > 4)
		return 0;
	return 0x8000 | (u16)(bw << 8) | code;
}

static bool ref_rx_rate_decode(u16 w, struct rtw_tx_rate_info *out)
{
	u8 bw = (w >> 8) & 0x7;

	if (!(w & 0x8000))
		return false;
	return rtw_tx_rate_decode(w & 0x7f, bw, bw, out);
}

/*
 * A received frame's rate and width, kept as the receive path stores them
 * and decoded as the station dump reads them.
 */
static void test_rx_rate_fixed(void)
{
	struct rtw_tx_rate_info r;
	u8 untouched[sizeof(r)];

	/* legacy rates are 20 MHz whatever the phy status said */
	CHECK(rx_rate_is(0x00, 0, RTW_TXR_LEGACY, 0, 1, 0, 10));
	CHECK(rx_rate_is(0x0b, 1, RTW_TXR_LEGACY, 0, 1, 0, 540));
	/* HT at most 40 MHz */
	CHECK(rx_rate_is(0x13, 1, RTW_TXR_HT, 7, 1, 1, 0));
	CHECK(rx_rate_is(0x1b, 2, RTW_TXR_HT, 15, 2, 1, 0));
	/* VHT at the width the frame came at */
	CHECK(rx_rate_is(0x35, 0, RTW_TXR_VHT, 9, 1, 0, 0));
	CHECK(rx_rate_is(0x35, 2, RTW_TXR_VHT, 9, 1, 2, 0));
	CHECK(rx_rate_is(0x3f, 3, RTW_TXR_VHT, 9, 2, 3, 0));
	/* 80+80 counts as 160 */
	CHECK(rx_rate_is(0x3f, 4, RTW_TXR_VHT, 9, 2, 3, 0));
	/* the receive status names no guard interval: bit 7 is not taken as one */
	CHECK(rx_rate_is(0xb5, 2, RTW_TXR_VHT, 9, 1, 2, 0));

	/* no rate, no width known (CHANNEL_WIDTH_MAX: no phy status): nothing kept */
	CHECK(rx_rate_none(0x54, 2));
	CHECK(rx_rate_none(0x7f, 0));
	CHECK(rx_rate_none(0x35, 5));
	CHECK(rx_rate_none(0x35, 7));
	CHECK(rx_rate_none(0x35, 0xff));
	/* an entry no frame was kept for (the word as the entry is made: 0) decodes to nothing, the output not written */
	memset(&r, 0x5a, sizeof(r));
	memset(untouched, 0x5a, sizeof(untouched));
	CHECK(!rtw_rx_rate_decode(0, &r));
	CHECK(!memcmp(&r, untouched, sizeof(r)));
	/* CCK 1M at 20 MHz is a rate, not the empty word */
	CHECK(rtw_rx_rate_raw(0x00, 0) != 0);
	CHECK(rx_rate_is(0x00, 0, RTW_TXR_LEGACY, 0, 1, 0, 10));
}

/*
 * Every word, whether the receive path can make it or not: it decodes to
 * nothing with the output not written, or to a rate within the tables.
 */
static void test_rx_rate_words(void)
{
	unsigned int w;

	for (w = 0; w < 0x10000; w++) {
		struct rtw_tx_rate_info r;
		u8 untouched[sizeof(r)];

		memset(&r, 0x5a, sizeof(r));
		memset(untouched, 0x5a, sizeof(untouched));
		if (!rtw_rx_rate_decode(w, &r)) {
			CHECK(!memcmp(&r, untouched, sizeof(r)));
			continue;
		}
		CHECK((w >> 8) >= 1 && (w >> 8) <= 5 && (w & 0x7f) <= 0x53);
		CHECK(r.bw <= 3 && r.nss >= 1 && r.nss <= 4 && !r.sgi);
	}
}

/* every rate code against every width: the TX decoder's answer at that width, long GI */
static void test_rx_rate_all(void)
{
	unsigned int rate, bw;

	for (rate = 0; rate < 256; rate++)
		for (bw = 0; bw < 256; bw++) {
			struct rtw_tx_rate_info got, want;
			u16 w = rtw_rx_rate_raw(rate, bw);
			bool kept = (rate & 0x7f) <= 0x53 && bw <= 4;
			bool ok, ref_ok;

			/* one store's worth: both bytes of the pair, as they came */
			CHECK((w & 0xff) == rate);
			/* the same answer as the word the receive path used to work out per frame */
			memset(&got, 0xa5, sizeof(got));
			memset(&want, 0xa5, sizeof(want));
			ok = rtw_rx_rate_decode(w, &got);
			ref_ok = ref_rx_rate_decode(ref_rx_rate_pack(rate, bw), &want);
			CHECK(ok == ref_ok);
			CHECK(!memcmp(&got, &want, sizeof(got)));

			CHECK(ok == kept);
			CHECK(rx_rate_none(rate, bw) == !kept);
			if (!kept)
				continue;
			memset(&got, 0xa5, sizeof(got));
			memset(&want, 0xa5, sizeof(want));
			CHECK(rtw_rx_rate_decode(w, &got));
			CHECK(rtw_tx_rate_decode(rate & 0x7f, bw, bw, &want));
			CHECK(!memcmp(&got, &want, sizeof(got)));
			CHECK(!got.sgi);
		}
}

/*
 * The rate source, over every input, against the order the TX descriptor
 * is filled in: fixed, else initial while the firmware does not adapt, else
 * the report.
 */
static void test_rate_source(void)
{
	unsigned int v;

	for (v = 0; v < 16; v++) {
		bool fixed = v & 1, adapts = v & 2, macid_ok = v & 4, reported = v & 8;
		u8 want = RTW_TXR_SRC_NONE;

		if (fixed)
			want = RTW_TXR_SRC_FIXED;
		else if (!adapts && macid_ok)
			want = RTW_TXR_SRC_INITIAL;
		else if (adapts && reported)
			want = RTW_TXR_SRC_REPORT;
		CHECK(rtw_tx_rate_source(fixed, adapts, macid_ok, reported) == want);
	}
	/* the four sources are told apart */
	CHECK(RTW_TXR_SRC_NONE != RTW_TXR_SRC_FIXED
	      && RTW_TXR_SRC_FIXED != RTW_TXR_SRC_INITIAL
	      && RTW_TXR_SRC_INITIAL != RTW_TXR_SRC_REPORT
	      && RTW_TXR_SRC_NONE != RTW_TXR_SRC_REPORT);
}

static void test_txrpt_fixed(void)
{
	struct rtw_txrpt_req q;
	struct rtw_txrpt_res r;

	memset(&q, 0, sizeof(q));

	/* no request open: nothing is taken, nothing completes */
	CHECK(!rtw_txrpt_on_counts(&q, 0, 5, 1));
	CHECK(!rtw_txrpt_on_retry(&q, 9));
	memset(&r, 0xa5, sizeof(r));
	CHECK(rtw_txrpt_close(&q, true, &r) == 0);
	CHECK(r.ok == 0 && r.fail == 0 && r.retry == 0);

	/* counts, then retry: the second report completes */
	rtw_txrpt_open(&q, 3);
	CHECK(!rtw_txrpt_on_counts(&q, 3, 100, 7));
	CHECK(rtw_txrpt_on_retry(&q, 42));
	CHECK(rtw_txrpt_close(&q, true, &r) == RTW_TXRPT_GOT_ALL);
	CHECK(r.ok == 100 && r.fail == 7 && r.retry == 42);

	/* retry, then counts */
	rtw_txrpt_open(&q, 3);
	CHECK(!rtw_txrpt_on_retry(&q, 1));
	CHECK(rtw_txrpt_on_counts(&q, 3, 2, 3));
	CHECK(rtw_txrpt_close(&q, true, &r) == RTW_TXRPT_GOT_ALL);
	CHECK(r.ok == 2 && r.fail == 3 && r.retry == 1);

	/* counts for another MAC ID are not this request's */
	rtw_txrpt_open(&q, 3);
	CHECK(!rtw_txrpt_on_counts(&q, 4, 1000, 1000));
	CHECK(!rtw_txrpt_on_retry(&q, 6));
	CHECK(rtw_txrpt_close(&q, true, &r) == RTW_TXRPT_GOT_RETRY);
	CHECK(r.ok == 0 && r.fail == 0 && r.retry == 6);

	/* a second report of a kind is not taken and does not complete */
	rtw_txrpt_open(&q, 0);
	CHECK(!rtw_txrpt_on_counts(&q, 0, 10, 1));
	CHECK(!rtw_txrpt_on_counts(&q, 0, 500, 500));
	CHECK(rtw_txrpt_on_retry(&q, 2));
	CHECK(!rtw_txrpt_on_retry(&q, 900));
	CHECK(rtw_txrpt_close(&q, true, &r) == RTW_TXRPT_GOT_ALL);
	CHECK(r.ok == 10 && r.fail == 1 && r.retry == 2);

	/* given up with the counts only: they are kept, the retry count is 0 */
	rtw_txrpt_open(&q, 1);
	CHECK(!rtw_txrpt_on_counts(&q, 1, 65535, 65535));
	CHECK(rtw_txrpt_close(&q, true, &r) == RTW_TXRPT_GOT_COUNTS);
	CHECK(r.ok == 65535 && r.fail == 65535 && r.retry == 0);

	/* reports that come after the close are dropped */
	CHECK(!rtw_txrpt_on_retry(&q, 77));
	CHECK(!rtw_txrpt_on_counts(&q, 1, 8, 8));
	CHECK(rtw_txrpt_close(&q, true, &r) == 0);
	CHECK(r.ok == 0 && r.fail == 0 && r.retry == 0);

	/* a new request starts empty: nothing of the last one is left */
	rtw_txrpt_open(&q, 1);
	CHECK(rtw_txrpt_close(&q, true, &r) == 0);
	CHECK(r.ok == 0 && r.fail == 0 && r.retry == 0);
	rtw_txrpt_open(&q, 2);
	CHECK(!rtw_txrpt_on_retry(&q, 5));
	rtw_txrpt_open(&q, 2);
	CHECK(!rtw_txrpt_on_counts(&q, 2, 1, 1));
	CHECK(rtw_txrpt_close(&q, true, &r) == RTW_TXRPT_GOT_COUNTS);
	CHECK(r.retry == 0);
}

/* a counts report after its request was given up, and a request not sent */
static void test_txrpt_late(void)
{
	struct rtw_txrpt_req q;
	struct rtw_txrpt_res r;
	u8 macid;

	memset(&q, 0, sizeof(q));

	/* nothing was given up: nothing is kept, nothing to take */
	CHECK(!rtw_txrpt_on_counts(&q, 3, 5, 1));
	macid = 0xee;
	CHECK(!rtw_txrpt_take_late(&q, &macid, &r) && macid == 0xee);

	/* given up without counts: the report that then comes is kept, once */
	rtw_txrpt_open(&q, 3);
	CHECK(!rtw_txrpt_on_retry(&q, 4));
	CHECK(rtw_txrpt_close(&q, true, &r) == RTW_TXRPT_GOT_RETRY);
	CHECK(!rtw_txrpt_take_late(&q, &macid, &r));
	CHECK(!rtw_txrpt_on_counts(&q, 4, 9, 9));	/* another MAC ID: not it */
	CHECK(!rtw_txrpt_take_late(&q, &macid, &r));
	CHECK(!rtw_txrpt_on_counts(&q, 3, 70, 2));
	CHECK(!rtw_txrpt_on_counts(&q, 3, 500, 500));	/* a second one: dropped */
	memset(&r, 0xa5, sizeof(r));
	CHECK(rtw_txrpt_take_late(&q, &macid, &r));
	CHECK(macid == 3 && r.ok == 70 && r.fail == 2 && r.retry == 0);
	CHECK(!rtw_txrpt_take_late(&q, &macid, &r));
	CHECK(!rtw_txrpt_on_counts(&q, 3, 1, 1));	/* no longer waited for */
	CHECK(!rtw_txrpt_take_late(&q, &macid, &r));

	/* it comes while another station's request is open: still kept */
	rtw_txrpt_open(&q, 3);
	CHECK(rtw_txrpt_close(&q, true, &r) == 0);
	rtw_txrpt_open(&q, 5);
	CHECK(!rtw_txrpt_on_counts(&q, 3, 11, 12));
	CHECK(!rtw_txrpt_on_counts(&q, 5, 21, 22));
	CHECK(rtw_txrpt_on_retry(&q, 23));
	CHECK(rtw_txrpt_close(&q, true, &r) == RTW_TXRPT_GOT_ALL);
	CHECK(r.ok == 21 && r.fail == 22 && r.retry == 23);
	CHECK(rtw_txrpt_take_late(&q, &macid, &r));
	CHECK(macid == 3 && r.ok == 11 && r.fail == 12);

	/*
	 * It comes while the same station's next request is open: that
	 * request takes it, and its own counts report is the one kept.
	 */
	rtw_txrpt_open(&q, 3);
	CHECK(rtw_txrpt_close(&q, true, &r) == 0);
	rtw_txrpt_open(&q, 3);
	CHECK(!rtw_txrpt_on_counts(&q, 3, 1, 2));
	CHECK(!rtw_txrpt_on_counts(&q, 3, 3, 4));
	CHECK(rtw_txrpt_close(&q, true, &r) == RTW_TXRPT_GOT_COUNTS);
	CHECK(r.ok == 1 && r.fail == 2);
	CHECK(rtw_txrpt_take_late(&q, &macid, &r));
	CHECK(macid == 3 && r.ok == 3 && r.fail == 4);

	/* a request that got its counts leaves nothing to wait for */
	rtw_txrpt_open(&q, 6);
	CHECK(!rtw_txrpt_on_counts(&q, 6, 1, 1));
	CHECK(rtw_txrpt_close(&q, true, &r) == RTW_TXRPT_GOT_COUNTS);
	CHECK(!rtw_txrpt_on_counts(&q, 6, 8, 8));
	CHECK(!rtw_txrpt_take_late(&q, &macid, &r));

	/*
	 * A request that was not sent: a retry report that came while it
	 * was open is not its own and is dropped, counts for its MAC ID
	 * are that station's and are kept. No report is waited for
	 * afterwards.
	 */
	rtw_txrpt_open(&q, 7);
	CHECK(!rtw_txrpt_on_retry(&q, 99));
	CHECK(rtw_txrpt_on_counts(&q, 7, 98, 97));
	memset(&r, 0xa5, sizeof(r));
	CHECK(rtw_txrpt_close(&q, false, &r) == RTW_TXRPT_GOT_COUNTS);
	CHECK(r.ok == 98 && r.fail == 97 && r.retry == 0);
	rtw_txrpt_open(&q, 7);
	CHECK(!rtw_txrpt_on_retry(&q, 99));
	memset(&r, 0xa5, sizeof(r));
	CHECK(rtw_txrpt_close(&q, false, &r) == 0);
	CHECK(r.ok == 0 && r.fail == 0 && r.retry == 0);
	rtw_txrpt_open(&q, 7);
	CHECK(rtw_txrpt_close(&q, false, &r) == 0);
	CHECK(!rtw_txrpt_on_counts(&q, 7, 5, 5));
	CHECK(!rtw_txrpt_take_late(&q, &macid, &r));
}

/* when a station is asked: over the times around every threshold */
static void test_txrpt_pacing(void)
{
	static const u32 t[] = {
		0, 1, RTW_TXRPT_SETTLE_MS - 1, RTW_TXRPT_SETTLE_MS,
		RTW_TXRPT_MIN_GAP_MS - 1, RTW_TXRPT_MIN_GAP_MS,
		RTW_TXRPT_BACKOFF_MS - 1, RTW_TXRPT_BACKOFF_MS, 0xffffffffu,
	};
	unsigned int a, b, v;

	/* the numbers the rules are stated with */
	CHECK(RTW_TXRPT_MIN_GAP_MS == 1000 && RTW_TXRPT_BACKOFF_MS == 5000);
	CHECK(RTW_TXRPT_SETTLE_MS == 250 && RTW_TXRPT_WAIT_MS == 60);

	for (a = 0; a < sizeof(t) / sizeof(t[0]); a++)
		for (b = 0; b < sizeof(t) / sizeof(t[0]); b++)
			for (v = 0; v < 32; v++) {
				bool asked = v & 1, gave_up = v & 2, poll = v & 4;
				bool settling = v & 8, dead = v & 16;
				bool want;

				if (settling && t[b] < 250)
					want = false;
				else if (!asked)
					want = true;
				else if (poll)
					want = !dead || t[a] >= 5000;
				else if (gave_up)
					want = t[a] >= 5000;
				else
					want = t[a] >= 1000;
				CHECK(rtw_txrpt_may_ask(asked, gave_up, dead, poll,
							t[a], settling, t[b]) == want);
			}

	/* a request that was not sent is not waited for */
	CHECK(rtw_txrpt_wait_ms(true) == 60);
	CHECK(rtw_txrpt_wait_ms(false) == 0);
}

/* what follows from a closed request, over every input */
static void test_txrpt_outcome(void)
{
	unsigned int sent, got;

	for (sent = 0; sent < 2; sent++)
		for (got = 0; got < 4; got++) {
			u8 out = rtw_txrpt_outcome(sent, (u8)got);
			bool all = got == RTW_TXRPT_GOT_ALL;

			/* counted only if it was sent and a report is missing */
			CHECK(!!(out & RTW_TXRPT_O_TIMEOUT) == (sent && !all));
			/* backed off whenever it was not answered in full */
			CHECK(!!(out & RTW_TXRPT_O_BACKOFF) == !all);
			/* the device settles only while a retry report is out */
			CHECK(!!(out & RTW_TXRPT_O_SETTLE)
			      == (sent && !(got & RTW_TXRPT_GOT_RETRY)));
			/* no sign of the firmware: not sent, or nothing came */
			CHECK(!!(out & RTW_TXRPT_O_DEAD) == (!all && (!sent || !got)));
			CHECK(!(out & ~(RTW_TXRPT_O_TIMEOUT | RTW_TXRPT_O_BACKOFF
					| RTW_TXRPT_O_SETTLE | RTW_TXRPT_O_DEAD)));
		}
	CHECK(RTW_TXRPT_O_TIMEOUT != RTW_TXRPT_O_BACKOFF
	      && RTW_TXRPT_O_BACKOFF != RTW_TXRPT_O_SETTLE
	      && RTW_TXRPT_O_TIMEOUT != RTW_TXRPT_O_SETTLE);
	CHECK(RTW_TXRPT_O_DEAD == 0x08);
}

/* the station re-check and which totals are valid */
static void test_txrpt_sta(void)
{
	unsigned int v, got;

	for (v = 0; v < 8; v++) {
		bool same_entry = v & 1, same_macid = v & 2, same_epoch = v & 4;

		CHECK(rtw_txrpt_same_sta(same_entry, 7, same_macid ? 7 : 8,
					 100, same_epoch ? 100 : 101)
		      == (same_entry && same_macid && same_epoch));
	}
	CHECK(rtw_txrpt_same_sta(true, 0, 0, 0xffffffffu, 0xffffffffu));
	CHECK(!rtw_txrpt_same_sta(true, 0, 0, 0xffffffffu, 0));

	for (v = 0; v < 4; v++)
		for (got = 0; got < 4; got++)
			CHECK(rtw_txrpt_valid((u8)v, (u8)got) == (v | got));
	/* the counts alone do not make the retry total valid, nor the reverse */
	CHECK(!(rtw_txrpt_valid(0, RTW_TXRPT_GOT_COUNTS) & RTW_TXRPT_GOT_RETRY));
	CHECK(!(rtw_txrpt_valid(0, RTW_TXRPT_GOT_RETRY) & RTW_TXRPT_GOT_COUNTS));
	CHECK(rtw_txrpt_valid(0, 0) == 0);
}

/*
 * The driver's own round. The period must keep every 16-bit count below
 * its limit at the densest traffic the air can carry; the derivation is
 * redone here in integers from the numbers the header gives.
 */
static void test_txrpt_poll(void)
{
	/* one A-MPDU exchange in units of 0.1 us */
	const u32 bits = 64 * 64 * 8;			/* 64 MPDUs of 64 bytes */
	const u32 sym_bits = 6240;			/* 1733.3 Mbit/s x 3.6 us */
	const u32 syms = (bits + sym_bits - 1) / sym_bits;
	const u32 exch = syms * 36 + 520 + 160 + 320 + 160;
	/* MPDUs the air carries in one period, at the bound */
	const u64 air = (u64)RTW_TXRPT_POLL_MS * 10000 * 64 / exch;
	const u64 L = RTW_TXRPT_POLL_FRAMES;
	u32 ms, frames, retry;

	CHECK(syms == 6 && exch == 1376);
	/* the header's figure for one period covers the bound */
	CHECK(air <= RTW_TXRPT_POLL_AIR && air + 2 > RTW_TXRPT_POLL_AIR);
	/* frames: one short of the limit at a look, and a period of the densest traffic before the request */
	CHECK(L - 1 + RTW_TXRPT_POLL_AIR <= 65535);
	/* and the margin is what the header says: 105 ms from look to request, not 106 */
	CHECK(L - 1 + (u64)105 * 10000 * 64 / exch <= 65535);
	CHECK(L - 1 + (u64)106 * 10000 * 64 / exch > 65535);
	CHECK(RTW_TXRPT_POLL_ROOM == 65535 - RTW_TXRPT_POLL_AIR && L <= RTW_TXRPT_POLL_ROOM);

	/* a station is asked once it handed the limit over since its last request, not before */
	CHECK(!rtw_txrpt_poll_due(0, 0, (u32)L));
	CHECK(!rtw_txrpt_poll_due(L - 1, 0, (u32)L));
	CHECK(rtw_txrpt_poll_due(L, 0, (u32)L));
	CHECK(!rtw_txrpt_poll_due(123456789012ULL + L - 1, 123456789012ULL, (u32)L));
	CHECK(rtw_txrpt_poll_due(123456789012ULL + L, 123456789012ULL, (u32)L));
	CHECK(!rtw_txrpt_poll_due((1ULL << 32) + 5, 1ULL << 32, (u32)L));	/* not only the low half */
	CHECK(rtw_txrpt_poll_due(1ULL << 32, 0, (u32)L));
	CHECK(rtw_txrpt_poll_due(0, 5, (u32)L));		/* statistics started again */
	/* a limit of 1 is the rule the round had: any frame, and none on an idle link */
	CHECK(rtw_txrpt_poll_due(8, 7, 1) && !rtw_txrpt_poll_due(7, 7, 1));

	/* the limit: full without retransmissions, never 0, never above the full one */
	CHECK(rtw_txrpt_poll_limit(0, 0) == L && rtw_txrpt_poll_limit(50000, 0) == L);
	CHECK(rtw_txrpt_poll_limit(1000, 100) == L);	/* one frame in ten retransmitted */
	CHECK(rtw_txrpt_poll_limit(0, 9) == 1);		/* retransmissions and nothing delivered */
	CHECK(rtw_txrpt_poll_limit(1, 65535) == 1);
	CHECK(rtw_txrpt_poll_limit(65535, 65535) == RTW_TXRPT_POLL_ROOM / 2);
	/* counts no 16-bit report can bring are cut, not multiplied into a wrapped product */
	CHECK(rtw_txrpt_poll_limit(0xffffffffu, 65535) == L);
	CHECK(rtw_txrpt_poll_limit(0xffffffffu, 0xffffffffu) == L);
	CHECK(rtw_txrpt_poll_limit(0x10000u, 0xffffffffu) == RTW_TXRPT_POLL_ROOM / 2);
	CHECK(rtw_txrpt_poll_limit(226000, 65535) == L);	/* 19023 x 226000 does not fit 32 bits */
	CHECK(rtw_txrpt_poll_limit(300000, 30000) == L);
	for (frames = 0; frames <= 131070; frames += 331)
		for (retry = 0; retry <= 65535; retry += 97) {
			u32 lim = rtw_txrpt_poll_limit(frames, retry);

			CHECK(lim >= 1 && lim <= L);
			/* more retransmissions never raise it */
			CHECK(rtw_txrpt_poll_limit(frames, retry + 1) <= lim);
			/*
			 * At twice the retry rate of the last answer the
			 * retransmissions of the frames before the look that
			 * asks leave room for a period of the densest traffic.
			 * A limit of 1 asks at every look: nothing to prove.
			 */
			if (lim > 1 && frames)
				CHECK((u64)(lim - 1) * 2 * retry / frames + RTW_TXRPT_POLL_AIR <= 65535);
			/* and the limit is not lower than that needs */
			if (lim < L && frames)
				CHECK((u64)(lim + 1) * 2 * retry > (u64)RTW_TXRPT_POLL_ROOM * frames);
		}

	/* rounds start one period apart, never closer than the minimum pause */
	for (ms = 0; ms <= 3 * RTW_TXRPT_POLL_MS; ms++) {
		u32 d = rtw_txrpt_poll_delay_ms(ms);

		CHECK(d >= RTW_TXRPT_POLL_MIN_MS && d <= RTW_TXRPT_POLL_MS);
		if (ms + RTW_TXRPT_POLL_MIN_MS <= RTW_TXRPT_POLL_MS)
			CHECK(ms + d == RTW_TXRPT_POLL_MS);
		else
			CHECK(d == RTW_TXRPT_POLL_MIN_MS);
	}
	CHECK(rtw_txrpt_poll_delay_ms(0xffffffffu) == RTW_TXRPT_POLL_MIN_MS);
	CHECK(RTW_TXRPT_POLL_MIN_MS > 0 && RTW_TXRPT_POLL_MIN_MS < RTW_TXRPT_POLL_MS);
}

static u64 rnd_state = 0x9e3779b97f4a7c15ULL;

static u32 rnd(void)
{
	rnd_state = rnd_state * 6364136223846793005ULL + 1442695040888963407ULL;
	return (u32)(rnd_state >> 33);
}

/*
 * Random open / report / close sequences against a model that keeps, per
 * request, the first report of each kind that is addressed to it, no retry
 * report for a request that was not sent, and aside the one counts report that
 * comes for the last request closed without one. What the closes and the
 * late reports return must add up to exactly what the model took.
 */
static void test_txrpt_random(unsigned int rounds)
{
	struct rtw_txrpt_req q;
	struct rtw_txrpt_res r;
	bool m_open = false, m_counts = false, m_retry = false, done, sent;
	bool m_lwait = false, m_lhave = false;
	u8 m_macid = 0, m_last = 0, m_lmacid = 0, got, want, lm;
	u16 m_ok = 0, m_fail = 0, m_rty = 0, m_lok = 0, m_lfail = 0;
	u64 sum = 0, m_sum = 0, late = 0;

	memset(&q, 0, sizeof(q));
	while (rounds--) {
		u8 macid = rnd() % 3;
		u16 a = (u16)rnd(), b = (u16)rnd();

		switch (rnd() % 5) {
		case 0:
			rtw_txrpt_open(&q, macid);
			m_open = true;
			m_counts = m_retry = false;
			m_macid = m_last = macid;
			break;
		case 1:
			done = rtw_txrpt_on_counts(&q, macid, a, b);
			if (m_open && !m_counts && macid == m_macid) {
				m_counts = true;
				m_ok = a;
				m_fail = b;
				CHECK(done == m_retry);
			} else {
				CHECK(!done);
				if (m_lwait && !m_lhave && macid == m_lmacid) {
					m_lhave = true;
					m_lok = a;
					m_lfail = b;
				}
			}
			break;
		case 2:
			done = rtw_txrpt_on_retry(&q, a);
			if (m_open && !m_retry) {
				m_retry = true;
				m_rty = a;
				CHECK(done == m_counts);
			} else {
				CHECK(!done);
			}
			break;
		case 3:
			memset(&r, 0xa5, sizeof(r));
			lm = 0xee;
			if (rtw_txrpt_take_late(&q, &lm, &r)) {
				CHECK(m_lhave && lm == m_lmacid);
				CHECK(r.ok == m_lok && r.fail == m_lfail && r.retry == 0);
				sum += (u64)r.ok + r.fail;
				m_sum += (u64)m_lok + m_lfail;
				late++;
			} else {
				CHECK(!m_lhave && lm == 0xee);
			}
			m_lhave = false;
			if (lm != 0xee)
				m_lwait = false;
			break;
		default:
			sent = rnd() % 4 != 0;
			memset(&r, 0xa5, sizeof(r));
			got = rtw_txrpt_close(&q, sent, &r);
			want = (m_open && m_counts ? RTW_TXRPT_GOT_COUNTS : 0)
			       | (m_open && m_retry ? RTW_TXRPT_GOT_RETRY : 0);
			if (!sent)
				want &= RTW_TXRPT_GOT_COUNTS;
			CHECK(got == want);
			if (want & RTW_TXRPT_GOT_COUNTS) {
				CHECK(r.ok == m_ok && r.fail == m_fail);
				m_sum += (u64)m_ok + m_fail;
			} else {
				CHECK(r.ok == 0 && r.fail == 0);
			}
			if (want & RTW_TXRPT_GOT_RETRY) {
				CHECK(r.retry == m_rty);
				m_sum += m_rty;
			} else {
				CHECK(r.retry == 0);
			}
			sum += (u64)r.ok + r.fail + r.retry;
			/*
			 * Closing with no request open names the MAC ID of
			 * the last one opened: the caller always opens first.
			 */
			if (sent && !(want & RTW_TXRPT_GOT_COUNTS) && !m_lhave) {
				m_lwait = true;
				m_lmacid = m_last;
			}
			m_open = m_counts = m_retry = false;
			break;
		}
	}
	CHECK(sum == m_sum);
	CHECK(late > 100);	/* the path was walked */
}

/* a reader that finds the request lock taken waits for it only to ask */
static void test_txrpt_reader_waits(void)
{
	CHECK(rtw_txrpt_reader_waits(true, true));
	CHECK(!rtw_txrpt_reader_waits(true, false));
	CHECK(!rtw_txrpt_reader_waits(false, true));
	CHECK(!rtw_txrpt_reader_waits(false, false));
}

/*
 * Readers against the driver's round, in a model of rtw_sta_tx_report()
 * over a table of @n stations (milliseconds from 0). Every request takes
 * @answer_ms (at most RTW_TXRPT_WAIT_MS, the slowest answer that still
 * brings both reports). The round asks about station 0 every @round_every
 * ms (0: never), as a station due by its frames, and holds the request lock
 * meanwhile. A reader queries the stations one after the other, back to
 * back, and pauses @pause_ms after each pass (0: a dump in a loop). A
 * reader that finds the lock free decides at once; one that finds it taken
 * waits for it if rtw_txrpt_reader_waits() says so, and then decides with
 * the lock held; otherwise it reads the kept totals. The station's own
 * rules (rtw_txrpt_may_ask()) are the driver's.
 */
#define RW_MAX 31

struct rw_out {
	u32 calls;
	u32 asks;		/* requests the reader handed over */
	u32 kept;		/* reads of the kept totals without waiting for the lock */
	u32 in_gap_slept_ms;	/* slept by calls for a station they could not ask */
	u32 waited_then_kept;	/* waited to ask, and the holder had just asked about it */
	bool asked_iff_may;	/* every call asked exactly when the station's rules let it */
};

/* a request of the round's counts once it closed */
static void rw_round_closed(bool *asked, u32 *t_ask, u32 *round_close, u32 now)
{
	if (*round_close && *round_close <= now) {
		asked[0] = true;
		t_ask[0] = *round_close;
		*round_close = 0;
	}
}

static struct rw_out txrpt_readers(u32 n, u32 seconds, u32 round_every, u32 answer_ms,
	u32 pause_ms)
{
	u32 t_ask[RW_MAX];
	bool asked[RW_MAX];
	u32 t = 0, end = seconds * 1000, busy_until = 0, next_round = round_every;
	u32 i = 0, round_close = 0;
	struct rw_out o;

	memset(t_ask, 0, sizeof(t_ask));
	memset(asked, 0, sizeof(asked));
	memset(&o, 0, sizeof(o));
	o.asked_iff_may = true;
	while (t < end) {
		u32 start = t;
		bool may;

		/* the round's requests up to now */
		while (round_every && next_round <= t) {
			rw_round_closed(asked, t_ask, &round_close, next_round);
			if (next_round >= busy_until) {
				busy_until = next_round + answer_ms;
				round_close = busy_until;
			}
			next_round += round_every;
		}
		rw_round_closed(asked, t_ask, &round_close, t);

		o.calls++;
		may = rtw_txrpt_may_ask(asked[i], false, false, false, t - t_ask[i], false, 0);
		if (busy_until > t) {
			if (!rtw_txrpt_reader_waits(true, may)) {
				/* the kept totals, at once */
				if (may)
					o.asked_iff_may = false;
				o.kept++;
				goto next;
			}
			t = busy_until;
			if (!may)
				o.in_gap_slept_ms += t - start;
			/* the decision again, with the lock: the holder's request has closed */
			rw_round_closed(asked, t_ask, &round_close, t);
			if (may && !rtw_txrpt_may_ask(asked[i], false, false, false,
						      t - t_ask[i], false, 0))
				o.waited_then_kept++;
			may = rtw_txrpt_may_ask(asked[i], false, false, false, t - t_ask[i], false, 0);
		}
		if (may) {
			t += answer_ms;
			asked[i] = true;
			t_ask[i] = t;
			busy_until = t;
			o.asks++;
		} else if (!asked[i] || t - t_ask[i] >= RTW_TXRPT_MIN_GAP_MS) {
			o.asked_iff_may = false;
		}
next:
		if (++i == n) {
			i = 0;
			t += pause_ms;
		}
		t++;
	}
	return o;
}

static void test_txrpt_reader_load(void)
{
	static const u32 answer[] = { 2, 20, RTW_TXRPT_WAIT_MS };
	struct rw_out o;
	u32 a;

	for (a = 0; a < sizeof(answer) / sizeof(answer[0]); a++) {
		/*
		 * A dump of a full table in a loop beside the round: no call
		 * sleeps for a station it may not ask, and every call asks
		 * exactly when the station's own rules let it.
		 */
		o = txrpt_readers(RW_MAX, 30, RTW_TXRPT_POLL_MS, answer[a], 0);
		CHECK(o.in_gap_slept_ms == 0);
		CHECK(o.asked_iff_may && o.asks > 0);
		o = txrpt_readers(RW_MAX, 30, 700, answer[a], 0);
		CHECK(o.in_gap_slept_ms == 0);
		CHECK(o.asked_iff_may);

		/*
		 * One station asked alone: with nobody else in a request it is
		 * asked exactly when its own rules let it, as before; beside the
		 * round too. A reader that may ask waits for the round's request
		 * in flight, as before, and when that request was about its own
		 * station reads the totals it brought (a round slower than the
		 * station's second walks that path).
		 */
		o = txrpt_readers(1, 20, 0, answer[a], 0);
		CHECK(o.asked_iff_may && o.asks >= 19 && o.kept == 0);
		o = txrpt_readers(1, 20, 700, answer[a], 0);
		CHECK(o.asked_iff_may && o.in_gap_slept_ms == 0);
		o = txrpt_readers(1, 60, 1500, answer[a], 700);
		CHECK(o.asked_iff_may && o.in_gap_slept_ms == 0);
	}
	/* the paths the checks above rest on were walked */
	o = txrpt_readers(RW_MAX, 30, RTW_TXRPT_POLL_MS, 2, 0);
	CHECK(o.calls > 10000 && o.asks > 800 && o.kept > 100);
	o = txrpt_readers(1, 60, 1500, RTW_TXRPT_WAIT_MS, 700);
	CHECK(o.waited_then_kept > 0);
}

static void test_chain_fixed(void)
{
	const s8 pwr[4] = { -40, -55, -70, -90 };
	const s8 edge[4] = { -110, -109, -1, 0 };
	const s8 pos[4] = { 5, 127, -128, -111 };
	s8 out[4];

	/* an OFDM frame, all four paths on */
	memset(out, 1, sizeof(out));
	CHECK(rtw_chain_signal_pick(0x04, 0x0f, pwr, out) == 0x0f);
	CHECK(!memcmp(out, pwr, 4));

	/* CCK: one combined value, nothing per path; the output is not written */
	memset(out, 1, sizeof(out));
	CHECK(rtw_chain_signal_pick(0x00, 0x0f, pwr, out) == 0);
	CHECK(rtw_chain_signal_pick(0x03, 0x0f, pwr, out) == 0);
	CHECK(out[0] == 1 && out[1] == 1 && out[2] == 1 && out[3] == 1);

	/* a path that is off is not reported, its slot is left alone */
	memset(out, 1, sizeof(out));
	CHECK(rtw_chain_signal_pick(0x2c, 0x05, pwr, out) == 0x05);
	CHECK(out[0] == -40 && out[1] == 1 && out[2] == -70 && out[3] == 1);

	/* the bottom of the scale and no attenuation at all are not values */
	memset(out, 1, sizeof(out));
	CHECK(rtw_chain_signal_pick(0x0c, 0x0f, edge, out) == 0x06);
	CHECK(out[0] == 1 && out[1] == -109 && out[2] == -1 && out[3] == 1);
	memset(out, 1, sizeof(out));
	CHECK(rtw_chain_signal_pick(0x0c, 0x0f, pos, out) == 0);
	CHECK(out[0] == 1 && out[1] == 1 && out[2] == 1 && out[3] == 1);

	/* path bits past the fourth do not exist */
	CHECK(rtw_chain_signal_pick(0x0c, 0xf0, pwr, out) == 0);
}

/* every rate and path mask, with every power of one path, the others fixed */
static void test_chain_all(void)
{
	unsigned int rate, paths, p, v;

	for (rate = 0; rate < 256; rate++)
		for (paths = 0; paths < 256; paths++)
			for (p = 0; p < 4; p++)
				for (v = 0; v < 256; v++) {
					s8 pwr[4] = { -50, -50, -50, -50 };
					s8 out[4] = { 1, 1, 1, 1 };
					u8 mask, want = 0;
					unsigned int i;

					pwr[p] = (s8)v;
					mask = rtw_chain_signal_pick(rate, paths, pwr, out);
					for (i = 0; i < 4; i++)
						if (rate > 3 && (paths & (1u << i))
						    && pwr[i] > -110 && pwr[i] < 0)
							want |= 1u << i;
					CHECK(mask == want);
					for (i = 0; i < 4; i++)
						CHECK(out[i] == ((want & (1u << i)) ? pwr[i] : 1));
				}
}

/*
 * The session number of a station entry, against a model that numbers every
 * hand-out, give-back and re-association of the entry and remembers whether
 * the entry is a station's.
 */
/*
 * rtw_zero_keep() against a byte map: a byte is kept if any entry covers it
 * and zeroed if none does. The object is a heap block of exactly its size,
 * so a write outside it is a sanitizer report.
 */
#define ZK_MAX 80

static void zero_keep_case(size_t size, const struct rtw_zero_keep *tab, int n)
{
	struct rtw_zero_keep keep[ZK_MAX];
	u8 *obj = malloc(size), *kept = calloc(size, 1);
	unsigned long bad = 0;
	size_t b;
	int i;

	if (!obj || !kept || n > ZK_MAX)
		abort();
	for (i = 0; i < n; i++)
		for (b = tab[i].off; b < (u64)tab[i].off + tab[i].len && b < size; b++)
			kept[b] = 1;
	memset(obj, 0xa5, size);
	memcpy(keep, tab, (size_t)n * sizeof(*tab));
	rtw_zero_keep(obj, size, keep, n);
	for (b = 0; b < size; b++)
		if (obj[b] != (kept[b] ? 0xa5 : 0))
			bad++;
	CHECK(bad == 0);
	free(obj);
	free(kept);
}

static void test_zero_keep_fixed(void)
{
	/*
	 * A station entry as a 32-bit kernel for one CPU lays it out (a
	 * spinlock has no size there), in the order rtw_stainfo_zero() lists
	 * it: each reorder queue's lock sits at its timer's offset and is
	 * listed after it, and so does the TX queue's lock after the work.
	 */
	struct rtw_zero_keep up[ZK_MAX];
	const struct rtw_zero_keep member_then_empty[] = { { 8, 4 }, { 8, 0 } };
	const struct rtw_zero_keep empty_then_member[] = { { 8, 0 }, { 8, 4 } };
	const struct rtw_zero_keep twice[] = { { 8, 4 }, { 8, 4 } };
	const struct rtw_zero_keep inside[] = { { 4, 12 }, { 8, 2 }, { 20, 4 } };
	const struct rtw_zero_keep overlap[] = { { 4, 8 }, { 8, 8 }, { 20, 4 } };
	const struct rtw_zero_keep unsorted[] = { { 20, 4 }, { 0, 4 }, { 28, 4 }, { 8, 4 } };
	const struct rtw_zero_keep ends[] = { { 0, 4 }, { 28, 4 } };
	const struct rtw_zero_keep empty_ends[] = { { 0, 0 }, { 32, 0 }, { 16, 0 } };
	const struct rtw_zero_keep all[] = { { 0, 32 } };
	const struct rtw_zero_keep past_end[] = { { 30, 8 }, { 8, 4 } };
	const struct rtw_zero_keep beyond[] = { { 40, 4 }, { 8, 4 } };
	const struct rtw_zero_keep huge[] = { { 8, 0xffffffff }, { 0xffffffff, 0xffffffff } };
	static const u32 locks[] = { 0, 384, 3348, 3368, 120, 224, 144, 164, 184, 204, 260, 272 };
	unsigned int i;
	int n = 0;

	up[n++] = (struct rtw_zero_keep){ 16, 4 };
	up[n++] = (struct rtw_zero_keep){ 1824, 4 };
	up[n++] = (struct rtw_zero_keep){ 1828, 28 };
	up[n++] = (struct rtw_zero_keep){ 648, 28 };
	for (i = 0; i < 16; i++) {
		up[n++] = (struct rtw_zero_keep){ 1860 + 56 * i, 4 };
		up[n++] = (struct rtw_zero_keep){ 1880 + 56 * i, 28 };
		up[n++] = (struct rtw_zero_keep){ 1880 + 56 * i, 0 };
	}
	up[n++] = (struct rtw_zero_keep){ 3368, 16 };
	for (i = 0; i < sizeof(locks) / sizeof(locks[0]); i++)
		up[n++] = (struct rtw_zero_keep){ locks[i], 0 };
	zero_keep_case(3384, up, n);

	zero_keep_case(32, all, 0);
	zero_keep_case(32, member_then_empty, 2);
	zero_keep_case(32, empty_then_member, 2);
	zero_keep_case(32, twice, 2);
	zero_keep_case(32, inside, 3);
	zero_keep_case(32, overlap, 3);
	zero_keep_case(32, unsorted, 4);
	zero_keep_case(32, ends, 2);
	zero_keep_case(32, empty_ends, 3);
	zero_keep_case(32, all, 1);
	zero_keep_case(32, past_end, 2);
	zero_keep_case(32, beyond, 2);
	zero_keep_case(32, huge, 2);
}

/* random lists: members of no size, shared offsets, nesting, entries past the end, any order */
static void test_zero_keep_random(unsigned long rounds)
{
	struct rtw_zero_keep tab[ZK_MAX];
	unsigned long r;

	srand(7);
	for (r = 0; r < rounds; r++) {
		size_t size = 1 + (size_t)(rand() % 256);
		int n = rand() % (ZK_MAX + 1), i;

		for (i = 0; i < n; i++) {
			tab[i].off = (u32)rand() % (u32)(size + 8);
			tab[i].len = (rand() % 3) ? (u32)rand() % 24 : 0;
			if (i && !(rand() % 4))
				tab[i].off = tab[i - 1].off;
		}
		zero_keep_case(size, tab, n);
	}
}

static void test_session_fixed(void)
{
	CHECK(rtw_sta_session_begin(0) == 1);
	CHECK(rtw_sta_session_end(1) == 2);
	CHECK(rtw_sta_session_begin(2) == 3);
	/* associating again in the entry: the old session ends and a new one begins */
	CHECK(rtw_sta_session_begin(3) == 5);
	/* a free entry given back again stays free */
	CHECK(rtw_sta_session_end(2) == 2);
	CHECK(!rtw_sta_session_live(0));
	CHECK(rtw_sta_session_live(1));
	CHECK(rtw_sta_session_same(5, 5));
	CHECK(!rtw_sta_session_same(5, 3));
	/* recorded from a free entry: never the same, even if nothing moved */
	CHECK(!rtw_sta_session_same(4, 4));
	/* the number wraps without losing its meaning */
	CHECK(rtw_sta_session_begin(0xfffffffeu) == 0xffffffffu);
	CHECK(rtw_sta_session_end(0xffffffffu) == 0);
	CHECK(rtw_sta_session_begin(0xffffffffu) == 1);
}

static void test_session_random(unsigned long rounds)
{
	u32 s = 0, rec = 0;
	unsigned long m_epoch = 0, m_rec_epoch = 0;
	bool m_live = false, m_rec_live = false, recorded = false;
	unsigned long i, sames = 0, others = 0;

	srand(7);
	for (i = 0; i < rounds; i++) {
		switch (rand() % 5) {
		case 0:	/* handed out */
			if (!m_live) {
				s = rtw_sta_session_begin(s);
				m_live = true;
				m_epoch++;
			}
			break;
		case 1:	/* given back, also when it already is */
			s = rtw_sta_session_end(s);
			if (m_live) {
				m_live = false;
				m_epoch++;
			}
			break;
		case 2:	/* associates again in place */
			if (m_live) {
				s = rtw_sta_session_begin(s);
				m_epoch++;
			}
			break;
		case 3:	/* a holder records */
			rec = s;
			m_rec_epoch = m_epoch;
			m_rec_live = m_live;
			recorded = true;
			break;
		default: /* the holder acts */
			if (recorded) {
				bool want = m_rec_live && m_rec_epoch == m_epoch;

				CHECK(!!rtw_sta_session_same(s, rec) == want);
				if (want)
					sames++;
				else
					others++;
			}
			break;
		}
		CHECK(!!rtw_sta_session_live(s) == m_live);
	}
	/* both answers were asked for */
	CHECK(sames > rounds / 100 && others > rounds / 100);
}

/*
 * The session numbers of a pool, as the driver hands them out
 * (core/rtw_sta_mgt.c): entries come off the head of a free list and go back
 * to its tail, so a station that leaves and comes back lands in the NEXT
 * entry. A holder records the number of one association and later compares
 * it with whatever entry the address leads to then (set_stakey_hdl(),
 * rtw_tx_key_in_hw()): the number must be the same only for that entry and
 * that association, never for another entry's association. The model numbers
 * every association of the pool once.
 */
#define POOL_N 4

static u32 session_handout(u32 *pool_last)
{
	return rtw_sta_session_issue(pool_last);
}

static void test_session_pool(unsigned long rounds)
{
	u32 sess[POOL_N] = { 0 }, pool_last = 0, rec = 0;
	unsigned long assoc[POOL_N] = { 0 }, m_next = 0, m_rec = 0;
	int fifo[POOL_N], head = 0, nfree = POOL_N, i, rec_e = -1;
	unsigned long r, sames = 0, others = 0;

	for (i = 0; i < POOL_N; i++)
		fifo[i] = i;
	srand(11);
	for (r = 0; r < rounds; r++) {
		int e = rand() % POOL_N;

		switch (rand() % 5) {
		case 0:	/* the head of the free list is handed out */
			if (nfree) {
				e = fifo[head];
				head = (head + 1) % POOL_N;
				nfree--;
				sess[e] = session_handout(&pool_last);
				assoc[e] = ++m_next;
			}
			break;
		case 1:	/* an entry in use is given back, to the tail */
			if (assoc[e]) {
				sess[e] = rtw_sta_session_end(sess[e]);
				assoc[e] = 0;
				fifo[(head + nfree) % POOL_N] = e;
				nfree++;
			}
			break;
		case 2:	/* associates again in place (rtw_sta_session_restart()), or its key is forgotten
			 * (rtw_sta_pairwise_key_forget(): ended, then begun again) */
			if (assoc[e]) {
				if (rand() & 1)
					sess[e] = rtw_sta_session_end(sess[e]);
				sess[e] = session_handout(&pool_last);
				assoc[e] = ++m_next;
			}
			break;
		case 3:	/* a holder records an association */
			if (assoc[e]) {
				rec = sess[e];
				m_rec = assoc[e];
				rec_e = e;
			}
			break;
		default: /* the holder compares, against every entry the address could lead to now */
			if (rec_e < 0)
				break;
			for (i = 0; i < POOL_N; i++) {
				bool want = assoc[i] && assoc[i] == m_rec;

				CHECK(!!rtw_sta_session_same(sess[i], rec) == want);
				if (want)
					sames++;
				else if (assoc[i])
					others++;
			}
			break;
		}
	}
	/* both answers were asked for */
	CHECK(sames > rounds / 100 && others > rounds / 100);
}

/* the leave-and-come-back of the C-1 finding: the next entry gets another number than the one recorded */
static void test_session_pool_fixed(void)
{
	u32 pool_last = 0, e1, e2, rec;

	e1 = session_handout(&pool_last);	/* station S in entry 1 */
	rec = e1;				/* a set-key command recorded for it */
	e1 = rtw_sta_session_end(e1);		/* S leaves: entry 1 goes to the tail */
	e2 = session_handout(&pool_last);	/* S authenticates again: entry 2, the head */
	CHECK(!rtw_sta_session_same(e2, rec));
	CHECK(!rtw_sta_session_same(e1, rec));
	CHECK(rtw_sta_session_live(e2));
	/* the counter goes round past 2^32 to 1, never to an even number or 0 */
	pool_last = 0xffffffffu;
	CHECK(session_handout(&pool_last) == 1);
	pool_last = 0xfffffffdu;
	CHECK(session_handout(&pool_last) == 0xffffffffu);
}

/*
 * A request that took a station's pairwise key away ("none") is done once
 * its set-key command was made, or once the association it was made for is
 * over: the key went with it. It is not done, and is asked again, only when
 * the command was not made for an association that still stands: then the
 * key is still in the CAM.
 */
static void test_key_removal(void)
{
	/* the command was made: done, whatever the association does after */
	CHECK(rtw_sta_key_removal_done(1, 1));
	CHECK(rtw_sta_key_removal_done(1, 0));
	/* not made, the association is over: done, not "try again" */
	CHECK(rtw_sta_key_removal_done(0, 0));
	/* not made, the association stands: the key is still in the CAM */
	CHECK(!rtw_sta_key_removal_done(0, 1));
}

/*
 * A Block Ack Request moves the reorder window only forward, by less than
 * half the sequence space, on a TID whose session is on and whose window a
 * frame has placed: every start and request number, against the distance
 * worked out in plain integers.
 */
static void test_bar(void)
{
	int win, ssn, moved = 0, kept = 0;

	/* reordering off: the window is not touched, whatever the number */
	CHECK(!rtw_rx_bar_moves_window(0, 100, 101));
	/* no frame has placed the window yet */
	CHECK(!rtw_rx_bar_moves_window(1, 0xffff, 5));
	/* forward, and across the wrap */
	CHECK(rtw_rx_bar_moves_window(1, 100, 101));
	CHECK(rtw_rx_bar_moves_window(1, 4095, 0));
	CHECK(rtw_rx_bar_moves_window(1, 4000, 1950));
	/* the start itself, behind it, and half the space ahead */
	CHECK(!rtw_rx_bar_moves_window(1, 100, 100));
	CHECK(!rtw_rx_bar_moves_window(1, 100, 99));
	CHECK(rtw_rx_bar_moves_window(1, 100, 100 + 2047));
	CHECK(!rtw_rx_bar_moves_window(1, 100, 100 + 2048));
	CHECK(!rtw_rx_bar_moves_window(1, 0, 4095));

	for (win = 0; win < 4096; win++)
		for (ssn = 0; ssn < 4096; ssn++) {
			int d = (ssn - win + 4096) % 4096;
			bool want = d >= 1 && d <= 2047;

			CHECK(!!rtw_rx_bar_moves_window(1, (u16)win, (u16)ssn) == want);
			CHECK(!rtw_rx_bar_moves_window(0, (u16)win, (u16)ssn));
			if (want)
				moved++;
			else
				kept++;
		}
	CHECK(moved == 4096 * 2047 && kept == 4096 * 2049);
	for (ssn = 0; ssn < 4096; ssn++)
		CHECK(!rtw_rx_bar_moves_window(1, 0xffff, (u16)ssn));
}

/*
 * How far a request may move the window: no further than the number after
 * the highest one a frame has entered the window with (the reach). The
 * reach, and every distance, worked out in plain integers from the start.
 */
static int fwd(int from, int to)
{
	return ((to - from) % 4096 + 4096) % 4096;
}

static void test_bar_reach(void)
{
	int win, r, d, seq, ssn;

	/* a frame let in at seq raises the reach to seq + 1, never lowers it */
	for (win = 0; win < 4096; win += 37)
		for (r = 0; r <= 64; r++)
			for (d = 0; d <= 64; d++) {
				int reach = (win + r) % 4096;
				int want = d > r ? d : r;

				seq = (win + d - 1 + 4096) % 4096;
				CHECK(rtw_rx_bar_reach((u16)win, (u16)reach, (u16)seq) == (win + want) % 4096);
			}
	/* none yet (0xffff), or one left behind the start: the start is the reach */
	for (win = 0; win < 4096; win += 37) {
		CHECK(rtw_rx_bar_reach((u16)win, 0xffff, (u16)((win + 9) % 4096)) == (win + 10) % 4096);
		CHECK(rtw_rx_bar_reach((u16)win, 0xffff, (u16)((win + 4095) % 4096)) == win);
		CHECK(rtw_rx_bar_reach((u16)win, (u16)((win + 4000) % 4096), (u16)((win + 4095) % 4096)) == win);
	}

	/* a request: its number while within the reach, else the reach */
	for (win = 0; win < 4096; win += 37)
		for (r = 0; r <= 64; r++)
			for (ssn = 0; ssn < 4096; ssn++) {
				int reach = (win + r) % 4096;
				int a = fwd(win, ssn);
				int want = (a > r && a < 2048) ? reach : ssn;

				CHECK(rtw_rx_bar_ssn((u16)win, (u16)reach, (u16)ssn) == want);
			}
	/* no frame since the session began: a request moves nothing */
	CHECK(rtw_rx_bar_ssn(100, 0xffff, 150) == 100);
	CHECK(!rtw_rx_bar_moves_window(1, 100, rtw_rx_bar_ssn(100, 0xffff, 150)));
	/* a window no frame placed: the number as it is (rtw_rx_bar_moves_window() refuses it) */
	CHECK(rtw_rx_bar_ssn(0xffff, 0xffff, 150) == 150);

	/*
	 * review3 M2: frames up to 119 let in (reach 120); a forged request at
	 * +1000 moves the start no further than 120, a real one after the peer
	 * gave 120..124 up (none received) moves it to 120 and the hole wait
	 * does the rest.
	 */
	CHECK(rtw_rx_bar_ssn(100, 120, 1100) == 120);
	CHECK(rtw_rx_bar_ssn(100, 120, 125) == 120);
	CHECK(rtw_rx_bar_ssn(100, 120, 110) == 110);
	CHECK(rtw_rx_bar_ssn(4090, 10, 2000) == 10);
}

#define SF(f) (1u << RTW_STA_FLAG_##f)

static bool sta_flags_are(const struct rtw_sta_flags_in *in, u32 mask, u32 set)
{
	u32 m = 0xa5a5a5a5, s = 0x5a5a5a5a;

	rtw_sta_flags(in, &m, &s);
	return m == mask && s == set;
}

/*
 * The flag numbers are nl80211's own: the host cannot include the kernel
 * header, so the proof is the BUILD_BUG_ON set in rtw_cfg80211_fill_sta_flags()
 * (pinned by tools/source-rules-test/station.rules). What the host can check
 * is that no two flags share a number and each fits the mask word.
 */
static void test_sta_flags_values(void)
{
	const unsigned int v[] = {
		RTW_STA_FLAG_AUTHORIZED, RTW_STA_FLAG_SHORT_PREAMBLE, RTW_STA_FLAG_WME,
		RTW_STA_FLAG_MFP, RTW_STA_FLAG_AUTHENTICATED, RTW_STA_FLAG_ASSOCIATED,
	};
	unsigned int i, j;

	for (i = 0; i < sizeof(v) / sizeof(v[0]); i++) {
		CHECK(v[i] < 32);
		for (j = i + 1; j < sizeof(v) / sizeof(v[0]); j++)
			CHECK(v[i] != v[j]);
	}
}

/*
 * The flags of a station dump: the cases an AP and a station go through, one
 * at a time.
 */
static void test_sta_flags_fixed(void)
{
	const u32 ap_mask = SF(AUTHORIZED) | SF(SHORT_PREAMBLE) | SF(WME) | SF(MFP)
			    | SF(AUTHENTICATED) | SF(ASSOCIATED);
	const u32 sta_mask = SF(AUTHORIZED) | SF(WME) | SF(MFP) | SF(AUTHENTICATED)
			     | SF(ASSOCIATED);
	struct rtw_sta_flags_in in;

	/* no role this models (ad-hoc, mesh, a station not linked): no flag at all */
	memset(&in, 0, sizeof(in));
	CHECK(sta_flags_are(&in, 0, 0));
	in.associated = in.authenticated = in.wme = in.mfp = in.short_preamble = true;
	CHECK(sta_flags_are(&in, 0, 0));

	/* AP: an entry that has only authenticated; its port is not shut yet, still not authorized */
	memset(&in, 0, sizeof(in));
	in.ap_role = true;
	in.authenticated = true;
	CHECK(sta_flags_are(&in, ap_mask, SF(AUTHENTICATED)));
	/* AP, WPA2: associated, the port shut until the pairwise key is in place */
	in.associated = true;
	in.port_blocked = true;
	in.wme = in.mfp = in.short_preamble = true;
	CHECK(sta_flags_are(&in, ap_mask,
			    SF(AUTHENTICATED) | SF(ASSOCIATED) | SF(WME) | SF(MFP) | SF(SHORT_PREAMBLE)));
	/* the key in place: the port opens */
	in.port_blocked = false;
	CHECK(sta_flags_are(&in, ap_mask, ap_mask));
	/* AP, open network: authorized at the association, no WME / MFP / short preamble */
	memset(&in, 0, sizeof(in));
	in.ap_role = in.associated = true;
	CHECK(sta_flags_are(&in, ap_mask, SF(AUTHENTICATED) | SF(ASSOCIATED) | SF(AUTHORIZED)));

	/* station role, linked to its AP: the AP's entry; short preamble is not known here */
	memset(&in, 0, sizeof(in));
	in.sta_linked = in.associated = in.port_blocked = in.wme = true;
	in.short_preamble = true;
	CHECK(sta_flags_are(&in, sta_mask, SF(AUTHENTICATED) | SF(ASSOCIATED) | SF(WME)));
	in.port_blocked = false;
	CHECK(sta_flags_are(&in, sta_mask, SF(AUTHENTICATED) | SF(ASSOCIATED) | SF(WME) | SF(AUTHORIZED)));
	/* linked, but the AP's entry is not marked linked yet: nothing set */
	in.associated = false;
	CHECK(sta_flags_are(&in, sta_mask, 0));
}

/* Every input, against the rule stated once more in plain terms. */
static void test_sta_flags_all(void)
{
	unsigned int v;

	for (v = 0; v < 256; v++) {
		struct rtw_sta_flags_in in;
		bool ap = v & 1, linked = v & 2, auth = v & 4, assoc = v & 8;
		bool blocked = v & 16, wme = v & 32, mfp = v & 64, sp = v & 128;
		u32 mask = 0, set = 0;

		in.ap_role = ap;
		in.sta_linked = linked;
		in.authenticated = auth;
		in.associated = assoc;
		in.port_blocked = blocked;
		in.wme = wme;
		in.mfp = mfp;
		in.short_preamble = sp;
		if (ap || linked) {
			mask = SF(AUTHORIZED) | SF(WME) | SF(MFP) | SF(AUTHENTICATED) | SF(ASSOCIATED);
			if (ap)
				mask |= SF(SHORT_PREAMBLE);
			if (assoc)
				set |= SF(ASSOCIATED) | SF(AUTHENTICATED);
			if (ap && auth)
				set |= SF(AUTHENTICATED);
			if (assoc && !blocked)
				set |= SF(AUTHORIZED);
			if (assoc && wme)
				set |= SF(WME);
			if (assoc && mfp)
				set |= SF(MFP);
			if (ap && assoc && sp)
				set |= SF(SHORT_PREAMBLE);
		}
		CHECK(sta_flags_are(&in, mask, set));
		/* set never names a flag the mask does not */
		CHECK((set & ~mask) == 0);
	}
}

/*
 * The port after the daemon's station change, for every input: a request
 * without AUTHORIZED in its mask leaves it, a clear closes it, a set opens
 * a closed one only where a key install would and never on an AP that
 * stops; outside a stop a set never closes an open one.
 */
static void test_sta_port_after_all(void)
{
	unsigned int v;

	for (v = 0; v < 64; v++) {
		bool blocked = v & 1, in_mask = v & 2, authorize = v & 4;
		bool key_rule = v & 8, stopping = v & 16, other = v & 32;
		u32 mask = (in_mask ? SF(AUTHORIZED) : 0)
			   | (other ? SF(WME) | SF(MFP) | SF(SHORT_PREAMBLE) : 0);
		u32 set = (authorize ? SF(AUTHORIZED) : 0) | (other ? SF(WME) : 0);
		bool want;

		if (!in_mask)
			want = blocked;
		else if (!authorize || stopping)
			want = true;
		else
			want = blocked && key_rule;
		CHECK(rtw_sta_port_blocked_after(blocked, mask, set, key_rule, stopping) == want);
	}
}

static void test_sta_port_after_fixed(void)
{
	/* hostapd_set_sta_flags() without AUTHORIZED (WME, MFP, preamble): no change */
	CHECK(!rtw_sta_port_blocked_after(false, SF(WME) | SF(MFP) | SF(SHORT_PREAMBLE), SF(WME),
					  false, false));
	CHECK(rtw_sta_port_blocked_after(true, SF(WME) | SF(MFP) | SF(SHORT_PREAMBLE), SF(WME),
					 false, false));
	/* a clear closes the port of a BSS without key management too */
	CHECK(rtw_sta_port_blocked_after(false, SF(AUTHORIZED), 0, false, false));
	/* a set opens a closed port where a key install would */
	CHECK(!rtw_sta_port_blocked_after(true, SF(AUTHORIZED), SF(AUTHORIZED), false, false));
	/* never on an 802.1X BSS for a station without its pairwise key */
	CHECK(rtw_sta_port_blocked_after(true, SF(AUTHORIZED), SF(AUTHORIZED), true, false));
	/* outside a stop a set never closes an open port */
	CHECK(!rtw_sta_port_blocked_after(false, SF(AUTHORIZED), SF(AUTHORIZED), true, false));
	/* an AP that stops opens nothing */
	CHECK(rtw_sta_port_blocked_after(true, SF(AUTHORIZED), SF(AUTHORIZED), false, true));
	/* a stop closes every port: a set or a clear then closes, other flags change nothing */
	CHECK(rtw_sta_port_blocked_after(false, SF(AUTHORIZED), SF(AUTHORIZED), false, true));
	CHECK(rtw_sta_port_blocked_after(false, SF(AUTHORIZED), 0, false, true));
	CHECK(!rtw_sta_port_blocked_after(false, SF(WME), SF(WME), false, true));
}

/*
 * The port's other writers and its readers, as the driver has them
 * (tools/source-rules-test/sta-authorized.rules holds those lines): an association stores "blocked" on an 802.1X BSS
 * (rtw_ap_assoc_port_set()), a key install stores rtw_tx_key_ap_blocked()
 * (no key on an 802.1X BSS); transmit sends a blocked entry nothing but
 * EAPOL (update_attrib_sec_info()), receive reads the port on an 802.1X
 * BSS only (rtw_rx_gate()).
 */
static bool port_assoc(bool dot1x)
{
	return dot1x;
}

static bool port_key_rule(bool has_key, bool dot1x)
{
	return !has_key && dot1x;
}

static bool port_tx_sends(bool blocked, bool eapol)
{
	return !blocked || eapol;
}

static bool port_rx_takes(bool dot1x, bool blocked)
{
	return !(dot1x && blocked);
}

static bool port_dump_authorized(bool blocked)
{
	struct rtw_sta_flags_in in;
	u32 mask, set;

	memset(&in, 0, sizeof(in));
	in.ap_role = true;
	in.authenticated = true;
	in.associated = true;
	in.port_blocked = blocked;
	rtw_sta_flags(&in, &mask, &set);
	return (mask & SF(AUTHORIZED)) && (set & SF(AUTHORIZED));
}

/*
 * A WPS push-button enrollment on an open BSS (hostapd 2.10 forces its
 * EAPOL machine for the enrollee), then the enrollee's plain association.
 */
static void test_sta_port_wps_open(void)
{
	const bool dot1x = false;
	bool blocked;

	blocked = port_assoc(dot1x);
	CHECK(!blocked);
	/* AUTH_PAE DISCONNECTED at its association: AUTHORIZED cleared */
	blocked = rtw_sta_port_blocked_after(blocked, SF(AUTHORIZED), 0,
					     port_key_rule(false, dot1x), false);
	CHECK(blocked);
	/* EAP-WSC goes both ways; data toward the station does not */
	CHECK(port_tx_sends(blocked, true));
	CHECK(port_rx_takes(dot1x, blocked));
	CHECK(!port_tx_sends(blocked, false));
	CHECK(!port_dump_authorized(blocked));
	/* the station flags of a later request carry no AUTHORIZED: no change */
	blocked = rtw_sta_port_blocked_after(blocked, SF(WME) | SF(MFP) | SF(SHORT_PREAMBLE), SF(WME),
					     port_key_rule(false, dot1x), false);
	CHECK(blocked);
	/* HELD after the EAP failure: cleared again, then hostapd disconnects it */
	blocked = rtw_sta_port_blocked_after(blocked, SF(AUTHORIZED), 0,
					     port_key_rule(false, dot1x), false);
	CHECK(blocked);
	/* its next, plain association opens the port: data both ways */
	blocked = port_assoc(dot1x);
	CHECK(!blocked);
	CHECK(port_tx_sends(blocked, false));
	CHECK(port_rx_takes(dot1x, blocked));
	CHECK(port_dump_authorized(blocked));
	/* hostapd's set at a re-association keeps it open */
	blocked = rtw_sta_port_blocked_after(blocked, SF(AUTHORIZED) | SF(WME), SF(AUTHORIZED) | SF(WME),
					     port_key_rule(false, dot1x), false);
	CHECK(!blocked);
}

/* the joins and rekeys of a keyed BSS, and a de-authorization */
static void test_sta_port_keyed(void)
{
	const bool dot1x = true;
	bool key = false, blocked;

	/* WPA2-PSK or SAE: association, then WPA_PTK INITIALIZE (key removed, AUTHORIZED cleared) */
	blocked = port_assoc(dot1x);
	blocked = rtw_sta_port_blocked_after(blocked, SF(AUTHORIZED), 0, port_key_rule(key, dot1x), false);
	CHECK(blocked);
	CHECK(port_tx_sends(blocked, true));
	CHECK(!port_tx_sends(blocked, false));
	/* PTKINITDONE: the key install opens the port, the set after it keeps it open */
	key = true;
	blocked = port_key_rule(key, dot1x);
	CHECK(!blocked);
	blocked = rtw_sta_port_blocked_after(blocked, SF(AUTHORIZED), SF(AUTHORIZED),
					     port_key_rule(key, dot1x), false);
	CHECK(!blocked);
	/* pairwise rekey: no clear, the set again after the new key */
	blocked = port_key_rule(key, dot1x);
	blocked = rtw_sta_port_blocked_after(blocked, SF(AUTHORIZED), SF(AUTHORIZED),
					     port_key_rule(key, dot1x), false);
	CHECK(!blocked);
	/* 802.1X with EAP: AUTHENTICATED sets before the 4-way: no key, no port */
	key = false;
	blocked = port_assoc(dot1x);
	blocked = rtw_sta_port_blocked_after(blocked, SF(AUTHORIZED), SF(AUTHORIZED),
					     port_key_rule(key, dot1x), false);
	CHECK(blocked);
	key = true;
	blocked = port_key_rule(key, dot1x);
	CHECK(!blocked);
	/* the daemon de-authorizes the keyed station: its data stops both ways, EAPOL goes */
	blocked = rtw_sta_port_blocked_after(blocked, SF(AUTHORIZED), 0, port_key_rule(key, dot1x), false);
	CHECK(blocked);
	CHECK(!port_tx_sends(blocked, false));
	CHECK(!port_rx_takes(dot1x, blocked));
	CHECK(port_tx_sends(blocked, true));
	CHECK(!port_dump_authorized(blocked));
}

/* rtw_min() of the getters */
static int nss_min(int a, int b)
{
	return a < b ? a : b;
}

/*
 * The streams of an entry: the HAL's bounded by the peer's count, never fewer
 * than one, and exactly the bounded count whenever both are at least one.
 */
static void test_sta_nss_floor(void)
{
	int hal, peer, n;

	for (n = -128; n <= 127; n++)
		CHECK(rtw_sta_nss_floor((s8)n) == (n < 1 ? 1 : n));

	for (hal = 1; hal <= 4; hal++) {
		/* a map that names no stream counts 0: the entry still has one */
		CHECK(rtw_sta_nss_floor((s8)nss_min(hal, 0)) == 1);
		for (peer = 1; peer <= 8; peer++) {
			int m = nss_min(hal, peer);

			CHECK(rtw_sta_nss_floor((s8)m) == m);
		}
	}
	/* a HAL setup of no stream (it is not refused at init) gives one too */
	CHECK(rtw_sta_nss_floor(0) == 1);
}

/* the pairs with a type of their own, stated apart from the header */
static const struct {
	int tx, rx;
	enum rf_type type;
} nss_pairs[] = {
	{ 1, 1, RF_1T1R }, { 1, 2, RF_1T2R }, { 2, 2, RF_2T2R }, { 2, 3, RF_2T3R },
	{ 2, 4, RF_2T4R }, { 3, 3, RF_3T3R }, { 3, 4, RF_3T4R }, { 4, 4, RF_4T4R },
};

/* the even types by stream count, stated apart from the header: 1 to 4 */
static const enum rf_type nss_even[] = { RF_1T1R, RF_2T2R, RF_3T3R, RF_4T4R };

/* a pair without a type of its own: the smaller side on both, one to four streams */
static enum rf_type nss_fallback(int tx, int rx)
{
	int n = tx < rx ? tx : rx;

	if (n < 1)
		n = 1;
	if (n > 4)
		n = 4;
	return nss_even[n - 1];
}

static void test_sta_mimo_type_all(void)
{
	int tx, rx;
	size_t i;

	for (tx = -2; tx <= 9; tx++) {
		for (rx = -2; rx <= 9; rx++) {
			enum rf_type t = RF_TYPE_MAX, want = nss_fallback(tx, rx);
			bool listed = false, got;

			for (i = 0; i < sizeof(nss_pairs) / sizeof(nss_pairs[0]); i++) {
				if (nss_pairs[i].tx == tx && nss_pairs[i].rx == rx) {
					listed = true;
					want = nss_pairs[i].type;
				}
			}
			got = rtw_sta_mimo_type((s8)tx, (s8)rx, &t);
			/*
			 * A listed pair keeps its type; any other gets the even type
			 * of its smaller side, said by the result. That is never fewer
			 * streams than the 1T1R such a pair had at its first update.
			 */
			CHECK(got == listed);
			CHECK(t == want);
		}
	}
}

static void test_sta_mimo_type_fixed(void)
{
	enum rf_type t;
	int hal;

	/*
	 * A peer whose map names no stream: each side floors at one, the pair
	 * is 1T1R and has a type, whatever the HAL's streams.
	 */
	for (hal = 1; hal <= 4; hal++) {
		s8 n = rtw_sta_nss_floor((s8)nss_min(hal, 0));

		t = RF_4T4R;
		CHECK(rtw_sta_mimo_type(n, n, &t));
		CHECK(t == RF_1T1R);
	}

	/* the unfloored pair of no streams has no type: 1T1R, never the old value */
	t = RF_3T3R;
	CHECK(!rtw_sta_mimo_type(0, 0, &t));
	CHECK(t == RF_1T1R);

	/*
	 * The pairs of uneven stream parameters on a three-stream chip:
	 * fewer receive than transmit streams, or one transmit stream with
	 * three receive streams, have no type and take their smaller side
	 * on both.
	 */
	t = RF_3T3R;
	CHECK(!rtw_sta_mimo_type(1, 3, &t) && t == RF_1T1R);
	t = RF_3T3R;
	CHECK(!rtw_sta_mimo_type(2, 1, &t) && t == RF_1T1R);
	t = RF_3T3R;
	CHECK(!rtw_sta_mimo_type(3, 1, &t) && t == RF_1T1R);
	t = RF_1T1R;
	CHECK(!rtw_sta_mimo_type(3, 2, &t) && t == RF_2T2R);
	/* a four-stream chip set to transmit four and receive three */
	t = RF_1T1R;
	CHECK(!rtw_sta_mimo_type(4, 3, &t) && t == RF_3T3R);

	/* the three-stream chip's own pairs keep their types */
	CHECK(rtw_sta_mimo_type(1, 1, &t) && t == RF_1T1R);
	CHECK(rtw_sta_mimo_type(2, 2, &t) && t == RF_2T2R);
	CHECK(rtw_sta_mimo_type(3, 3, &t) && t == RF_3T3R);
}

int main(void)
{
	test_rate_fixed();
	test_rate_all();
	test_rx_rate_fixed();
	test_rx_rate_all();
	test_rx_rate_words();
	test_rate_source();
	test_txrpt_fixed();
	test_txrpt_late();
	test_txrpt_pacing();
	test_txrpt_outcome();
	test_txrpt_sta();
	test_txrpt_poll();
	test_txrpt_random(2000000);
	test_txrpt_reader_waits();
	test_txrpt_reader_load();
	test_chain_fixed();
	test_chain_all();
	test_zero_keep_fixed();
	test_zero_keep_random(200000);
	test_session_fixed();
	test_session_random(200000);
	test_session_pool_fixed();
	test_session_pool(200000);
	test_key_removal();
	test_bar();
	test_bar_reach();
	test_sta_flags_values();
	test_sta_flags_fixed();
	test_sta_flags_all();
	test_sta_port_after_all();
	test_sta_port_after_fixed();
	test_sta_port_wps_open();
	test_sta_port_keyed();
	test_sta_nss_floor();
	test_sta_mimo_type_all();
	test_sta_mimo_type_fixed();

	printf("%lu checks, %lu failures\n", t_checks, t_failures);
	return t_failures ? 1 : 0;
}
