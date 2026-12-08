// SPDX-License-Identifier: GPL-2.0
/*
 * How a received MSDU becomes an Ethernet frame (include/rtw_rx_body.h,
 * rtw_rx_llc_kind()): a body too short for an LLC/SNAP header and an
 * EtherType is refused unread, RFC 1042 and bridge tunnel encapsulation is
 * stripped, IPX and AppleTalk ARP under RFC 1042 and every other body are
 * kept whole. Every case runs on a frame of exactly its length.
 */
#include "t.h"
#include "rtw_rx_body.h"

static const u8 rfc1042[6] = { 0xaa, 0xaa, 0x03, 0x00, 0x00, 0x00 };
static const u8 tunnel[6] = { 0xaa, 0xaa, 0x03, 0x00, 0x00, 0xf8 };

static u32 frame(u8 *f, u32 body_off, const u8 *llc, u16 type, u32 pay)
{
	u32 i;

	for (i = 0; i < body_off; i++)
		f[i] = (u8)(0x80 + i);
	memcpy(f + body_off, llc, 6);
	f[body_off + 6] = (u8)(type >> 8);
	f[body_off + 7] = (u8)type;
	for (i = 0; i < pay; i++)
		f[body_off + 8 + i] = (u8)(0x11 * i);
	return body_off + 8 + pay;
}

static enum rtw_rx_llc kind(const u8 *f, u32 len, u32 body_off)
{
	u8 *b = t_exact(f, len);
	enum rtw_rx_llc k = rtw_rx_llc_kind(b, len, body_off);

	t_exact_free(b, len);
	return k;
}

/* the frame cut to every length: refused below body_off + 8, want from there on */
static void cuts(const u8 *f, u32 len, u32 body_off, enum rtw_rx_llc want, const char *what)
{
	u32 cut;

	for (cut = 0; cut <= len; cut++) {
		enum rtw_rx_llc k = kind(f, cut, body_off);

		CHECK(k == (cut < body_off + 8 ? RTW_RX_LLC_SHORT : want), "%s, body at %u, cut to %u: %d",
		      what, body_off, cut, k);
	}
}

static void test_llc_fixed(void)
{
	/* header + IV (none, WEP/TKIP's 4 or 8, CCMP's 8) + mesh control (0, 6, 12, 18) */
	static const u32 off[] = { 24, 26, 30, 32, 24 + 4, 26 + 8, 30 + 8, 32 + 8 + 6, 26 + 8 + 18, 36 + 8 };
	static const u8 other[6] = { 0xaa, 0xaa, 0x03, 0x00, 0x00, 0x01 };
	u8 f[64 + 8 + 16];
	unsigned int i, b;
	u32 len;

	for (i = 0; i < ARRAY_SIZE(off); i++) {
		len = frame(f, off[i], rfc1042, 0x0800, 16);
		cuts(f, len, off[i], RTW_RX_LLC_STRIP, "RFC 1042, IPv4");
		len = frame(f, off[i], rfc1042, 0x888e, 0);
		cuts(f, len, off[i], RTW_RX_LLC_STRIP, "RFC 1042, EAPOL, no payload");
		len = frame(f, off[i], rfc1042, RTW_BODY_ETH_P_IPX, 16);
		cuts(f, len, off[i], RTW_RX_LLC_KEEP, "RFC 1042, IPX");
		len = frame(f, off[i], rfc1042, RTW_BODY_ETH_P_AARP, 16);
		cuts(f, len, off[i], RTW_RX_LLC_KEEP, "RFC 1042, AppleTalk ARP");
		len = frame(f, off[i], tunnel, RTW_BODY_ETH_P_IPX, 16);
		cuts(f, len, off[i], RTW_RX_LLC_STRIP, "bridge tunnel, IPX");
		len = frame(f, off[i], tunnel, 0x0800, 16);
		cuts(f, len, off[i], RTW_RX_LLC_STRIP, "bridge tunnel, IPv4");
		len = frame(f, off[i], other, 0x0800, 16);
		cuts(f, len, off[i], RTW_RX_LLC_KEEP, "another SNAP OUI");
	}

	/* a neighbor of IPX or AARP is no exception */
	len = frame(f, 24, rfc1042, RTW_BODY_ETH_P_IPX + 1, 4);
	CHECK(kind(f, len, 24) == RTW_RX_LLC_STRIP, "an EtherType next to IPX kept");
	len = frame(f, 24, rfc1042, RTW_BODY_ETH_P_AARP - 1, 4);
	CHECK(kind(f, len, 24) == RTW_RX_LLC_STRIP, "an EtherType next to AppleTalk ARP kept");
	len = frame(f, 24, rfc1042, 0x3781, 4);
	CHECK(kind(f, len, 24) == RTW_RX_LLC_STRIP, "IPX read in the wrong byte order");

	/* every byte of the header counts: one changed byte makes another header */
	for (b = 0; b < 6; b++) {
		u8 llc[6];

		memcpy(llc, rfc1042, 6);
		llc[b] ^= 0x41;
		len = frame(f, 26, llc, 0x0800, 4);
		CHECK(kind(f, len, 26) == RTW_RX_LLC_KEEP, "RFC 1042 with byte %u changed stripped", b);
		memcpy(llc, tunnel, 6);
		llc[b] ^= 0x41;
		len = frame(f, 26, llc, 0x0800, 4);
		CHECK(kind(f, len, 26) == RTW_RX_LLC_KEEP, "bridge tunnel with byte %u changed stripped", b);
	}
}

/* the rule written out once more */
static enum rtw_rx_llc ref_kind(const u8 *f, u32 len, u32 body_off)
{
	const u8 *l = f + body_off;
	u32 type;

	if (len < body_off + 8)
		return RTW_RX_LLC_SHORT;
	type = (l[6] << 8) | l[7];
	if (!memcmp(l, tunnel, 6))
		return RTW_RX_LLC_STRIP;
	if (!memcmp(l, rfc1042, 6) && type != 0x8137 && type != 0x80f3)
		return RTW_RX_LLC_STRIP;
	return RTW_RX_LLC_KEEP;
}

static void test_llc_random(unsigned long iters, struct t_rng *r)
{
	u8 f[80];
	unsigned long it;
	u32 len, off, i;

	for (it = 0; it < iters; it++) {
		len = t_below(r, sizeof(f) + 1);
		off = t_below(r, 60);
		for (i = 0; i < len; i++)
			f[i] = (u8)t_rand(r);
		if (len >= off + 8 && t_below(r, 4)) {
			memcpy(f + off, t_below(r, 2) ? rfc1042 : tunnel, 6);
			if (t_below(r, 2)) {
				f[off + 6] = t_below(r, 2) ? 0x81 : 0x80;
				f[off + 7] = t_below(r, 2) ? 0x37 : 0xf3;
			}
		}
		CHECK(kind(f, len, off) == ref_kind(f, len, off), "random body of %u bytes at %u read wrong", len, off);
	}
}

void test_llc(unsigned long iters, u64 seed)
{
	struct t_rng r = { seed ? seed ^ 0x11c : 0xa0761d6478bd642fULL };

	test_llc_fixed();
	test_llc_random(iters, &r);
}
