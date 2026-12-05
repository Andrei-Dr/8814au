// SPDX-License-Identifier: GPL-2.0
/*
 * Tests of the station transmit-side reporting helpers: usage sta_info_test
 * Runs fixed cases, then every input of each decoder against an independent
 * statement of the rule.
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

#include "rtw_tx_rate_info.h"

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

int main(void)
{
	test_rate_fixed();
	test_rate_all();
	test_rate_source();

	printf("%lu checks, %lu failures\n", t_checks, t_failures);
	return t_failures ? 1 : 0;
}
