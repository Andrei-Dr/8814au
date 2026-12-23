// SPDX-License-Identifier: GPL-2.0
/*
 * The 802.11 header classifier and address accessors (include/rtw_rx_frame.h)
 * for every frame control value at every length around the header sizes.
 *
 * Each frame lives in a heap buffer of its exact length. What the classifier
 * accepts is then read the way the driver's RX path reads it (header, fixed
 * fields, the 8 bytes behind a protected data header), so accepting a frame
 * that is too short for its own type is a sanitizer report. The expected
 * result comes from a second reading of the 802.11 header rules (want_*).
 */
#include "t.h"
#include "rtw_rx_frame.h"

/* fixed fields the management handlers read behind the 24-byte header */
static unsigned int want_mgmt_fixed(unsigned int stype4)
{
	switch (stype4) {
	case 0: return 4;	/* association request */
	case 1: case 3: return 6;	/* (re)association response */
	case 2: return 10;	/* reassociation request */
	case 5: case 8: return 12;	/* probe response, beacon */
	case 6: return 10;	/* timing advertisement */
	case 10: case 12: return 2;	/* disassociation, deauthentication */
	case 11: return 6;	/* authentication */
	case 13: case 14: return 1;	/* action */
	default: return 0;
	}
}

struct want {
	enum rtw_rx_hdr_res res;
	unsigned int hdrlen;	/* when OK */
	unsigned int need;	/* bytes the RX path reads when OK */
};

/*
 * a2_group: the group bit of address 2, when the frame holds it. No station
 * sends a management or data frame from a group address, so such a frame is
 * refused once it is whole; a control frame's bit there is bandwidth
 * signaling, not a group address.
 */
static void want_hdr(unsigned int fc0, unsigned int fc1, unsigned int len, int a2_group, struct want *w)
{
	unsigned int type = (fc0 >> 2) & 3, st = fc0 >> 4;

	memset(w, 0, sizeof(*w));
	if (len < 10) {
		w->res = RTW_RX_HDR_SHORT;
		return;
	}
	if (fc0 & 3) {
		w->res = RTW_RX_HDR_VERSION;
		return;
	}
	switch (type) {
	case 1:	/* control */
		if (st == 12 || st == 13 || st == 7)
			w->hdrlen = 10;	/* CTS, ACK, control wrapper: RA only */
		else if (st == 8)
			w->hdrlen = 20;	/* BAR: + control and starting sequence */
		else
			w->hdrlen = 16;
		w->need = w->hdrlen;
		w->res = len < w->hdrlen ? RTW_RX_HDR_SHORT : RTW_RX_HDR_OK;
		break;
	case 0:	/* management */
		w->hdrlen = (fc1 & 0x80) ? 28 : 24;	/* +HTC: HT Control behind the header */
		w->need = w->hdrlen + want_mgmt_fixed(st);
		w->res = len < 24 ? RTW_RX_HDR_SHORT : len < w->need ? RTW_RX_HDR_MGMT_SHORT
			 : a2_group ? RTW_RX_HDR_GROUP_TA : RTW_RX_HDR_OK;
		break;
	case 2:	/* data */
		w->hdrlen = 24;
		if ((fc1 & 3) == 3)
			w->hdrlen += 6;
		if (st & 8) {
			w->hdrlen += 2;
			if (fc1 & 0x80)
				w->hdrlen += 4;
		}
		w->need = w->hdrlen + ((fc1 & 0x40) ? 8 : 0);
		w->res = len < 24 ? RTW_RX_HDR_SHORT : len < w->need ? RTW_RX_HDR_DATA_SHORT
			 : a2_group ? RTW_RX_HDR_GROUP_TA : RTW_RX_HDR_OK;
		break;
	default:
		w->res = RTW_RX_HDR_TYPE;
	}
}

static void one(unsigned int fc0, unsigned int fc1, unsigned int len, struct t_rng *r)
{
	u8 raw[80];
	u8 *f;
	struct rtw_rx_hdr h;
	struct want w;
	enum rtw_rx_hdr_res res;
	const u8 *p;
	unsigned int i;

	for (i = 0; i < len; i++)
		raw[i] = (u8)t_rand(r);
	raw[0] = (u8)fc0;
	raw[1] = (u8)fc1;
	f = t_exact(raw, len);

	memset(&h, 0xa5, sizeof(h));
	/* the driver never calls it on fewer than 2 bytes; the buffer still holds what len says */
	res = len >= 2 ? rtw_rx_hdr_parse(f, len, &h) : RTW_RX_HDR_SHORT;
	want_hdr(fc0, fc1, len, len >= 16 && (raw[10] & 1), &w);
	CHECK(res == w.res, "fc %02x %02x len %u: result %d, want %d", fc0, fc1, len, res, w.res);
	if (res == RTW_RX_HDR_OK) {
		CHECK(h.hdrlen == w.hdrlen, "fc %02x %02x len %u: hdrlen %u, want %u", fc0, fc1, len, h.hdrlen, w.hdrlen);
		CHECK(h.hdrlen <= len && w.need <= len, "fc %02x %02x: accepted at %u bytes, needs %u", fc0, fc1, len, w.need);
		CHECK(h.type == (fc0 & 0x0c) && h.stype == (fc0 & 0xf0), "type/subtype");
		CHECK(h.to_ds == (fc1 & 1) && h.from_ds == ((fc1 >> 1) & 1)
			&& h.prot == ((fc1 >> 6) & 1) && h.order == ((fc1 >> 7) & 1), "frame control flags");
		CHECK(h.qos == ((fc0 & 0x0c) == 0x08 && (fc0 & 0x80)), "qos flag");
		/* what the RX path reads once the classifier said yes */
		t_touch(f, w.need);
		if (h.type == RTW_RX_FTYPE_DATA && h.qos)
			t_touch(f + h.hdrlen - (h.order ? 6 : 2), 2);	/* QoS control */
	}

	/* the accessors stand alone: any frame, any length of at least the frame control */
	if (len >= 2) {
		p = rtw_rx_frame_ta(f, len);
		if (p) {
			CHECK(p == f + 10 && len >= 16, "transmitter address of a %u-byte frame", len);
			CHECK(!((fc0 & 0x0c) == 0x04 && ((fc0 >> 4) == 12 || (fc0 >> 4) == 13 || (fc0 >> 4) == 7)),
				"transmitter address of fc %02x", fc0);
			t_touch(p, 6);
			if ((fc0 & 0x0c) == 0x04) {
				u8 peer[6];

				/* a control frame's sender: the address without the bandwidth signaling bit */
				rtw_rx_ctrl_frame_peer(f, peer);
				CHECK(peer[0] == (p[0] & 0xfe) && !memcmp(peer + 1, p + 1, 5),
					"sender of control frame fc %02x", fc0);
			}
		} else {
			CHECK(len < 16 || ((fc0 & 0x0c) == 0x04 && ((fc0 >> 4) == 12 || (fc0 >> 4) == 13 || (fc0 >> 4) == 7)),
				"no transmitter address: fc %02x len %u", fc0, len);
		}
		p = rtw_rx_frame_bssid(f, len);
		if (p) {
			unsigned int ds = fc1 & 3;

			CHECK(len >= 24 && ((fc0 & 0x0c) == 0x00 || (fc0 & 0x0c) == 0x08), "BSSID of fc %02x len %u", fc0, len);
			CHECK(p == f + (ds == 0 ? 16 : ds == 2 ? 10 : 4), "BSSID position, ds %u", ds);
			t_touch(p, 6);
		} else {
			CHECK(len < 24 || ((fc0 & 0x0c) != 0x00 && (fc0 & 0x0c) != 0x08), "no BSSID: fc %02x len %u", fc0, len);
		}
	}
	t_exact_free(f, len);
}

/*
 * The minimum body of an action frame per category and action: what the
 * driver's handlers read at fixed offsets (written out here once more from
 * the handlers, not from the function).
 */
static void test_action_min(void)
{
	unsigned int cat, act;

	CHECK(rtw_rx_action_min_body(3, 0) == 9 && rtw_rx_action_min_body(3, 1) == 9, "ADDBA frames need 9 bytes of body");
	CHECK(rtw_rx_action_min_body(3, 2) == 6, "DELBA needs 6 bytes of body");
	CHECK(rtw_rx_action_min_body(4, 0) == 5, "20/40 coexistence needs 5 bytes of body");
	CHECK(rtw_rx_action_min_body(4, 9) == 8, "public vendor action needs 8 bytes of body");
	CHECK(rtw_rx_action_min_body(4, 10) == 3 && rtw_rx_action_min_body(4, 4) == 3, "public action needs its dialog token");
	CHECK(rtw_rx_action_min_body(5, 0) == 10, "radio measurement request needs its repetitions and a measurement request element's header");
	CHECK(rtw_rx_action_min_body(5, 1) == 8, "radio measurement report needs a measurement report element's header");
	CHECK(rtw_rx_action_min_body(5, 2) == 5, "link measurement request needs its two transmit powers");
	CHECK(rtw_rx_action_min_body(5, 3) == 11, "link measurement report needs its TPC report, antennas, RCPI and RSNI");
	CHECK(rtw_rx_action_min_body(5, 4) == 3 && rtw_rx_action_min_body(5, 5) == 3 && rtw_rx_action_min_body(5, 9) == 3,
	      "every other radio measurement action needs its dialog token");
	CHECK(rtw_rx_action_min_body(7, 1) == 3 && rtw_rx_action_min_body(21, 2) == 3, "HT and VHT actions need one byte behind the action code");
	CHECK(rtw_rx_action_min_body(8, 0) == 4, "SA query needs its transaction ID");
	CHECK(rtw_rx_action_min_body(0x7f, 0) == 7, "vendor action needs OUI, subtype and dialog token");
	CHECK(rtw_rx_action_min_body(0, 4) == 2, "spectrum management needs the action code");
	/* no category gets by with the category byte alone, and none asks for more than a short frame can hold */
	for (cat = 0; cat < 256; cat++)
		for (act = 0; act < 256; act++)
			CHECK(rtw_rx_action_min_body((u8)cat, (u8)act) >= 2 && rtw_rx_action_min_body((u8)cat, (u8)act) <= 11,
			      "category %u action %u: minimum body %u", cat, act, rtw_rx_action_min_body((u8)cat, (u8)act));
}

/*
 * The question asked of an action frame before its fixed part is read
 * (received ones in OnAction(), ones to be sent in rtw_p2p_check_frames()
 * and rtw_xframe_del_wfd_ie()): the answer for a body of every length up to
 * past the longest minimum, from a buffer of exactly that length, so that
 * asking does not itself read an action code that is not there.
 */
static void test_action_body_ok(void)
{
	static const u8 p2p_pub[] = { 4, 9, 0x50, 0x6f, 0x9a, 0x09, 0, 1 };	/* GO negotiation request, token 1 */
	static const u8 p2p_act[] = { 0x7f, 0x50, 0x6f, 0x9a, 0x09, 1, 1 };	/* presence request, token 1 */
	unsigned int cat, act, n;
	u8 src[12], *b;

	for (cat = 0; cat < 256; cat++)
		for (act = 0; act < 16; act++)
			for (n = 0; n <= 12; n++) {
				int want = n >= 2 && n >= rtw_rx_action_min_body((u8)cat, (u8)act);

				memset(src, 0, sizeof(src));
				src[0] = (u8)cat;
				src[1] = (u8)act;
				b = t_exact(src, n);
				CHECK(rtw_rx_action_body_ok(b, n) == want, "category %u action %u, %u bytes of body: %d",
				      cat, act, n, rtw_rx_action_body_ok(b, n));
				t_exact_free(b, n);
			}

	/* the two frames the Wi-Fi Direct code reads up to the dialog token: whole, and one byte short */
	b = t_exact(p2p_pub, sizeof(p2p_pub));
	CHECK(rtw_rx_action_body_ok(b, sizeof(p2p_pub)), "public vendor action with its dialog token refused");
	t_exact_free(b, sizeof(p2p_pub));
	b = t_exact(p2p_pub, sizeof(p2p_pub) - 1);
	CHECK(!rtw_rx_action_body_ok(b, sizeof(p2p_pub) - 1), "public vendor action without its dialog token taken");
	t_exact_free(b, sizeof(p2p_pub) - 1);
	b = t_exact(p2p_act, sizeof(p2p_act));
	CHECK(rtw_rx_action_body_ok(b, sizeof(p2p_act)), "Wi-Fi Direct action with its dialog token refused");
	t_exact_free(b, sizeof(p2p_act));
	b = t_exact(p2p_act, sizeof(p2p_act) - 1);
	CHECK(!rtw_rx_action_body_ok(b, sizeof(p2p_act) - 1), "Wi-Fi Direct action without its dialog token taken");
	t_exact_free(b, sizeof(p2p_act) - 1);
}

/*
 * A presence request is answered only by a group owner, and only to one of
 * its associated stations: no P2P, a P2P device or client, and a group
 * owner asked by a stranger send nothing.
 */
static void test_p2p_presence(void)
{
	unsigned int m;

	/* P2P never set up (role none, state none), the sender associated or not */
	CHECK(!rtw_rx_p2p_presence_answered(0, 1, 0), "a stranger answered by an interface without P2P");
	CHECK(!rtw_rx_p2p_presence_answered(0, 1, 1), "an associated station answered by an interface without P2P");
	/* a P2P device or client (not the owner) */
	CHECK(!rtw_rx_p2p_presence_answered(0, 0, 0), "a stranger answered by a P2P device or client");
	CHECK(!rtw_rx_p2p_presence_answered(0, 0, 1), "a station answered by a P2P device or client");
	/* the group owner */
	CHECK(!rtw_rx_p2p_presence_answered(1, 0, 0), "a stranger answered by the group owner");
	CHECK(rtw_rx_p2p_presence_answered(1, 0, 1), "an associated station not answered by the group owner");
	/* a group owner role left over in P2P state none */
	CHECK(!rtw_rx_p2p_presence_answered(1, 1, 1), "answered in P2P state none");

	for (m = 0; m < 8; m++) {
		int go = m & 1, none = !!(m & 2), assoc = !!(m & 4);

		CHECK(rtw_rx_p2p_presence_answered(go, none, assoc) == (go && !none && assoc),
		      "role GO %d, state none %d, sender associated %d", go, none, assoc);
	}
}

/*
 * A management frame with the Order bit: 4 bytes of HT Control sit between
 * the header and the body. The fixed fields are counted behind them, and
 * rtw_rx_mgmt_strip_htc() leaves the frame every handler expects.
 */
static void test_mgmt_htc(void)
{
	/* an SA Query request (category 8, action 0, transaction ID) and a protected deauthentication */
	static const u8 action[] = {
		0xd0, 0x00, 0x3c, 0x00, 1, 1, 1, 1, 1, 1, 2, 2, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 0x10, 0x00,
		8, 0, 0xab, 0xcd,
	};
	static const u8 deauth[] = {
		0xc0, 0x40, 0x3c, 0x00, 1, 1, 1, 1, 1, 1, 2, 2, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 0x20, 0x00,
		1, 0, 0, 0x20, 0, 0, 0, 0,		/* CCMP header */
		0x11, 0x22,				/* reason, encrypted */
		9, 9, 9, 9, 9, 9, 9, 9,			/* MIC */
	};
	static const struct { const u8 *f; unsigned int len, fixed; } v[] = {
		{ action, sizeof(action), 1 }, { deauth, sizeof(deauth), 2 },
	};
	static const u8 htc[4] = { 0xde, 0xad, 0xbe, 0xef };
	struct rtw_rx_hdr h = { 0 };
	u8 raw[64];
	unsigned int i, n;
	u8 *f;

	for (i = 0; i < 2; i++) {
		memcpy(raw, v[i].f, 24);
		raw[1] |= 0x80;
		memcpy(raw + 24, htc, 4);
		memcpy(raw + 28, v[i].f + 24, v[i].len - 24);
		n = v[i].len + 4;

		f = t_exact(raw, n);
		CHECK(rtw_rx_hdr_parse(f, n, &h) == RTW_RX_HDR_OK && h.hdrlen == 28 && h.order == 1,
		      "+HTC management frame %u: hdrlen %u", i, h.hdrlen);
		rtw_rx_mgmt_strip_htc(f);
		CHECK(f[RTW_RX_HTC_LEN + 1] == (v[i].f[1] | 0x80), "the Order bit stays for the MIC: %02x", f[RTW_RX_HTC_LEN + 1]);
		rtw_rx_mgmt_clear_order(f + RTW_RX_HTC_LEN);
		CHECK(memcmp(f + RTW_RX_HTC_LEN, v[i].f, v[i].len) == 0, "+HTC management frame %u, stripped, is the plain one", i);
		t_exact_free(f, n);

		/* the fixed fields are counted behind the HT Control field */
		f = t_exact(raw, 28 + v[i].fixed);
		CHECK(rtw_rx_hdr_parse(f, 28 + v[i].fixed, &h) == RTW_RX_HDR_OK, "+HTC frame %u with its fixed fields", i);
		t_exact_free(f, 28 + v[i].fixed);
		f = t_exact(raw, 28 + v[i].fixed - 1);
		CHECK(rtw_rx_hdr_parse(f, 28 + v[i].fixed - 1, &h) == RTW_RX_HDR_MGMT_SHORT,
		      "+HTC frame %u one byte short of its fixed fields", i);
		t_exact_free(f, 28 + v[i].fixed - 1);
		f = t_exact(raw, 27);
		CHECK(rtw_rx_hdr_parse(f, 27, &h) == RTW_RX_HDR_MGMT_SHORT, "+HTC frame %u cut inside the HT Control field", i);
		t_exact_free(f, 27);
	}
}

/*
 * Frames that name a group address as their transmitter (review C3-4). The
 * station table keeps the broadcast entry under such an address, so a lookup
 * by one handed that entry to a handler as the sender: an authentication
 * frame from 01:00:00:00:00:00 with sequence 2 made an AP free its broadcast
 * entry, and an unprotected channel switch from a group address moved a
 * station with management frame protection off its channel. Both are refused
 * whole, as is any data frame from a group address; the same frames from an
 * individual address, and a control frame with the bandwidth signaling bit in
 * its transmitter address, are taken.
 */
static void test_group_ta(void)
{
	/* authentication: A1 the AP, A2 a group address, A3 the AP; open system, sequence 2, status 0 */
	static const u8 auth[] = {
		0xb0, 0x00, 0x00, 0x00, 2, 0, 0, 0, 0, 0xa1, 0x01, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0xa1, 0x00, 0x00,
		0x00, 0x00, 0x02, 0x00, 0x00, 0x00,
	};
	/* spectrum management, channel switch: mode 1, channel 149, count 1, as its element */
	static const u8 csa[] = {
		0xd0, 0x00, 0x00, 0x00, 2, 0, 0, 0, 0, 0xb1, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 2, 0, 0, 0, 0, 0xa1, 0x10, 0x00,
		0x00, 0x04, 0x25, 0x03, 0x01, 0x95, 0x01,
	};
	/* data to the AP (To DS) from a group address, an LLC header behind it */
	static const u8 data[] = {
		0x08, 0x01, 0x00, 0x00, 2, 0, 0, 0, 0, 0xa1, 0x33, 0x33, 0, 0, 0, 1, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x20, 0x00,
		0xaa, 0xaa, 0x03, 0, 0, 0, 0x08, 0x00,
	};
	/* RTS with the bandwidth signaling bit in its transmitter address */
	static const u8 rts[] = { 0xb4, 0x00, 0x00, 0x00, 2, 0, 0, 0, 0, 0xa1, 0x03, 0, 0, 0, 0, 0xc1 };
	static const struct { const u8 *f; unsigned int len; const char *what; } v[] = {
		{ auth, sizeof(auth), "authentication" }, { csa, sizeof(csa), "channel switch" },
		{ data, sizeof(data), "data" },
	};
	struct rtw_rx_hdr h;
	unsigned int i;
	u8 raw[64];
	u8 *f;

	for (i = 0; i < sizeof(v) / sizeof(v[0]); i++) {
		f = t_exact(v[i].f, v[i].len);
		CHECK(rtw_rx_hdr_parse(f, v[i].len, &h) == RTW_RX_HDR_GROUP_TA, "%s frame from a group address taken", v[i].what);
		t_exact_free(f, v[i].len);

		/* the same frame from an individual address */
		memcpy(raw, v[i].f, v[i].len);
		raw[10] = 0x02;
		f = t_exact(raw, v[i].len);
		CHECK(rtw_rx_hdr_parse(f, v[i].len, &h) == RTW_RX_HDR_OK, "%s frame from an individual address refused", v[i].what);
		t_exact_free(f, v[i].len);
	}

	f = t_exact(rts, sizeof(rts));
	CHECK(rtw_rx_hdr_parse(f, sizeof(rts), &h) == RTW_RX_HDR_OK, "RTS with bandwidth signaling refused");
	t_exact_free(f, sizeof(rts));
}

void test_hdr(u64 seed)
{
	test_mgmt_htc();
	test_group_ta();
	struct t_rng r = { seed ? seed : 0x243f6a8885a308d3ULL };
	unsigned int fc0, fc1, len;

	test_action_min();
	test_action_body_ok();
	test_p2p_presence();

	/* every frame control, every length up to past the longest header + fixed fields */
	for (fc0 = 0; fc0 < 256; fc0++)
		for (fc1 = 0; fc1 < 256; fc1++)
			for (len = 0; len <= 48; len++)
				one(fc0, fc1, len, &r);
}
