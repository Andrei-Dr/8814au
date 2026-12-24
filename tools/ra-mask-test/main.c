// SPDX-License-Identifier: GPL-2.0
/*
 * User-space test of include/rtw_ra_mask.h: a user's transmit rate mask
 * (nl80211 NL80211_CMD_SET_TX_BITRATE_MASK) turned into the layout of the
 * firmware's rate mask, and what it does to the mask phydm sends for a peer.
 * The peer masks below are the ones phydm_get_bb_mod_ra_mask() leaves after
 * its cut by mode, streams and width (hal/phydm/phydm_rainfo.c): a VHT peer
 * on 5 GHz keeps only 6 Mb/s of the legacy rates.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;

#include "rtw_ra_mask.h"

static unsigned long t_checks, t_failures;

#define CHECK(cond) \
	do { \
		t_checks++; \
		if (!(cond)) { \
			t_failures++; \
			fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
		} \
	} while (0)

/* the bitrates[] of the two bands, in the order cfg80211 indexes LEGACY by */
static const u16 rates_2g[12] = { 10, 20, 55, 110, 60, 90, 120, 180, 240, 360, 480, 540 };
static const u16 rates_5g[8] = { 60, 90, 120, 180, 240, 360, 480, 540 };

/* what nl80211 fills for a band the request does not name: every rate */
static const u8 ht_all[10] = { 0xff, 0xff, 0xff, 0xff };
static const u8 ht_none[10];
static const u16 vht_none[8];

#define PEER_VHT2_5G	0x00000000fffff010ULL	/* AC 5 GHz, 2 streams, 80 MHz */
#define PEER_VHT3_5G	0x000003fffffff010ULL	/* AC 5 GHz, 3 streams */
#define PEER_HT2_5G	0x000000000ffff030ULL	/* N 5 GHz, 2 streams, 40 MHz */
#define PEER_G		0x0000000000000ff0ULL	/* G only */
#define PEER_BG		0x0000000000000ff5ULL	/* B and G */
#define PEER_VHT2_2G	0x00000000fffff015ULL	/* AC 2.4 GHz, 2 streams */
#define PEER_HT2_2G	0x000000000ffff015ULL	/* N 2.4 GHz, 2 streams, 20 MHz */

static struct rtw_ra_user_mask m_band(int band, u32 legacy, const u8 *ht, const u16 *vht, u8 lgi)
{
	struct rtw_ra_user_mask m;
	int r;

	memset(&m, 0, sizeof(m));
	if (band == 0)
		r = rtw_ra_mask_band_from_user(&m.band[0], legacy, rates_2g, 12, ht, 10, vht, 8, lgi, 0);
	else
		r = rtw_ra_mask_band_from_user(&m.band[1], legacy, rates_5g, 8, ht, 10, vht, 8, lgi, 1);
	CHECK(r == 0);
	m.set = 1;
	return m;
}

static void test_legacy_bits(void)
{
	int i;

	for (i = 0; i < 12; i++)
		CHECK(rtw_ra_mask_legacy_bit(rates_2g[i]) == i);
	CHECK(rtw_ra_mask_legacy_bit(0) == -1);
	CHECK(rtw_ra_mask_legacy_bit(65) == -1);	/* 6.5 Mb/s is an MCS, not a legacy rate */
	CHECK(rtw_ra_mask_legacy_bit(540 + 1) == -1);
}

static void test_layout(void)
{
	struct rtw_ra_user_band b;
	u16 vht[8] = { 0 };
	u8 ht[10] = { 0 };

	/* 2.4 GHz: LEGACY bit 0 is 1 Mb/s, layout bit 0 */
	memset(&b, 0, sizeof(b));
	CHECK(rtw_ra_mask_band_from_user(&b, 0x1, rates_2g, 12, ht_none, 10, vht_none, 8, 0, 0) == 0);
	CHECK(b.ht == 0x1 && b.vht == 0x1);
	/* 5 GHz: LEGACY bit 0 is 6 Mb/s, layout bit 4; bit 7 is 54 Mb/s, layout bit 11 */
	CHECK(rtw_ra_mask_band_from_user(&b, 0x81, rates_5g, 8, ht_none, 10, vht_none, 8, 0, 1) == 0);
	CHECK(b.ht == 0x810 && b.vht == 0x810);
	/* every legacy rate of 2.4 GHz */
	CHECK(rtw_ra_mask_band_from_user(&b, 0xfff, rates_2g, 12, ht_none, 10, vht_none, 8, 0, 0) == 0);
	CHECK(b.ht == 0xfff);
	/* a LEGACY bit beyond the band's rates names nothing */
	CHECK(rtw_ra_mask_band_from_user(&b, 0x100 | 0x1, rates_5g, 8, ht_none, 10, vht_none, 8, 0, 1) == 0);
	CHECK(b.ht == 0x10);
	/* a band rate the layout has no bit for names nothing either */
	{
		static const u16 odd[2] = { 65, 60 };

		CHECK(rtw_ra_mask_band_from_user(&b, 0x3, odd, 2, ht_none, 10, vht_none, 8, 0, 0) == 0);
		CHECK(b.ht == 0x10 && b.vht == 0x10);
		CHECK(rtw_ra_mask_band_from_user(&b, 0x1, odd, 2, ht_none, 10, vht_none, 8, 0, 0) == -1);
	}

	/* HT: MCS 8 * i + j is bit j of byte i, at layout bit 12 + MCS */
	ht[0] = 0x01;
	ht[1] = 0x80;
	ht[3] = 0x80;
	CHECK(rtw_ra_mask_band_from_user(&b, 0, rates_5g, 8, ht, 10, vht_none, 8, 0, 0) == 0);
	CHECK(b.ht == ((1ULL << 12) | (1ULL << 27) | (1ULL << 43)));
	/* MCS 32 and up have no bit: byte 4 is left out */
	ht[4] = 0xff;
	CHECK(rtw_ra_mask_band_from_user(&b, 0, rates_5g, 8, ht, 10, vht_none, 8, 0, 0) == 0);
	CHECK(b.ht == ((1ULL << 12) | (1ULL << 27) | (1ULL << 43)));

	/* VHT: MCS j of stream i + 1 at bit 12 + 10 * i + j, ten bits a stream */
	vht[0] = 0x001;
	vht[1] = 0x200;
	vht[3] = 0x200;
	CHECK(rtw_ra_mask_band_from_user(&b, 0, rates_5g, 8, ht_all, 10, vht, 8, 0, 1) == 0);
	CHECK(b.vht == ((1ULL << 12) | (1ULL << 31) | (1ULL << 51)));
	/* bits above MCS 9 and a fifth stream are left out */
	vht[0] = 0xffff;
	vht[1] = 0;
	vht[3] = 0;
	vht[4] = 0x3ff;
	CHECK(rtw_ra_mask_band_from_user(&b, 0, rates_5g, 8, ht_all, 10, vht, 8, 0, 1) == 0);
	CHECK(b.vht == 0x3ff000ULL);
	/* the HT half of a band asks for the HT MCS, the VHT half for the VHT rates */
	CHECK(b.ht == 0xffffffff000ULL);
}

static void test_refused(void)
{
	struct rtw_ra_user_band b, was;
	u16 vht[8] = { 0x3ff };
	u8 ht[10] = { 0 };

	memset(&b, 0x5a, sizeof(b));
	was = b;
	/* no rate at all: no legacy rate, no HT MCS and no VHT rate */
	CHECK(rtw_ra_mask_band_from_user(&b, 0, rates_5g, 8, ht_none, 10, vht_none, 8, 0, 1) == -1);
	CHECK(memcmp(&b, &was, sizeof(b)) == 0);
	CHECK(rtw_ra_mask_band_from_user(&b, 0, rates_2g, 12, ht_none, 10, vht_none, 8, 0, 0) == -1);
	CHECK(memcmp(&b, &was, sizeof(b)) == 0);
	/* only HT MCS 32 and up: still none */
	ht[4] = 0x01;
	CHECK(rtw_ra_mask_band_from_user(&b, 0, rates_5g, 8, ht, 10, vht_none, 8, 0, 1) == -1);
	CHECK(memcmp(&b, &was, sizeof(b)) == 0);
	/* ...and with a VHT rate there is one */
	CHECK(rtw_ra_mask_band_from_user(&b, 0, rates_5g, 8, ht, 10, vht, 8, 0, 1) == 0);
	/* a legacy rate alone holds for both kinds of peer */
	CHECK(rtw_ra_mask_band_from_user(&b, 0x1, rates_5g, 8, ht_none, 10, vht_none, 8, 0, 1) == 0);
	CHECK(b.ht == 0x10 && b.vht == 0x10);
}

/*
 * A request of one family is taken (`iw dev <if> set bitrates legacy-5
 * ht-mcs-5 vht-mcs-5 2:9`): it cuts the peers of that kind, and a peer of the
 * other kind, which it has no rate for, keeps its own.
 */
static void test_one_family(void)
{
	struct rtw_ra_user_band b;
	struct rtw_ra_user_mask m;
	u16 vht[8] = { 0 };
	u8 ht[10] = { 0 };

	/* 5 GHz, VHT MCS 9 of 2 streams only */
	vht[1] = 1 << 9;
	m = m_band(1, 0, ht_none, vht, 0);
	CHECK(m.band[1].ht == 0 && m.band[1].vht == (1ULL << 31));
	CHECK(rtw_ra_mask_user_and(&m, 1, 1, PEER_VHT2_5G) == (1ULL << 31));
	CHECK(rtw_ra_mask_user_and(&m, 1, 0, PEER_HT2_5G) == PEER_HT2_5G);
	/* 5 GHz, HT MCS 7 only: an HT peer takes it, a VHT peer keeps its own */
	ht[0] = 0x80;
	m = m_band(1, 0, ht, vht_none, 0);
	CHECK(m.band[1].ht == (1ULL << 19) && m.band[1].vht == 0);
	CHECK(rtw_ra_mask_user_and(&m, 1, 0, PEER_HT2_5G) == (1ULL << 19));
	CHECK(rtw_ra_mask_user_and(&m, 1, 1, PEER_VHT2_5G) == PEER_VHT2_5G);
	/* 2.4 GHz, HT MCS only */
	memset(&b, 0, sizeof(b));
	CHECK(rtw_ra_mask_band_from_user(&b, 0, rates_2g, 12, ht_all, 10, vht_none, 8, 0, 0) == 0);
	CHECK(b.ht == 0xffffffff000ULL);
	/* a band without VHT has no VHT words to read: VHT rates there name nothing */
	memset(vht, 0xff, sizeof(vht));
	CHECK(rtw_ra_mask_band_from_user(&b, 0x1, rates_2g, 12, ht_none, 10, vht, 8, 0, 0) == 0);
	CHECK(b.ht == 0x1 && b.vht == 0x1);
	CHECK(rtw_ra_mask_band_from_user(&b, 0, rates_2g, 12, ht_none, 10, vht, 8, 0, 0) == -1);
}

/*
 * 2.4 GHz: its band has no VHT capability, so nl80211 fills no VHT word, yet
 * a peer there can be a VHT one (phydm's AC_2G mask). It takes the HT MCS
 * asked for on the VHT rates of the same streams: HT MCS 8 * s + n is VHT
 * MCS n of stream s + 1, and VHT MCS 8 and 9 of a stream follow its MCS 7.
 */
static void test_vht_peer_2g(void)
{
	struct rtw_ra_user_mask m;
	u8 ht[10] = { 0 };

	/* HT MCS 0-7, legacy left at all: stream 1 MCS 0-9 and the legacy rates */
	ht[0] = 0xff;
	m = m_band(0, 0xfff, ht, vht_none, 0);
	CHECK(m.band[0].vht == (0xfffULL | (0x3ffULL << 12)));
	CHECK(rtw_ra_mask_user_and(&m, 0, 1, PEER_VHT2_2G) == ((PEER_VHT2_2G & 0xfff) | (0x3ffULL << 12)));
	CHECK(rtw_ra_mask_user_and(&m, 0, 0, PEER_HT2_2G) == ((PEER_HT2_2G & 0xfff) | (0xffULL << 12)));
	/* HT MCS 8-15, no legacy rate: stream 2 MCS 0-9 only */
	memset(ht, 0, sizeof(ht));
	ht[1] = 0xff;
	m = m_band(0, 0, ht, vht_none, 0);
	CHECK(m.band[0].vht == (0x3ffULL << 22));
	CHECK(rtw_ra_mask_user_and(&m, 0, 1, PEER_VHT2_2G) == (0x3ffULL << 22));
	/* MCS 0-6 of four streams: without MCS 7, MCS 8 and 9 do not follow */
	memset(ht, 0x7f, 4);
	m = m_band(0, 0, ht, vht_none, 0);
	CHECK(m.band[0].vht == ((0x7fULL << 12) | (0x7fULL << 22) | (0x7fULL << 32) | (0x7fULL << 42)));
	/* MCS 7 alone of three streams: MCS 7-9 of each */
	memset(ht, 0, sizeof(ht));
	ht[0] = ht[1] = ht[2] = 0x80;
	m = m_band(0, 0, ht, vht_none, 0);
	CHECK(m.band[0].vht == ((0x380ULL << 12) | (0x380ULL << 22) | (0x380ULL << 32)));
	/* MCS 32 and up have no stream of the layout */
	memset(ht, 0, sizeof(ht));
	ht[0] = 0x01;
	ht[4] = 0xff;
	m = m_band(0, 0, ht, vht_none, 0);
	CHECK(m.band[0].vht == (1ULL << 12));
	/* legacy only: both halves are the legacy rates */
	m = m_band(0, 0x1, ht_none, vht_none, 0);
	CHECK(m.band[0].ht == 0x1 && m.band[0].vht == 0x1);
	CHECK(rtw_ra_mask_user_and(&m, 0, 1, PEER_VHT2_2G) == 0x1);
	/* stream 3 only, a 2-stream VHT peer: nothing in common, it keeps its own */
	memset(ht, 0, sizeof(ht));
	ht[2] = 0xff;
	m = m_band(0, 0, ht, vht_none, 0);
	CHECK(rtw_ra_mask_user_and(&m, 0, 1, PEER_VHT2_2G) == PEER_VHT2_2G);
	/* 5 GHz has VHT words of its own: the HT request is not mapped there */
	ht[2] = 0;
	ht[0] = 0xff;
	m = m_band(1, 0, ht, vht_none, 0);
	CHECK(m.band[1].vht == 0);
}

static void test_apply(void)
{
	struct rtw_ra_user_mask m;
	u16 vht[8] = { 0 };

	/* one stream only: a 2-stream VHT peer keeps stream 1 and 6 Mb/s */
	vht[0] = 0x3ff;
	m = m_band(1, 0xff, ht_all, vht, 0);
	CHECK(rtw_ra_mask_user_and(&m, 1, 1, PEER_VHT2_5G) == 0x3ff010ULL);
	/* the band's other half: an HT peer is not cut by a VHT request */
	CHECK(rtw_ra_mask_user_and(&m, 1, 0, PEER_HT2_5G) == PEER_HT2_5G);

	/* one rate: MCS 7 of 2 streams, no legacy rate */
	memset(vht, 0, sizeof(vht));
	vht[1] = 1 << 7;
	m = m_band(1, 0, ht_all, vht, 0);
	CHECK(rtw_ra_mask_user_and(&m, 1, 1, PEER_VHT2_5G) == (1ULL << 29));

	/* three streams kept */
	vht[0] = vht[1] = vht[2] = 0x3ff;
	m = m_band(1, 0xff, ht_all, vht, 0);
	CHECK(rtw_ra_mask_user_and(&m, 1, 1, PEER_VHT3_5G) == PEER_VHT3_5G);

	/* three streams only, a 2-stream peer: nothing in common, the peer keeps its own */
	memset(vht, 0, sizeof(vht));
	vht[2] = 0x3ff;
	m = m_band(1, 0, ht_all, vht, 0);
	CHECK(rtw_ra_mask_user_and(&m, 1, 1, PEER_VHT2_5G) == PEER_VHT2_5G);
	CHECK(rtw_ra_mask_user_and(&m, 1, 1, PEER_VHT3_5G) == (0x3ffULL << 32));

	/* legacy only (24 Mb/s): a G peer takes it; a VHT peer on 5 GHz has only 6 Mb/s left by phydm */
	m = m_band(1, 1 << 4, ht_none, vht_none, 0);
	CHECK(rtw_ra_mask_user_and(&m, 1, 0, PEER_G) == (1ULL << 8));
	CHECK(rtw_ra_mask_user_and(&m, 1, 1, PEER_VHT2_5G) == PEER_VHT2_5G);

	/* the mask of one band does not reach a peer of the other */
	m = m_band(0, 0x1, ht_none, vht_none, 0);
	CHECK(rtw_ra_mask_user_and(&m, 0, 0, PEER_BG) == 0x1);
	/* a band without a request (no such band on the wiphy) leaves its peers their own */
	CHECK(rtw_ra_mask_user_and(&m, 1, 0, PEER_G) == PEER_G);
}

static void test_cleared(void)
{
	struct rtw_ra_user_mask m;
	u16 vht[8] = { 0x3ff };

	m = m_band(1, 0xff, ht_all, vht, 1);
	m.set = 0;
	CHECK(rtw_ra_mask_user_and(&m, 1, 1, PEER_VHT2_5G) == PEER_VHT2_5G);
	CHECK(rtw_ra_mask_user_and(&m, 1, 0, PEER_HT2_5G) == PEER_HT2_5G);
	CHECK(rtw_ra_mask_user_sgi(&m, 1, 1) == 1);
	/* a band out of range is never read */
	m.set = 1;
	CHECK(rtw_ra_mask_user_and(&m, 2, 1, PEER_VHT2_5G) == PEER_VHT2_5G);
	CHECK(rtw_ra_mask_user_and(&m, -1, 1, PEER_VHT2_5G) == PEER_VHT2_5G);
	CHECK(rtw_ra_mask_user_sgi(&m, 2, 1) == 1);
	CHECK(rtw_ra_mask_user_sgi(&m, -1, 1) == 1);
}

static void test_gi(void)
{
	struct rtw_ra_user_mask m;
	u16 vht[8] = { 0x3ff };

	m = m_band(1, 0xff, ht_all, vht, 1);
	CHECK(rtw_ra_mask_user_sgi(&m, 1, 1) == 0);
	CHECK(rtw_ra_mask_user_sgi(&m, 1, 0) == 0);
	/* the long guard interval of 5 GHz does not reach 2.4 GHz */
	CHECK(rtw_ra_mask_user_sgi(&m, 0, 1) == 1);
	m = m_band(1, 0xff, ht_all, vht, 0);
	CHECK(rtw_ra_mask_user_sgi(&m, 1, 1) == 1);
	CHECK(rtw_ra_mask_user_sgi(&m, 1, 0) == 0);
	m = m_band(1, 0xff, ht_all, vht, 7);	/* any non-zero LGI is the long one */
	CHECK(m.band[1].lgi == 1);
}

static void test_guard(void)
{
	CHECK(rtw_ra_mask_rssi_guard(1, 0xf000, 0) == 0xf000);
	CHECK(rtw_ra_mask_rssi_guard(1, 0xf000, 0x8000) == 0x8000);
	CHECK(rtw_ra_mask_rssi_guard(0, 0xf000, 0) == 0);
	CHECK(rtw_ra_mask_rssi_guard(0, 0xf000, 0x8000) == 0x8000);
}

/* what nl80211 fills for a band a request does not name, with its capabilities */
static const u8 rx_3ss[10] = { 0xff, 0xff, 0xff };
#define TX_MAP_3SS_MCS9	0xffea	/* streams 1-3 MCS 0-9, 4-8 none */

static void test_cuts(void)
{
	u16 vht[8] = { 0x3ff, 0x3ff, 0x3ff };
	u8 ht[10] = { 0xff, 0xff, 0xff };

	/* the cleared mask: every rate, the default guard interval */
	CHECK(rtw_ra_mask_band_cuts(0xff, 8, ht, rx_3ss, 10, 1, vht, TX_MAP_3SS_MCS9, 8, 0) == 0);
	CHECK(rtw_ra_mask_band_cuts(0xfff, 12, ht, rx_3ss, 10, 0, vht_none, 0, 8, 0) == 0);
	/* more than the band has cuts nothing either */
	ht[3] = 0xff;
	CHECK(rtw_ra_mask_band_cuts(0xffffffff, 8, ht, rx_3ss, 10, 1, vht, TX_MAP_3SS_MCS9, 8, 0) == 0);
	ht[3] = 0;
	/* one legacy rate fewer */
	CHECK(rtw_ra_mask_band_cuts(0x7f, 8, ht, rx_3ss, 10, 1, vht, TX_MAP_3SS_MCS9, 8, 0) == 1);
	CHECK(rtw_ra_mask_band_cuts(0xffe, 12, ht, rx_3ss, 10, 0, vht_none, 0, 8, 0) == 1);
	/* the last legacy rate of 32 */
	CHECK(rtw_ra_mask_band_cuts(0x7fffffff, 32, ht, rx_3ss, 10, 0, vht_none, 0, 8, 0) == 1);
	CHECK(rtw_ra_mask_band_cuts(0xffffffff, 32, ht, rx_3ss, 10, 0, vht_none, 0, 8, 0) == 0);
	/* one HT MCS fewer, in the last byte the band receives */
	ht[2] = 0x7f;
	CHECK(rtw_ra_mask_band_cuts(0xff, 8, ht, rx_3ss, 10, 1, vht, TX_MAP_3SS_MCS9, 8, 0) == 1);
	ht[2] = 0xff;
	/* one VHT rate fewer, of the third stream */
	vht[2] = 0x1ff;
	CHECK(rtw_ra_mask_band_cuts(0xff, 8, ht, rx_3ss, 10, 1, vht, TX_MAP_3SS_MCS9, 8, 0) == 1);
	/* ...where the map gives the stream MCS 0-8 only, the same words cut nothing */
	CHECK(rtw_ra_mask_band_cuts(0xff, 8, ht, rx_3ss, 10, 1, vht, 0xffda, 8, 0) == 0);
	/* MCS 0-7 */
	vht[2] = 0x0ff;
	CHECK(rtw_ra_mask_band_cuts(0xff, 8, ht, rx_3ss, 10, 1, vht, 0xffca, 8, 0) == 0);
	CHECK(rtw_ra_mask_band_cuts(0xff, 8, ht, rx_3ss, 10, 1, vht, 0xffda, 8, 0) == 1);
	/* a band without VHT reads no VHT word */
	CHECK(rtw_ra_mask_band_cuts(0xff, 8, ht, rx_3ss, 10, 0, vht_none, TX_MAP_3SS_MCS9, 8, 0) == 0);
	/* a stream the map gives no rate asks for none */
	vht[2] = 0;
	CHECK(rtw_ra_mask_band_cuts(0xff, 8, ht, rx_3ss, 10, 1, vht, 0xffca | 0x30, 8, 0) == 0);
	/* the guard interval asked for */
	vht[2] = 0x3ff;
	CHECK(rtw_ra_mask_band_cuts(0xff, 8, ht, rx_3ss, 10, 1, vht, TX_MAP_3SS_MCS9, 8, 2) == 1);
}

int main(void)
{
	test_legacy_bits();
	test_layout();
	test_refused();
	test_one_family();
	test_vht_peer_2g();
	test_apply();
	test_cleared();
	test_gi();
	test_guard();
	test_cuts();

	if (t_failures) {
		fprintf(stderr, "ra-mask-test: %lu of %lu checks failed\n", t_failures, t_checks);
		return 1;
	}
	printf("ra-mask-test: %lu checks passed\n", t_checks);
	return 0;
}
