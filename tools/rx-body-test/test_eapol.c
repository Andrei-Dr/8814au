// SPDX-License-Identifier: GPL-2.0
/*
 * Which EAPOL message a packet is (include/rtw_rx_body.h, rtw_eapol_kind()),
 * and that nothing past the packet is read to tell: every case runs on a
 * buffer of exactly the packet's length, and on every shorter cut of it.
 */
#include "t.h"
#include "rtw_rx_body.h"

#define FULL	(RTW_EAPOL_KEY_END + 64)

/* an EAPOL-Key frame (RSN descriptor) with this key information and key data length */
static u32 key_frame(u8 *p, u16 info, u16 data_len, u32 room)
{
	u32 body = RTW_EAPOL_KEY_END - RTW_EAPOL_HDR_LEN + data_len;
	u32 len = RTW_EAPOL_KEY_END + data_len;

	if (len > room)
		len = room;	/* the key data claimed but not there: the length is not checked against it */
	memset(p, 0x5a, len);
	p[0] = 2;		/* 802.1X-2004 */
	p[1] = 3;		/* EAPOL-Key */
	p[2] = (u8)(body >> 8);
	p[3] = (u8)body;
	p[4] = 2;		/* RSN key descriptor */
	p[RTW_EAPOL_KEY_INFO_OFF] = (u8)(info >> 8);
	p[RTW_EAPOL_KEY_INFO_OFF + 1] = (u8)info;
	p[RTW_EAPOL_KEY_DATA_LEN_OFF] = (u8)(data_len >> 8);
	p[RTW_EAPOL_KEY_DATA_LEN_OFF + 1] = (u8)data_len;
	return len;
}

/* the packet cut to every length up to len: SHORT below need, want from need on */
static void cuts(const u8 *p, u32 len, u32 need, enum rtw_eapol_kind want, const char *what)
{
	u32 cut;

	for (cut = 0; cut <= len; cut++) {
		u8 *b = t_exact(p, cut);
		enum rtw_eapol_kind k = rtw_eapol_kind(b, cut);

		CHECK(k == (cut < need ? RTW_EAPOL_SHORT : want), "%s cut to %u bytes read as %d", what, cut, k);
		t_exact_free(b, cut);
	}
}

static void test_eapol_fixed(void)
{
	static const struct {
		u16 info;
		u16 data_len;
		enum rtw_eapol_kind want;
		const char *what;
	} msg[] = {
		{ 0x008a, 22, RTW_EAPOL_4WAY_1, "4-way 1/4 (PMKID in the key data)" },
		{ 0x008a, 0, RTW_EAPOL_4WAY_1, "4-way 1/4" },
		{ 0x010a, 22, RTW_EAPOL_4WAY_2, "4-way 2/4" },
		{ 0x13ca, 56, RTW_EAPOL_4WAY_3, "4-way 3/4" },
		{ 0x030a, 0, RTW_EAPOL_4WAY_4, "4-way 4/4" },
		{ 0x1382, 40, RTW_EAPOL_GROUP_1, "group 1/2" },
		{ 0x0302, 0, RTW_EAPOL_GROUP_2, "group 2/2" },
		{ 0x0089, 0, RTW_EAPOL_4WAY_1, "WPA 4-way 1/4" },
		{ 0x01c9, 24, RTW_EAPOL_4WAY_3, "WPA 4-way 3/4" },
		{ 0x0109, 0, RTW_EAPOL_4WAY_4, "WPA 4-way 4/4" },
		{ 0x0391, 32, RTW_EAPOL_GROUP_1, "WPA group 1/2" },
		{ 0x0311, 0, RTW_EAPOL_GROUP_2, "WPA group 2/2" },
		/* a key data length that the packet does not hold is not read past */
		{ 0x13ca, 0xffff, RTW_EAPOL_4WAY_3, "3/4 claiming 65535 bytes of key data" },
		{ 0x010a, 0x8000, RTW_EAPOL_4WAY_2, "2/4 claiming 32768 bytes of key data" },
	};
	u8 p[FULL];
	unsigned int i;
	u32 len;

	for (i = 0; i < ARRAY_SIZE(msg); i++) {
		len = key_frame(p, msg[i].info, msg[i].data_len, sizeof(p));
		cuts(p, len, RTW_EAPOL_KEY_END, msg[i].want, msg[i].what);
	}

	/* EAPOL-Start without a body: the header is all there is */
	memset(p, 0, 8);
	p[0] = 1;
	p[1] = 1;
	cuts(p, 8, RTW_EAPOL_HDR_LEN, RTW_EAPOL_START, "EAPOL-Start");

	/* EAP packets, of any body length */
	for (i = 0; i < 3; i++) {
		memset(p, 0x77, 40);
		p[0] = 2;
		p[1] = 0;
		p[2] = i == 2 ? 0xff : 0;
		p[3] = i ? 0xff : 0;
		cuts(p, 40, RTW_EAPOL_HDR_LEN, RTW_EAPOL_EAP, "EAP packet");
	}

	/*
	 * An EAPOL-Start with a body, a logoff, an alert: anything else is read
	 * as a key frame, so it needs a whole key descriptor first.
	 */
	for (i = 0; i < 4; i++) {
		static const u8 kind[4][2] = { { 1, 0x01 }, { 1, 0x00 }, { 2, 0x00 }, { 4, 0x00 } };

		len = key_frame(p, 0x0302, 0, sizeof(p));
		p[1] = kind[i][0];
		p[2] = kind[i][1];
		p[3] = i == 1 ? 0x01 : 0x00;
		cuts(p, len, RTW_EAPOL_KEY_END, RTW_EAPOL_GROUP_2, "EAPOL type with a body read as a key frame");
	}
}

/* the rule written out once more, from the layout of the 802.1X key descriptor */
static enum rtw_eapol_kind ref_kind(const u8 *p, u32 len)
{
	u32 info, data_len;

	if (len < 4)
		return RTW_EAPOL_SHORT;
	if (p[1] == 1 && ((p[2] << 8) | p[3]) == 0)
		return RTW_EAPOL_START;
	if (p[1] == 0)
		return RTW_EAPOL_EAP;
	if (len < 4 + 1 + 2 + 2 + 8 + 32 + 16 + 8 + 8 + 16 + 2)
		return RTW_EAPOL_SHORT;
	info = (p[4 + 1] << 8) | p[4 + 2];
	data_len = (p[4 + 95 - 2] << 8) | p[4 + 95 - 1];
	if (!(info & 0x0008))
		return info & 0x0080 ? RTW_EAPOL_GROUP_1 : RTW_EAPOL_GROUP_2;
	if (!(info & 0x0100))
		return RTW_EAPOL_4WAY_1;
	if (!data_len)
		return RTW_EAPOL_4WAY_4;
	return info & 0x0080 ? RTW_EAPOL_4WAY_3 : RTW_EAPOL_4WAY_2;
}

static void test_eapol_random(unsigned long iters, struct t_rng *r)
{
	u8 p[FULL];
	unsigned long it;
	u32 len, i;

	for (it = 0; it < iters; it++) {
		len = t_below(r, sizeof(p) + 1);
		for (i = 0; i < len; i++)
			p[i] = (u8)t_rand(r);
		/* make the interesting branches likely */
		if (len > 1 && t_below(r, 2))
			p[1] = (u8)t_below(r, 4);
		if (len > 3 && t_below(r, 4) == 0)
			p[2] = p[3] = 0;
		if (len > RTW_EAPOL_KEY_DATA_LEN_OFF + 1 && t_below(r, 4) == 0)
			p[RTW_EAPOL_KEY_DATA_LEN_OFF] = p[RTW_EAPOL_KEY_DATA_LEN_OFF + 1] = 0;
		{
			u8 *b = t_exact(p, len);

			CHECK(rtw_eapol_kind(b, len) == ref_kind(p, len), "random packet of %u bytes classified wrong", len);
			t_exact_free(b, len);
		}
		/*
		 * The TX path (update_attrib()) hands over the first
		 * RTW_EAPOL_KEY_END bytes of a packet and no more: the message
		 * is the same one, told from those alone.
		 */
		if (len > RTW_EAPOL_KEY_END) {
			u8 *b = t_exact(p, RTW_EAPOL_KEY_END);

			CHECK(rtw_eapol_kind(b, RTW_EAPOL_KEY_END) == ref_kind(p, len),
			      "packet of %u bytes is another message by its first %u", len, (u32)RTW_EAPOL_KEY_END);
			t_exact_free(b, RTW_EAPOL_KEY_END);
		}
	}
}

void test_eapol(unsigned long iters, u64 seed)
{
	struct t_rng r = { seed ? seed : 0x2545f4914f6cdd1dULL };

	test_eapol_fixed();
	test_eapol_random(iters, &r);
}
