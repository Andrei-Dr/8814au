// SPDX-License-Identifier: GPL-2.0
/*
 * The walks over the elements of a management frame and over the
 * attributes inside a vendor element (include/rtw_rx_ie.h): whatever the
 * lengths in the buffer say, nothing outside the buffer is read or handed
 * out, every walk ends, and what a sender builds is read back. And the
 * rules of the same header that say what a station's link does with the
 * width its AP's beacon gives.
 */
#include "t.h"
#include "rtw_rx_ie.h"

struct el {
	u16 id;
	u16 len;
	u8 fill;
};

static u32 build_ies(u8 *buf, const struct el *e, unsigned int n)
{
	u32 pos = 0;
	unsigned int i;

	for (i = 0; i < n; i++) {
		buf[pos++] = (u8)e[i].id;
		buf[pos++] = (u8)e[i].len;
		memset(buf + pos, e[i].fill, e[i].len);
		pos += e[i].len;
	}
	return pos;
}

static u32 build_attrs(u8 *buf, enum rtw_attr_kind kind, const struct el *e, unsigned int n)
{
	u32 pos = 0;
	unsigned int i;

	for (i = 0; i < n; i++) {
		switch (kind) {
		case RTW_ATTR_WPS:
			buf[pos++] = (u8)(e[i].id >> 8);
			buf[pos++] = (u8)e[i].id;
			buf[pos++] = (u8)(e[i].len >> 8);
			buf[pos++] = (u8)e[i].len;
			break;
		case RTW_ATTR_P2P:
			buf[pos++] = (u8)e[i].id;
			buf[pos++] = (u8)e[i].len;
			buf[pos++] = (u8)(e[i].len >> 8);
			break;
		default:
			buf[pos++] = (u8)e[i].id;
			buf[pos++] = (u8)(e[i].len >> 8);
			buf[pos++] = (u8)e[i].len;
			break;
		}
		memset(buf + pos, e[i].fill, e[i].len);
		pos += e[i].len;
	}
	return pos;
}

/* walk an exact-size copy; every span must lie inside it; returns the number of elements */
static unsigned int walk_ies(const u8 *src, u32 len, struct rtw_ie *out, unsigned int max, u8 **keep)
{
	u8 *b = t_exact(src, len);
	struct rtw_ie_iter it;
	struct rtw_ie ie;
	unsigned int n = 0;

	rtw_ie_iter_init(&it, b, len);
	while (rtw_ie_next(&it, &ie)) {
		CHECK(ie.start >= b && ie.data == ie.start + 2 && ie.data + ie.len <= b + len, "element %u outside the buffer", n);
		CHECK(ie.id == ie.start[0] && ie.len == ie.start[1], "element %u: ID or length not the buffer's", n);
		t_touch(ie.start, 2u + ie.len);
		if (n < max)
			out[n] = ie;
		if (++n > len) {
			CHECK(0, "the element walk does not end");
			break;
		}
	}
	CHECK(!rtw_ie_next(&it, &ie), "the element walk goes on after its end");
	if (keep)
		*keep = b;
	else
		t_exact_free(b, len);
	return n;
}

static unsigned int walk_attrs(const u8 *src, u32 len, enum rtw_attr_kind kind, struct rtw_attr *out, unsigned int max, u8 **keep)
{
	u32 hdr = kind == RTW_ATTR_WPS ? 4 : 3;
	u8 *b = t_exact(src, len);
	struct rtw_ie_iter it;
	struct rtw_attr a;
	unsigned int n = 0;

	rtw_ie_iter_init(&it, b, len);
	while (rtw_attr_next(&it, kind, &a)) {
		CHECK(a.start >= b && a.data == a.start + hdr && a.data + a.len <= b + len && a.total == hdr + a.len,
		      "attribute %u outside the buffer", n);
		t_touch(a.start, a.total);
		if (n < max)
			out[n] = a;
		if (++n > len) {
			CHECK(0, "the attribute walk does not end");
			break;
		}
	}
	CHECK(!rtw_attr_next(&it, kind, &a), "the attribute walk goes on after its end");
	if (keep)
		*keep = b;
	else
		t_exact_free(b, len);
	return n;
}

static void test_ie_fixed(void)
{
	static const struct el e[4] = { { 0, 5, 0x11 }, { 221, 9, 0x22 }, { 48, 0, 0 }, { 221, 255, 0x33 } };
	static const u8 oui[4] = { 0x00, 0x50, 0xf2, 0x04 };
	u8 buf[600], dst[8];
	struct rtw_ie out[8], ie;
	u32 len, cut;
	u8 *keep;
	unsigned int n;

	len = build_ies(buf, e, 4);
	n = walk_ies(buf, len, out, 8, &keep);
	CHECK(n == 4 && out[0].len == 5 && out[1].id == 221 && out[2].len == 0 && out[3].len == 255 && out[3].data[254] == 0x33,
	      "four elements read as %u", n);
	t_exact_free(keep, len);

	/* cut anywhere: only whole elements in front of the cut */
	for (cut = 0; cut < len; cut++) {
		unsigned int want = cut >= 7 + 11 + 2 ? 3 : cut >= 7 + 11 ? 2 : cut >= 7 ? 1 : 0;

		n = walk_ies(buf, cut, out, 8, NULL);
		CHECK(n == want, "cut at %u: %u elements, want %u", cut, n, want);
	}
	CHECK(walk_ies(buf, 0, out, 8, NULL) == 0 && walk_ies(buf, 1, out, 8, NULL) == 0, "an element found in less than a header");

	/* a NULL buffer is an empty one */
	CHECK(!rtw_ie_find(NULL, 100, 0, NULL, 0, &ie), "an element found in no buffer");

	/* find: by ID, the first one */
	CHECK(rtw_ie_find(buf, len, 221, NULL, 0, &ie) && ie.len == 9, "first vendor element not found");
	CHECK(rtw_ie_find(buf, len, 48, NULL, 0, &ie) && ie.len == 0, "empty element not found");
	CHECK(!rtw_ie_find(buf, len, 7, NULL, 0, &ie), "absent element found");
	/* find: by ID and the start of the body */
	memcpy(buf + 7 + 11 + 2 + 2, oui, 4);
	CHECK(rtw_ie_find(buf, len, 221, oui, 4, &ie) && ie.len == 255, "vendor element not found by its OUI");
	/* an element too short to hold the OUI is not compared (its neighbor's bytes are not its own) */
	buf[0] = 221;
	buf[1] = 3;
	memcpy(buf + 2, oui, 3);
	buf[5] = oui[3];	/* the next element's ID byte happens to complete the OUI */
	CHECK(rtw_ie_find(buf, 5, 221, oui, 4, &ie) == 0, "OUI compared past the end of a 3-byte element");
	{
		u8 *b = t_exact(buf, 5);

		CHECK(rtw_ie_find(b, 5, 221, oui, 4, &ie) == 0, "OUI compared past the end of the buffer");
		t_exact_free(b, 5);
	}
	/* an element whose length reaches past the buffer is not found, whatever its ID */
	buf[0] = 221;
	buf[1] = 200;
	CHECK(!rtw_ie_find(buf, 100, 221, NULL, 0, &ie), "an element longer than the buffer found");

	/* copies out know their destination */
	memset(dst, 0xee, sizeof(dst));
	CHECK(rtw_ie_copy_out(dst, 4, buf, 4) && dst[3] == buf[3] && dst[4] == 0xee, "a copy that fits refused or overran");
	CHECK(!rtw_ie_copy_out(dst, 4, buf + 8, 5) && dst[0] == buf[0], "a copy that does not fit was made");
	CHECK(rtw_ie_copy_out(dst, RTW_IE_DST_UNKNOWN, buf, 8), "a copy to a destination of unknown size refused");
}

static void test_attr_fixed(void)
{
	static const struct el e[3] = { { 0x1041, 1, 0x44 }, { 0x1011, 20, 0x55 }, { 0x1008, 2, 0x66 } };
	static const enum rtw_attr_kind kinds[3] = { RTW_ATTR_WPS, RTW_ATTR_P2P, RTW_ATTR_WFD };
	u8 buf[200];
	struct rtw_attr out[8], a;
	unsigned int k, n;
	u32 len, cut, hdr;
	u8 *keep;

	for (k = 0; k < 3; k++) {
		hdr = kinds[k] == RTW_ATTR_WPS ? 4 : 3;
		len = build_attrs(buf, kinds[k], e, 3);
		n = walk_attrs(buf, len, kinds[k], out, 8, &keep);
		CHECK(n == 3 && out[0].len == 1 && out[1].len == 20 && out[2].len == 2 && out[1].data[19] == 0x55,
		      "kind %u: three attributes read as %u", k, n);
		CHECK(out[1].id == (kinds[k] == RTW_ATTR_WPS ? 0x1011 : 0x11), "kind %u: attribute ID read as %x", k, out[1].id);
		t_exact_free(keep, len);

		for (cut = 0; cut < len; cut++) {
			unsigned int want = cut >= 2 * hdr + 21 ? 2 : cut >= hdr + 1 ? 1 : 0;

			n = walk_attrs(buf, cut, kinds[k], out, 8, NULL);
			CHECK(n == want, "kind %u cut at %u: %u attributes, want %u", k, cut, n, want);
		}
		CHECK(rtw_attr_find(buf, len, kinds[k], kinds[k] == RTW_ATTR_WPS ? 0x1008 : 0x08, &a) && a.len == 2,
		      "kind %u: last attribute not found", k);
		CHECK(!rtw_attr_find(buf, len, kinds[k], 0x99, &a), "kind %u: absent attribute found", k);

		/*
		 * Lengths near 65535: with 16-bit arithmetic "header plus
		 * length" wraps to 0, 1 or 2 and a walk stands still or
		 * steps into the attribute's own header.
		 */
		for (n = 0xfff0; n <= 0xffff; n++) {
			memset(buf, 0, sizeof(buf));
			switch (kinds[k]) {
			case RTW_ATTR_WPS: buf[0] = 0; buf[1] = 0x77; buf[2] = (u8)(n >> 8); buf[3] = (u8)n; break;
			case RTW_ATTR_P2P: buf[0] = 0x77; buf[1] = (u8)n; buf[2] = (u8)(n >> 8); break;
			default: buf[0] = 0x77; buf[1] = (u8)(n >> 8); buf[2] = (u8)n; break;
			}
			CHECK(walk_attrs(buf, sizeof(buf), kinds[k], out, 8, NULL) == 0, "kind %u: attribute of %u bytes walked in a 200-byte buffer", k, n);
			CHECK(!rtw_attr_find(buf, sizeof(buf), kinds[k], 0x01, &a), "kind %u: something found behind an attribute of %u bytes", k, n);
		}
	}
}

static void test_ie_random(unsigned long iters, struct t_rng *r)
{
	static u8 buf[2048];
	struct el e[6];
	struct rtw_ie ies[6];
	struct rtw_attr attrs[6];
	unsigned long it;
	unsigned int n, i, got;
	u32 len;
	u8 *keep;

	for (it = 0; it < iters; it++) {
		enum rtw_attr_kind kind = (enum rtw_attr_kind)t_below(r, 3);

		n = 1 + t_below(r, 6);
		for (i = 0; i < n; i++) {
			e[i].id = (u16)t_rand(r);
			e[i].len = (u16)t_below(r, 256);
			e[i].fill = (u8)t_rand(r);
		}
		len = build_ies(buf, e, n);
		got = walk_ies(buf, len, ies, 6, &keep);
		CHECK(got == n, "%u elements built, %u read", n, got);
		for (i = 0; got == n && i < n; i++)
			CHECK(ies[i].id == (u8)e[i].id && ies[i].len == e[i].len
			      && (!e[i].len || (ies[i].data[0] == e[i].fill && ies[i].data[e[i].len - 1] == e[i].fill)),
			      "element %u read back wrong", i);
		t_exact_free(keep, len);

		len = build_attrs(buf, kind, e, n);
		got = walk_attrs(buf, len, kind, attrs, 6, &keep);
		CHECK(got == n, "kind %u: %u attributes built, %u read", (unsigned int)kind, n, got);
		for (i = 0; got == n && i < n; i++)
			CHECK(attrs[i].id == (kind == RTW_ATTR_WPS ? e[i].id : (u8)e[i].id) && attrs[i].len == e[i].len,
			      "attribute %u read back wrong", i);
		t_exact_free(keep, len);

		/* anything at all: the sanitizer and the walkers' own checks watch */
		len = t_below(r, 300);
		for (i = 0; i < len; i++)
			buf[i] = (u8)t_rand(r);
		walk_ies(buf, len, ies, 6, NULL);
		walk_attrs(buf, len, kind, attrs, 6, NULL);
		{
			u8 *b = t_exact(buf, len);
			struct rtw_ie ie;
			struct rtw_attr a;

			if (rtw_ie_find(b, len, (u8)t_rand(r), buf, t_below(r, 6), &ie))
				t_touch(ie.start, 2u + ie.len);
			if (rtw_attr_find(b, len, kind, (u16)t_below(r, 300), &a))
				t_touch(a.start, a.total);
			t_exact_free(b, len);
		}
	}
}

/*
 * The elements behind the fixed fields of a beacon whose last element is
 * the WMM parameter element (26 bytes), with a WPA element in front of it
 * or not. In front of both: SSID, rates, DS parameter set, TIM.
 */
static u32 build_wmm_last(u8 *buf, int with_wpa)
{
	static const u8 head[] = {
		0, 8, 'r', 't', 'w', '-', 't', 'e', 's', 't',
		1, 8, 0x82, 0x84, 0x8b, 0x96, 0x0c, 0x12, 0x18, 0x24,
		3, 1, 6,
		5, 4, 0, 1, 0, 0,
	};
	static const u8 wpa[] = {
		221, 22, 0x00, 0x50, 0xf2, 0x01, 1, 0, 0x00, 0x50, 0xf2, 2, 1, 0,
		0x00, 0x50, 0xf2, 2, 1, 0, 0x00, 0x50, 0xf2, 2,
	};
	static const u8 wmm[] = {
		221, 24, 0x00, 0x50, 0xf2, 0x02, 0x01, 0x01, 0x80, 0,
		0x03, 0xa4, 0x00, 0x00, 0x27, 0xa4, 0x00, 0x00,
		0x42, 0x43, 0x5e, 0x00, 0x62, 0x32, 0x2f, 0x00,
	};
	u32 len = 0;

	memcpy(buf, head, sizeof(head));
	len += sizeof(head);
	if (with_wpa) {
		memcpy(buf + len, wpa, sizeof(wpa));
		len += sizeof(wpa);
	}
	memcpy(buf + len, wmm, sizeof(wmm));
	return len + sizeof(wmm);
}

/*
 * How rtw_check_beacon_data() and issue_asocrsp() look for the WMM
 * parameter element: rtw_get_ie() for the next vendor element, from p,
 * with what is left from p to the end of the elements as its limit.
 */
static const u8 *wmm_search(const u8 *ies, u32 len)
{
	static const u8 wmm_oui[6] = { 0x00, 0x50, 0xf2, 0x02, 0x01, 0x01 };
	const u8 *p = ies, *end = ies + len;
	struct rtw_ie ie;

	for (;;) {
		if (!rtw_ie_find(p, (u32)(end - p), 221, NULL, 0, &ie))
			return NULL;
		if (ie.len >= 6 && !memcmp(ie.data, wmm_oui, 6))
			return ie.start;
		if (ie.len == 0)
			return NULL;
		p = ie.data + ie.len;
	}
}

/*
 * The limit those loops passed before: "IELength - 12 - (ie_len + 2)", with
 * ie_len the length of the element found on the pass before (0 on the
 * first). len is IELength - 12, the length of the elements.
 */
static u32 wmm_old_limit(u32 len, u32 prev_ie_len)
{
	return len - (prev_ie_len + 2);
}

static void test_ie_wmm_last(void)
{
	u8 buf[128], *b;
	struct rtw_ie ie = { NULL, NULL, 0, 0 };
	u32 len, left;

	/* the WMM element is the first vendor element and the last element */
	len = build_wmm_last(buf, 0);
	CHECK(len == 29 + 26, "beacon elements of %u bytes", len);
	b = t_exact(buf, len);
	CHECK(wmm_search(b, len) == b + 29, "the last element, a WMM element, not found");
	/* the old first pass searched 2 bytes short of the end and missed it */
	CHECK(!rtw_ie_find(b, wmm_old_limit(len, 0), 221, NULL, 0, &ie),
	      "the WMM element found inside a limit 2 bytes short of it");
	t_exact_free(b, len);

	/* a WPA element in front: found on the second pass */
	len = build_wmm_last(buf, 1);
	CHECK(len == 29 + 24 + 26, "beacon elements of %u bytes", len);
	b = t_exact(buf, len);
	CHECK(wmm_search(b, len) == b + 29 + 24, "the WMM element behind a WPA element not found");
	/* the old first pass finds the WPA element ... */
	CHECK(rtw_ie_find(b, wmm_old_limit(len, 0), 221, NULL, 0, &ie) && ie.start == b + 29 && ie.len == 22,
	      "the WPA element not found on the first pass");
	/* ... and the second pass got a limit reaching past the end, by the WPA element's offset */
	left = len - (29 + 24);
	CHECK(wmm_old_limit(len, ie.len) == left + 29, "old second-pass limit %u, %u bytes left",
	      wmm_old_limit(len, ie.len), left);
	t_exact_free(b, len);
}

/* the third frame of a shared-key authentication, behind the 802.11 header, in an exact buffer */
static int auth_answer(int decrypted, const u8 *body, u32 len, const u8 *chg)
{
	u8 *b = t_exact(body, len);
	int r = rtw_auth_challenge_answered(decrypted, b, len, chg, 128);

	t_exact_free(b, len);
	return r;
}

/* IV, algorithm 1, sequence 3, status 0, then the elements, then the ICV */
static u32 auth_build(u8 *b, const u8 *chg, u32 chg_len, int vendor_first)
{
	static const u8 head[] = { 0x11, 0x22, 0x33, 0x00, 0x01, 0x00, 0x03, 0x00, 0x00, 0x00 };
	u32 n = sizeof(head);

	memcpy(b, head, n);
	if (vendor_first) {
		static const u8 v[] = { 221, 4, 0x00, 0x50, 0xf2, 0x02 };

		memcpy(b + n, v, sizeof(v));
		n += sizeof(v);
	}
	b[n++] = 16;
	b[n++] = (u8)chg_len;
	memcpy(b + n, chg, chg_len);
	n += chg_len;
	memset(b + n, 0xee, 4);
	return n + 4;
}

static void test_auth_challenge(unsigned long iters, struct t_rng *r)
{
	u8 chg[129], b[400], o[400];
	u32 len, i, k;
	unsigned long it;

	for (i = 0; i < sizeof(chg); i++)
		chg[i] = (u8)(i * 13 + 5);

	len = auth_build(b, chg, 128, 0);
	CHECK(len == 4 + 6 + 130 + 4, "auth frame of %u bytes", len);
	CHECK(auth_answer(1, b, len, chg), "the right answer under WEP refused");
	CHECK(!auth_answer(0, b, len, chg), "an answer that did not come under WEP taken");
	len = auth_build(b, chg, 128, 1);
	CHECK(auth_answer(1, b, len, chg), "the right answer behind a vendor element refused");

	/* every byte of the challenge counts */
	len = auth_build(b, chg, 128, 0);
	for (i = 0; i < 128; i++) {
		memcpy(o, b, len);
		o[4 + 6 + 2 + i] ^= 0x01;
		CHECK(!auth_answer(1, o, len, chg), "challenge byte %u changed, yet taken", i);
	}

	/* a challenge of another length is not the one sent */
	len = auth_build(b, chg, 127, 0);
	CHECK(!auth_answer(1, b, len, chg), "a 127-byte challenge taken");
	len = auth_build(b, chg, 129, 0);
	CHECK(!auth_answer(1, b, len, chg), "a 129-byte challenge taken");

	/* the ICV is not part of the elements: a challenge reaching into it is cut short */
	len = auth_build(b, chg, 128, 0);
	for (k = 1; k <= 4; k++)
		CHECK(!auth_answer(1, b, len - k, chg), "a challenge reaching %u bytes into the ICV taken", k);

	/*
	 * The forgery of an unprotected answer: no IV, 4 filler bytes after the
	 * fixed fields, so that the element sits where an IV would put it, and
	 * 4 bytes behind it where an ICV would be. Only the missing encryption
	 * tells it from the right answer.
	 */
	len = auth_build(o, chg, 128, 0);
	memcpy(b, o + 4, 6);
	memset(b + 6, 0, 4);
	memcpy(b + 10, o + 10, len - 10);
	CHECK(!auth_answer(0, b, len, chg), "the unprotected forgery taken");

	/* frames too short for the fixed fields and an ICV, read no further than they go */
	len = auth_build(b, chg, 128, 0);
	for (k = 0; k <= 16; k++)
		CHECK(!auth_answer(1, b, k, chg), "a body of %u bytes taken", k);

	/* a broken element in front hides the rest */
	len = auth_build(b + 2, chg, 128, 0);
	memmove(b, b + 2, 10);
	b[10] = 221;
	b[11] = 250;
	CHECK(!auth_answer(1, b, len + 2, chg), "a challenge behind a broken element taken");

	/* whatever the bytes, nothing is read past the body */
	for (it = 0; it < iters; it++) {
		len = t_below(r, 200);
		for (i = 0; i < len; i++)
			b[i] = (u8)t_rand(r);
		if (len > 12 && t_below(r, 2)) {
			b[10] = 16;
			b[11] = (u8)(t_below(r, 3) + 127);
		}
		(void)auth_answer((int)t_below(r, 2), b, len, chg);
	}
}

/*
 * A one-byte attribute (status, GO intent, invitation flags) that is the
 * last thing in the frame, with its content, and with a length of 0: the
 * getter's content pointer is then the end of the buffer.
 */
static void test_attr_u8(void)
{
	static const u8 with[] = { 0x00, 0x01, 0x00, 0x07 };	/* status 7 */
	static const u8 empty[] = { 0x00, 0x00, 0x00 };		/* status, no content */
	struct rtw_attr a = { NULL, NULL, 0, 0, 0 };
	u8 *b;

	b = t_exact(with, sizeof(with));
	CHECK(rtw_attr_find(b, sizeof(with), RTW_ATTR_P2P, 0, &a) && a.len == 1, "status attribute not found");
	CHECK(rtw_attr_u8(a.data, a.len, -1) == 7, "status %d", rtw_attr_u8(a.data, a.len, -1));
	t_exact_free(b, sizeof(with));

	b = t_exact(empty, sizeof(empty));
	CHECK(rtw_attr_find(b, sizeof(empty), RTW_ATTR_P2P, 0, &a) && a.len == 0 && a.data == b + sizeof(empty),
	      "empty status attribute not found");
	CHECK(rtw_attr_u8(a.data, a.len, -1) == -1, "a byte read from an empty attribute");
	t_exact_free(b, sizeof(empty));

	CHECK(rtw_attr_u8(NULL, 0, 5) == 5, "a byte read from no attribute");
	CHECK(rtw_attr_u8(NULL, 3, 5) == 5, "a byte read from no attribute with a stale length");
}

/*
 * A Notice of Absence attribute of every length up to three descriptors
 * and a bit, each from a buffer of exactly that length: the fixed bytes
 * and the descriptors handed out are read through.
 */
static void test_noa(void)
{
	u8 src[RTW_P2P_NOA_FIXED + 3 * RTW_P2P_NOA_DESC + 2], *b;
	struct rtw_p2p_noa noa;
	u32 len, i, want;
	int ok;

	for (i = 0; i < sizeof(src); i++)
		src[i] = (u8)(0x80 + i);

	for (len = 0; len <= sizeof(src); len++) {
		b = t_exact(src, len);
		memset(&noa, 0xee, sizeof(noa));
		ok = rtw_p2p_noa_parse(b, len, 2, &noa);
		CHECK(ok == (len >= RTW_P2P_NOA_FIXED), "attribute of %u bytes: %d", len, ok);
		if (ok) {
			want = (len - RTW_P2P_NOA_FIXED) % RTW_P2P_NOA_DESC ? 0 : (len - RTW_P2P_NOA_FIXED) / RTW_P2P_NOA_DESC;
			if (want > 2)
				want = 2;
			CHECK(noa.index == 0x80 && noa.ctwindow_oppps == 0x81, "fixed bytes %02x %02x", noa.index, noa.ctwindow_oppps);
			CHECK(noa.descs == want, "%u bytes: %u descriptors, %u expected", len, noa.descs, want);
			CHECK(noa.desc == b + RTW_P2P_NOA_FIXED, "descriptors at %p", (void *)noa.desc);
			t_touch(noa.desc, noa.descs * RTW_P2P_NOA_DESC);
			/* with no limit to speak of, every whole descriptor is handed out */
			CHECK(rtw_p2p_noa_parse(b, len, 255, &noa)
			      && noa.descs * RTW_P2P_NOA_DESC + RTW_P2P_NOA_FIXED <= len, "descriptors past %u bytes", len);
			t_touch(noa.desc, noa.descs * RTW_P2P_NOA_DESC);
		}
		t_exact_free(b, len);
	}
	CHECK(!rtw_p2p_noa_parse(NULL, 15, 2, &noa), "no attribute parsed");
	CHECK(rtw_p2p_noa_parse(src, RTW_P2P_NOA_FIXED + 3 * RTW_P2P_NOA_DESC, 255, &noa) && noa.descs == 3,
	      "three descriptors: %u", noa.descs);
}

/*
 * What a beacon of the joined BSS does to the P2P absence schedule, for
 * every input: only a P2P client on a P2P group link follows a Notice of
 * Absence, and any other beacon turns a running schedule off. The cases
 * named below are the ones that matter on the air: a station that keeps
 * the client role on an ordinary network (the role every connect takes
 * once P2P was used), a group client whose owner's beacons stop carrying a
 * P2P element, and a group client following its owner.
 */
static void test_p2p_ps_beacon(void)
{
	unsigned int in;

	for (in = 0; in < 32; in++) {
		int client = in & 1, group = !!(in & 2), p2p_ie = !!(in & 4), noa = !!(in & 8);
		int running = !!(in & 16);
		enum rtw_p2p_ps_bcn want = client && group && p2p_ie && noa ? RTW_P2P_PS_BCN_FOLLOW :
					   running ? RTW_P2P_PS_BCN_STOP : RTW_P2P_PS_BCN_NONE;
		enum rtw_p2p_ps_bcn got = rtw_p2p_ps_beacon(client, group, p2p_ie, noa, running);

		CHECK(got == want, "client %d group %d element %d attribute %d running %d: %d, %d expected",
		      client, group, p2p_ie, noa, running, got, want);
	}
	CHECK(rtw_p2p_ps_beacon(1, 0, 1, 1, 0) == RTW_P2P_PS_BCN_NONE,
	      "client role on an ordinary network: the attribute is stored");
	CHECK(rtw_p2p_ps_beacon(1, 0, 1, 1, 1) == RTW_P2P_PS_BCN_STOP,
	      "client role on an ordinary network: the running schedule is kept");
	CHECK(rtw_p2p_ps_beacon(0, 0, 1, 1, 0) == RTW_P2P_PS_BCN_NONE,
	      "no P2P role: the attribute is stored");
	CHECK(rtw_p2p_ps_beacon(1, 1, 0, 0, 1) == RTW_P2P_PS_BCN_STOP,
	      "group client, beacon without a P2P element: the schedule stays on");
	CHECK(rtw_p2p_ps_beacon(1, 1, 1, 0, 1) == RTW_P2P_PS_BCN_STOP,
	      "group client, element without the attribute: the schedule stays on");
	CHECK(rtw_p2p_ps_beacon(1, 1, 1, 1, 0) == RTW_P2P_PS_BCN_FOLLOW,
	      "group client: its owner's schedule not followed");
	CHECK(rtw_p2p_ps_beacon(1, 1, 1, 1, 1) == RTW_P2P_PS_BCN_FOLLOW,
	      "group client: a new index of its owner's schedule not followed");
}

/*
 * Group Info client descriptors: every count of secondary device types up
 * to 4 and name lengths around the limits, written into a destination of
 * exactly the room given (one byte short, exact, one byte over), then read
 * back field by field.
 */
static void test_client_desc(void)
{
	static const u8 dev[6] = { 0x02, 0x11, 0x22, 0x33, 0x44, 0x55 }, itf[6] = { 0x02, 0x66, 0x77, 0x88, 0x99, 0xaa };
	static const u8 pri[8] = { 0x00, 0x0a, 0x00, 0x50, 0xf2, 0x04, 0x00, 0x05 };
	static const u16 names[] = { 0, 1, 31, 32 };
	u8 sec[4 * 8], name[32], *d;
	struct rtw_p2p_client_desc c;
	u32 i, k, want, room, n, pos;

	for (i = 0; i < sizeof(sec); i++)
		sec[i] = (u8)(0xc0 + i);
	for (i = 0; i < sizeof(name); i++)
		name[i] = (u8)('a' + i % 26);

	c.dev_addr = dev;
	c.if_addr = itf;
	c.pri_dev_type = pri;
	c.sec_dev_types = sec;
	c.name = name;
	c.config_methods = 0x0188;
	c.dev_cap = 0x25;

	for (i = 0; i <= 4; i++) {
		for (k = 0; k < sizeof(names) / sizeof(names[0]); k++) {
			c.num_sec = (u8)i;
			c.name_len = names[k];
			want = 25 + 8 * i + (names[k] ? 4 + names[k] : 0);
			CHECK(rtw_p2p_client_desc_len(&c) == want, "%u types, name of %u: %u bytes, %u expected",
			      i, names[k], rtw_p2p_client_desc_len(&c), want);

			for (room = want - 1; room <= want + 1; room++) {
				d = malloc(room);
				if (!d)
					abort();
				memset(d, 0x5a, room);
				n = rtw_p2p_put_client_desc(d, room, &c);
				CHECK(n == (room >= want ? want : 0), "room %u for %u bytes: %u written", room, want, n);
				if (!n) {
					for (pos = 0; pos < room && d[pos] == 0x5a; pos++)
						;
					CHECK(pos == room, "byte %u written of a descriptor that does not fit", pos);
					free(d);
					continue;
				}
				CHECK(d[0] == want - 1, "length byte %u", d[0]);
				CHECK(!memcmp(d + 1, dev, 6) && !memcmp(d + 7, itf, 6), "addresses");
				CHECK(d[13] == 0x25 && d[14] == 0x01 && d[15] == 0x88, "capability and config methods");
				CHECK(!memcmp(d + 16, pri, 8) && d[24] == i, "primary type and count %u", d[24]);
				CHECK(!memcmp(d + 25, sec, 8 * i), "secondary types");
				pos = 25 + 8 * i;
				if (names[k])
					CHECK(d[pos] == 0x10 && d[pos + 1] == 0x11 && d[pos + 2] == 0 && d[pos + 3] == names[k]
					      && !memcmp(d + pos + 4, name, names[k]), "device name attribute");
				if (room > want)
					CHECK(d[want] == 0x5a, "byte written behind the descriptor");
				free(d);
			}
		}
	}

	/* a descriptor longer than its length byte can say is not written */
	c.num_sec = 28;
	c.name_len = 32;
	d = malloc(512);
	if (!d)
		abort();
	CHECK(rtw_p2p_client_desc_len(&c) == 25 + 224 + 36 && !rtw_p2p_put_client_desc(d, 512, &c),
	      "descriptor of %u bytes written", rtw_p2p_client_desc_len(&c));
	free(d);
}

/* a prefix compared inside the body it is looked for in, from bodies of exactly their length */
static void test_body_starts(void)
{
	static const u8 wmm_param[] = { 0x00, 0x50, 0xf2, 0x02, 0x01, 0x01, 0x00, 0x00 };
	static const u8 wmm[] = { 0x00, 0x50, 0xf2, 0x02 };
	u8 other[8];
	u32 n, k;
	u8 *b;

	for (n = 0; n <= sizeof(wmm_param); n++) {
		b = t_exact(wmm_param, n);
		CHECK(rtw_ie_body_starts(b, n, wmm_param, 6) == (n >= 6), "6 bytes looked for in %u", n);
		CHECK(rtw_ie_body_starts(b, n, wmm, 4) == (n >= 4), "4 bytes looked for in %u", n);
		CHECK(rtw_ie_body_starts(b, n, wmm, 0), "an empty prefix in %u", n);
		t_exact_free(b, n);
	}
	/* every byte of the prefix counts */
	for (k = 0; k < 6; k++) {
		memcpy(other, wmm_param, sizeof(other));
		other[k] ^= 0x10;
		CHECK(!rtw_ie_body_starts(other, sizeof(other), wmm_param, 6), "byte %u differs", k);
		CHECK(rtw_ie_body_starts(other, sizeof(other), wmm_param, k), "the %u bytes before it", k);
	}
}

/*
 * What update_beacon_info() does with the elements of a beacon: the walk,
 * the minimum per ID, and what is then read, on a body that ends with an
 * element too short for its handler. Each handler is stood in for by the
 * bytes it reads without asking.
 */
/*
 * rtw_wmm_edca_usable() and rtw_wmm_aifsn(): the EDCA records of a WMM
 * parameter element are taken as mac80211 takes them. A record with an
 * ECWmin of 0 or above its ECWmax, or an access category left without a
 * record, makes the set unusable; the AIFSN (raised to 2 when below it), the
 * ACM bit and the TXOP limit never do. The records are exactly 16 bytes, so
 * a byte read past them trips the address sanitizer.
 */
static void wmm_recs(u8 *rec, const u8 *aci, u8 aifsn, u8 cw, u16 txop)
{
	unsigned int i;

	for (i = 0; i < 4; i++) {
		rec[4 * i] = (u8)(aci[i] << 5 | (aifsn & 0x0f));
		rec[4 * i + 1] = cw;
		rec[4 * i + 2] = (u8)txop;
		rec[4 * i + 3] = (u8)(txop >> 8);
	}
}

/* the model: every record's window usable, and each of the four categories named exactly once */
static int wmm_model(const u8 *rec)
{
	unsigned int i, n[4] = { 0, 0, 0, 0 };

	for (i = 0; i < 4; i++) {
		unsigned int lo = rec[4 * i + 1] % 16, hi = rec[4 * i + 1] / 16;

		if (lo < 1 || hi < lo)
			return 0;
		n[(rec[4 * i] / 32) % 4]++;
	}
	return n[0] == 1 && n[1] == 1 && n[2] == 1 && n[3] == 1;
}

static void test_wmm_edca(unsigned long iters, struct t_rng *r)
{
	static const u8 order[4] = { 0, 1, 2, 3 }, shuffled[4] = { 3, 1, 0, 2 };
	static const u8 aifsns[] = { 0, 1, 2, 3, 7, 15 };
	static const u16 txops[] = { 0, 1, 47, 94, 0x7fff, 0xffff };
	static const u8 us_slots[] = { 0, 1, 9, 20, 255 }, us_sifs[] = { 0, 10, 16, 255 };
	u8 rec[16], aci[4];
	unsigned int p, v, i, a;
	unsigned long k;

	/* a usual set (AIFSN 3, ECWmin 4, ECWmax 10), the categories in any order */
	wmm_recs(rec, order, 3, 0xa4, 0);
	CHECK(rtw_wmm_edca_usable(rec) == 1, "wmm: a usual set");
	wmm_recs(rec, shuffled, 3, 0xa4, 0);
	CHECK(rtw_wmm_edca_usable(rec) == 1, "wmm: a usual set, its records in another order");

	/* the AIFSN, the ACM bit and the TXOP limit leave the set usable */
	for (i = 0; i < ARRAY_SIZE(aifsns); i++)
		for (a = 0; a < ARRAY_SIZE(txops); a++)
			for (p = 0; p < 4; p++) {
				wmm_recs(rec, order, 3, 0xa4, 0);
				rec[4 * p] = (u8)(p << 5 | aifsns[i]);
				rec[4 * p + 2] = (u8)txops[a];
				rec[4 * p + 3] = (u8)(txops[a] >> 8);
				CHECK(rtw_wmm_edca_usable(rec) == 1, "wmm: AIFSN %u TXOP %u in record %u", aifsns[i], txops[a], p);
				rec[4 * p] |= 0x10;
				CHECK(rtw_wmm_edca_usable(rec) == 1, "wmm: ACM set in record %u", p);
			}

	/* every window byte in every record: usable only with ECWmin not 0 and not above ECWmax */
	for (p = 0; p < 4; p++)
		for (v = 0; v < 256; v++) {
			int want = (v & 0x0f) != 0 && (v & 0x0f) <= (v >> 4);

			wmm_recs(rec, order, 2, 0xa4, 0);
			rec[4 * p + 1] = (u8)v;
			CHECK(rtw_wmm_edca_usable(rec) == want, "wmm: window byte 0x%02x in record %u", v, p);
		}
	wmm_recs(rec, order, 2, 0x55, 0);
	CHECK(rtw_wmm_edca_usable(rec) == 1, "wmm: ECWmin equal to ECWmax");
	wmm_recs(rec, order, 2, 0x56, 0);
	CHECK(rtw_wmm_edca_usable(rec) == 0, "wmm: ECWmin one above ECWmax");
	wmm_recs(rec, order, 2, 0x01, 0);
	CHECK(rtw_wmm_edca_usable(rec) == 0, "wmm: ECWmin 1, ECWmax 0");
	wmm_recs(rec, order, 2, 0xf0, 0);
	CHECK(rtw_wmm_edca_usable(rec) == 0, "wmm: a window of 0");

	/* every naming of the four records: usable only when each category is named once */
	for (v = 0; v < 256; v++) {
		for (i = 0; i < 4; i++)
			aci[i] = (u8)((v >> (2 * i)) & 3);
		wmm_recs(rec, aci, 2, 0xa4, 0);
		CHECK(rtw_wmm_edca_usable(rec) == wmm_model(rec), "wmm: categories %u %u %u %u", aci[0], aci[1], aci[2], aci[3]);
	}

	/* random records against the model */
	for (k = 0; k < iters; k++) {
		for (i = 0; i < 16; i++)
			rec[i] = (u8)t_rand(r);
		if (k & 1)
			for (i = 0; i < 4; i++)
				rec[4 * i] = (u8)((rec[4 * i] & 0x1f) | order[(i + k / 2) % 4] << 5);
		CHECK(rtw_wmm_edca_usable(rec) == wmm_model(rec), "wmm: random round %lu", k);
	}

	for (v = 0; v < 256; v++)
		CHECK(rtw_wmm_aifsn((u8)v) == ((v % 16) < 2 ? 2 : v % 16), "wmm: AIFSN of byte 0x%02x", v);

	/* the AIFS in microseconds: the sum, or 255 where the sum does not fit in the register's 8 bits */
	for (v = 0; v < 256; v++)
		for (i = 0; i < sizeof(us_slots); i++)
			for (p = 0; p < sizeof(us_sifs); p++) {
				unsigned int want = v * us_slots[i] + us_sifs[p];

				if (want > 255)
					want = 255;
				CHECK(rtw_wmm_aifs_us((u8)v, us_slots[i], us_sifs[p]) == want,
				      "wmm: AIFS of AIFSN %u, slot %u, SIFS %u", v, us_slots[i], us_sifs[p]);
			}
	/* the cases of a long-slot link: AIFSN 2 is 50 us, 13 to 15 are no longer a few */
	CHECK(rtw_wmm_aifs_us(2, 20, 10) == 50, "wmm: AIFSN 2 on a long slot");
	CHECK(rtw_wmm_aifs_us(12, 20, 10) == 250, "wmm: AIFSN 12 on a long slot");
	CHECK(rtw_wmm_aifs_us(13, 20, 10) == 255, "wmm: AIFSN 13 on a long slot");
	CHECK(rtw_wmm_aifs_us(15, 20, 10) == 255, "wmm: AIFSN 15 on a long slot");
	CHECK(rtw_wmm_aifs_us(15, 9, 16) == 151, "wmm: AIFSN 15 on a short slot");
	/* nl80211's corners: user space may hand any AIFSN of 0 to 255 (NLA_U8, no range) */
	CHECK(rtw_wmm_aifs_us(0, 9, 16) == 16, "wmm: user AIFSN 0");
	CHECK(rtw_wmm_aifs_us(26, 9, 16) == 250, "wmm: user AIFSN 26 on a short slot");
	CHECK(rtw_wmm_aifs_us(27, 9, 16) == 255, "wmm: user AIFSN 27 on a short slot");
	CHECK(rtw_wmm_aifs_us(255, 9, 16) == 255, "wmm: user AIFSN 255 on a short slot");
	CHECK(rtw_wmm_aifs_us(255, 20, 10) == 255, "wmm: user AIFSN 255 on a long slot");
}

static void test_bcn_ie_min_len(void)
{
	/* HT operation of 22, 2, 1 and 0 bytes; operating mode notification of 1 and 0; ERP of 1 */
	static const struct { u8 id, len, handed; } el[] = {
		{ 61, 22, 1 }, { 61, 2, 1 }, { 61, 1, 0 }, { 61, 0, 0 },
		{ 199, 1, 1 }, { 199, 3, 1 }, { 199, 0, 0 },
		{ 42, 1, 1 }, { 42, 0, 1 }, { 221, 0, 1 }, { 0, 0, 1 }, { 255, 0, 1 },
	};
	struct rtw_ie_iter it;
	struct rtw_ie ie;
	u8 src[2 + 255];
	unsigned int i, id;
	u32 n;
	u8 *b;

	for (id = 0; id < 256; id++)
		CHECK(rtw_bcn_ie_min_len((u8)id) == (id == 61 ? 2 : id == 199 ? 1 : 0), "minimum for ID %u", id);

	for (i = 0; i < ARRAY_SIZE(el); i++) {
		volatile u32 sum = 0;
		int handed = 0;

		/* the element is the last thing in a buffer of exactly its size */
		memset(src, 0x5a, sizeof(src));
		src[0] = el[i].id;
		src[1] = el[i].len;
		n = 2u + el[i].len;
		b = t_exact(src, n);
		rtw_ie_iter_init(&it, b, n);
		while (rtw_ie_next(&it, &ie)) {
			if (ie.len < rtw_bcn_ie_min_len(ie.id))
				continue;
			handed = 1;
			if (ie.id == 61)
				sum += ie.data[0] + ie.data[1];	/* bwmode_update_check() */
			else if (ie.id == 199)
				sum += ie.data[0];		/* rtw_process_vht_op_mode_notify() */
		}
		(void)sum;		/* the reads above are the point: they are what a
				 * sanitizer would trip on; the sum itself is not checked */
		CHECK(handed == el[i].handed, "ID %u of %u bytes: handed on %d", el[i].id, el[i].len, handed);
		t_exact_free(b, n);
	}
}

static void test_sec_types_kept(void)
{
	u32 listed, room;

	/* the station entry keeps 4 types; a peer can list as many as an attribute holds */
	for (listed = 0; listed <= 40; listed++)
		CHECK(rtw_p2p_sec_types_kept(listed, 32) == (listed < 4 ? listed : 4), "%u listed, room 32", listed);
	for (room = 0; room <= 40; room++)
		CHECK(rtw_p2p_sec_types_kept(255, room) == room / 8 && rtw_p2p_sec_types_kept(255, room) * 8 <= room,
		      "255 listed, room %u", room);
	CHECK(rtw_p2p_sec_types_kept(0, 0) == 0, "nothing listed, no room");
}

/* a saved element is whole when its length byte stays inside what was saved */
static void test_ie_whole(void)
{
	u8 src[2 + 255];
	u32 n, len;
	u8 *b;

	memset(src, 0x33, sizeof(src));
	src[0] = 221;
	CHECK(!rtw_ie_whole(NULL, 0) && !rtw_ie_whole(NULL, 16), "no buffer");
	for (len = 0; len <= 255; len += len < 4 ? 1 : 83) {
		src[1] = (u8)len;
		for (n = 0; n <= 2 + len + 1 && n <= sizeof(src); n++) {
			b = t_exact(src, n);
			CHECK(rtw_ie_whole(b, n) == (n >= 2 + len), "element of %u bytes saved as %u", len, n);
			t_exact_free(b, n);
		}
	}
}

/* rtw_ies_have_wpa() on exactly the n first bytes of src */
static int have_wpa(const u8 *src, size_t n)
{
	u8 *b = t_exact(src, n);
	int r = rtw_ies_have_wpa(b, (u32)n);

	t_exact_free(b, n);
	return r;
}

/*
 * The elements of a network with WPA or WPA2 selected: an RSN element or
 * the WPA vendor element (00-50-F2, type 1), whole, wherever it stands.
 */
static void test_ies_have_wpa(void)
{
	static const u8 open[] = { 0, 3, 'a', 'b', 'c', 1, 2, 0x82, 0x84, 127, 1, 0 };
	static const u8 rsn[] = { 0, 3, 'a', 'b', 'c', 48, 4, 1, 0, 0x00, 0x0f, 127, 1, 0 };
	static const u8 wpa[] = { 0, 3, 'a', 'b', 'c', 221, 6, 0x00, 0x50, 0xf2, 0x01, 1, 0, 127, 1, 0 };
	/* the WPA element's OUI under the other types: WMM (2) and WPS (4) */
	static const u8 wmm[] = { 221, 7, 0x00, 0x50, 0xf2, 0x02, 0, 1, 0, 221, 4, 0x00, 0x50, 0xf2, 0x04 };
	/* a vendor element that ends with the OUI, and one of another vendor with type 1 */
	static const u8 near[] = { 221, 3, 0x00, 0x50, 0xf2, 221, 4, 0x00, 0x50, 0xf3, 0x01, 221, 0 };
	static const u8 empty_rsn[] = { 48, 0 };
	static const u8 wpa_last[] = { 221, 4, 0x00, 0x50, 0xf2, 0x04, 221, 4, 0x00, 0x50, 0xf2, 0x01 };
	size_t n;

	CHECK(!rtw_ies_have_wpa(NULL, 0) && !rtw_ies_have_wpa(NULL, 64), "WPA found in no buffer");
	CHECK(!have_wpa(open, 0), "WPA found in no elements");
	CHECK(!have_wpa(open, sizeof(open)), "WPA found in an open network's elements");
	CHECK(!have_wpa(wmm, sizeof(wmm)), "a WMM or WPS element taken for the WPA one");
	CHECK(!have_wpa(near, sizeof(near)), "a vendor element without the WPA type taken for the WPA one");
	CHECK(have_wpa(rsn, sizeof(rsn)), "RSN element not found");
	CHECK(have_wpa(wpa, sizeof(wpa)), "WPA element not found");
	CHECK(have_wpa(empty_rsn, sizeof(empty_rsn)), "empty RSN element not found");
	CHECK(have_wpa(wpa_last, sizeof(wpa_last)), "WPA element behind a WPS one not found");
	/* cut short, the element is not there: nothing is read past the n bytes */
	for (n = 0; n < sizeof(rsn); n++)
		CHECK(have_wpa(rsn, n) == (n >= 5 + 2 + 4), "RSN element in the first %zu bytes", n);
	for (n = 0; n < sizeof(wpa); n++)
		CHECK(have_wpa(wpa, n) == (n >= 5 + 2 + 6), "WPA element in the first %zu bytes", n);
}

/* beacon data of exactly n bytes, the first of src */
static int bcn_data_ok(const u8 *src, int n, u32 max_len)
{
	u8 *b = t_exact(src, n > 0 ? (size_t)n : 0);
	int r = rtw_bcn_data_ok(b, n, max_len, 32);

	t_exact_free(b, n > 0 ? (size_t)n : 0);
	return r;
}

static void test_bcn_data(void)
{
	u8 src[12 + 2 + 255 + 2 + 40];
	int n;

	memset(src, 0x41, sizeof(src));

	/* the fixed fields: 12 bytes, and nothing is read of less */
	for (n = -3; n <= 13; n++)
		CHECK(bcn_data_ok(src, n > 0 ? n : 0, 768) == (n >= 12) && rtw_bcn_data_ok(src, n, 768, 32) == (n >= 12),
		      "%d bytes", n);
	CHECK(rtw_bcn_data_ok(src, -2147483647 - 1, 768, 32) == 0, "the most negative length");

	/* no longer than where it is staged */
	src[12] = 221;
	src[13] = 255;
	CHECK(bcn_data_ok(src, 12 + 257, 12 + 257) == 1, "as long as the room");
	CHECK(bcn_data_ok(src, 12 + 257, 12 + 256) == 0, "one byte longer than the room");

	/* an SSID element of up to 32 bytes */
	src[12] = 0;
	for (n = 0; n <= 255; n++) {
		src[13] = (u8)n;
		CHECK(bcn_data_ok(src, 12 + 2 + n, 768) == (n <= 32), "SSID element of %d bytes", n);
	}
	/* behind another element */
	src[12] = 1;
	src[13] = 8;
	src[12 + 10] = 0;
	src[12 + 11] = 33;
	CHECK(bcn_data_ok(src, 12 + 10 + 2 + 33, 768) == 0, "SSID element of 33 bytes behind the rates");
	src[12 + 11] = 32;
	CHECK(bcn_data_ok(src, 12 + 10 + 2 + 32, 768) == 1, "SSID element of 32 bytes behind the rates");
	/* the first SSID element is the one that is kept: a second one is not looked at */
	src[12] = 0;
	src[13] = 3;
	src[12 + 5] = 0;
	src[12 + 6] = 40;
	CHECK(bcn_data_ok(src, 12 + 5 + 2 + 40, 768) == 1, "a second SSID element");
	/* one that does not lie inside the data is none: no getter finds it either */
	src[13] = 33;
	CHECK(bcn_data_ok(src, 12 + 2 + 32, 768) == 1, "SSID element cut by the end");
	CHECK(bcn_data_ok(src, 12 + 1, 768) == 1, "an ID byte alone");
}

/*
 * rtw_assoc_req_user_ies(): of a connect request's elements, the RSN
 * extension element and the OWE Diffie-Hellman parameter are kept, in
 * order and byte for byte; every other element stays out; what does not
 * fit is refused, not cut.
 */
static void test_assoc_req_user_ies(void)
{
	static const u8 req[] = {
		0x30, 0x02, 0x01, 0x00,			/* RSN (the driver builds it) */
		0xf4, 0x01, 0x20,			/* RSNX: hash-to-element */
		0xdd, 0x04, 0x00, 0x50, 0xf2, 0x04,	/* vendor: WPS */
		0xff, 0x05, 0x20, 0x13, 0x00, 0xaa, 0xbb, /* extension: OWE DH parameter, group 19 */
		0xff, 0x02, 0x23, 0x00,			/* extension: another kind */
		0x7f, 0x01, 0x00,			/* extended capabilities */
	};
	static const u8 want[] = { 0xf4, 0x01, 0x20, 0xff, 0x05, 0x20, 0x13, 0x00, 0xaa, 0xbb };
	u8 out[sizeof(want) + 4];
	u8 cut[sizeof(req)];
	size_t i;

	memset(out, 0x5a, sizeof(out));
	CHECK((int)(rtw_assoc_req_user_ies(req, sizeof(req), out, sizeof(want))) == (int)((int)sizeof(want)), "user ies: %d", (int)(rtw_assoc_req_user_ies(req, sizeof(req), out, sizeof(want))));
	CHECK(!memcmp(out, want, sizeof(want)), "user ies: bytes differ");
	CHECK((int)(out[sizeof(want)]) == (int)(0x5a), "user ies: %d", (int)(out[sizeof(want)]));

	/* one byte short for the second element, for the first, and no room at all */
	CHECK((int)(rtw_assoc_req_user_ies(req, sizeof(req), out, sizeof(want) - 1)) == (int)(-1), "user ies: %d", (int)(rtw_assoc_req_user_ies(req, sizeof(req), out, sizeof(want) - 1)));
	CHECK((int)(out[sizeof(want)]) == (int)(0x5a), "user ies: %d", (int)(out[sizeof(want)]));
	CHECK((int)(rtw_assoc_req_user_ies(req, sizeof(req), out, 2)) == (int)(-1), "user ies: %d", (int)(rtw_assoc_req_user_ies(req, sizeof(req), out, 2)));
	CHECK((int)(rtw_assoc_req_user_ies(req, sizeof(req), out, 0)) == (int)(-1), "user ies: %d", (int)(rtw_assoc_req_user_ies(req, sizeof(req), out, 0)));

	/* nothing of that kind, an empty request, no request */
	CHECK((int)(rtw_assoc_req_user_ies(req, 4, out, sizeof(out))) == (int)(0), "user ies: %d", (int)(rtw_assoc_req_user_ies(req, 4, out, sizeof(out))));
	CHECK((int)(rtw_assoc_req_user_ies(req, 0, out, sizeof(out))) == (int)(0), "user ies: %d", (int)(rtw_assoc_req_user_ies(req, 0, out, sizeof(out))));
	CHECK((int)(rtw_assoc_req_user_ies(NULL, 16, out, sizeof(out))) == (int)(0), "user ies: %d", (int)(rtw_assoc_req_user_ies(NULL, 16, out, sizeof(out))));

	/* an extension element without its ID byte is not the OWE one */
	{
		static const u8 bare[] = { 0xff, 0x00, 0x20, 0x01, 0x00, 0xf4, 0x00 };

		CHECK((int)(rtw_assoc_req_user_ies(bare, sizeof(bare), out, sizeof(out))) == (int)(2), "user ies: %d", (int)(rtw_assoc_req_user_ies(bare, sizeof(bare), out, sizeof(out))));
		CHECK((int)(out[0]) == (int)(0xf4), "user ies: %d", (int)(out[0]));
	}

	/* a request cut anywhere yields only elements that lie wholly inside it */
	for (i = 0; i < sizeof(req); i++) {
		int n;

		memcpy(cut, req, i);
		n = rtw_assoc_req_user_ies(cut, (u32)i, out, sizeof(out));
		CHECK((int)(n) == (int)(i >= 20 ? 10 : i >= 7 ? 3 : 0), "user ies: %d", (int)(n));
	}
}

/*
 * rtw_bcn_ie_put() on elements of exactly len bytes in a buffer of exactly
 * max: what it returns, the result copied to out (max bytes)
 */
static u32 bcn_put(const u8 *src, u32 len, u32 max, const u8 *elem, u32 n, u8 *out)
{
	static const u8 fill[160];
	u8 *b = t_exact(fill, max), *e = t_exact(elem, n);
	u32 r;

	memset(b, 0xee, max);
	memcpy(b, src, len < max ? len : max);
	r = rtw_bcn_ie_put(b, len, max, e, n);
	memcpy(out, b, max);
	t_exact_free(b, max);
	t_exact_free(e, n);
	return r;
}

static void test_bcn_ie_put(struct t_rng *r, unsigned long iters)
{
	static const u8 ssid[] = { 0, 2, 'a', 'p' }, rates[] = { 1, 4, 0x8c, 0x12, 0x98, 0x24 };
	static const u8 ds[] = { 3, 1, 36 }, country[] = { 7, 3, 'U', 'S', ' ' }, erp[] = { 42, 1, 0 };
	static const u8 tim[] = { 5, 4, 0, 1, 0, 0 }, tim7[] = { 5, 7, 0, 1, 0, 1, 2, 3, 4 };
	u8 src[128], out[160], want[160];
	u32 len, n, i;
	unsigned long k;

#define CAT(buf, at, e) do { memcpy((buf) + (at), e, sizeof(e)); (at) += sizeof(e); } while (0)
	/* SSID and rates only, as "iw ap start" sends a head: the TIM goes behind them, not 3 bytes further */
	len = 0; CAT(src, len, ssid); CAT(src, len, rates);
	n = 0; CAT(want, n, ssid); CAT(want, n, rates); CAT(want, n, tim);
	CHECK(bcn_put(src, len, len + sizeof(tim), tim, sizeof(tim), out) == n && !memcmp(out, want, n),
	      "TIM behind SSID and rates when there is no DS element");

	/* a 5 GHz beacon: no DS element, the tail starts with the country: the TIM goes in front of it, whole */
	len = 0; CAT(src, len, ssid); CAT(src, len, rates); CAT(src, len, country); CAT(src, len, erp);
	n = 0; CAT(want, n, ssid); CAT(want, n, rates); CAT(want, n, tim); CAT(want, n, country); CAT(want, n, erp);
	CHECK(bcn_put(src, len, len + sizeof(tim), tim, sizeof(tim), out) == n && !memcmp(out, want, n),
	      "TIM in front of the first element of the tail");

	/* with a DS element: behind it */
	len = 0; CAT(src, len, ssid); CAT(src, len, rates); CAT(src, len, ds); CAT(src, len, erp);
	n = 0; CAT(want, n, ssid); CAT(want, n, rates); CAT(want, n, ds); CAT(want, n, tim); CAT(want, n, erp);
	CHECK(bcn_put(src, len, 150, tim, sizeof(tim), out) == n && !memcmp(out, want, n), "TIM behind the DS element");

	/* a TIM that is there is replaced, by a longer and by a shorter one, and what is behind it stays whole */
	memcpy(src, want, n); len = n;
	n = 0; CAT(want, n, ssid); CAT(want, n, rates); CAT(want, n, ds); CAT(want, n, tim7); CAT(want, n, erp);
	CHECK(bcn_put(src, len, len + 3, tim7, sizeof(tim7), out) == n && !memcmp(out, want, n), "a longer TIM replaces the TIM");
	CHECK(bcn_put(src, len, len + 2, tim7, sizeof(tim7), out) == 0 && !memcmp(out, src, len),
	      "a longer TIM with one byte too little room: refused, nothing written");
	memcpy(src, want, n); len = n;
	CHECK(bcn_put(src, len, len - 1, tim, sizeof(tim), out) == 0, "elements longer than the room, though the result would fit");
	n = 0; CAT(want, n, ssid); CAT(want, n, rates); CAT(want, n, ds); CAT(want, n, tim); CAT(want, n, erp);
	CHECK(bcn_put(src, len, len, tim, sizeof(tim), out) == n && !memcmp(out, want, n), "a shorter TIM replaces the TIM");

	/* a DS element for a beacon that has none: behind the rates */
	len = 0; CAT(src, len, ssid); CAT(src, len, rates); CAT(src, len, country);
	n = 0; CAT(want, n, ssid); CAT(want, n, rates); CAT(want, n, ds); CAT(want, n, country);
	CHECK(bcn_put(src, len, len + sizeof(ds), ds, sizeof(ds), out) == n && !memcmp(out, want, n), "DS behind the rates");

	/* no room, no elements, more elements than room, and things that are not one element */
	len = 0; CAT(src, len, ssid); CAT(src, len, rates);
	CHECK(bcn_put(src, len, len + sizeof(tim) - 1, tim, sizeof(tim), out) == 0 && !memcmp(out, src, len),
	      "one byte too little room: refused, nothing written");
	CHECK(bcn_put(src, 0, sizeof(tim), tim, sizeof(tim), out) == sizeof(tim) && !memcmp(out, tim, sizeof(tim)), "into no elements");
	CHECK(bcn_put(src, len, len - 1, tim, sizeof(tim), out) == 0, "elements longer than the room");
	CHECK(bcn_put(src, len, 150, tim, sizeof(tim) - 1, out) == 0, "an element cut short");
	CHECK(bcn_put(src, len, 150, src, len, out) == 0, "two elements are not one");
	CHECK(bcn_put(src, len, 150, tim, 1, out) == 0 && bcn_put(src, len, 150, tim, 0, out) == 0, "less than an element header");
	CHECK(rtw_bcn_ie_put(NULL, 0, 150, tim, sizeof(tim)) == 0, "no buffer");

	/* bytes at the end that are no whole element stay behind the TIM */
	len = 0; CAT(src, len, ssid); CAT(src, len, rates); src[len++] = 7; src[len++] = 200; src[len++] = 'U';
	n = 0; CAT(want, n, ssid); CAT(want, n, rates); CAT(want, n, tim); want[n++] = 7; want[n++] = 200; want[n++] = 'U';
	CHECK(bcn_put(src, len, len + sizeof(tim), tim, sizeof(tim), out) == n && !memcmp(out, want, n), "in front of a cut element");
#undef CAT

	/*
	 * random elements in the order of their IDs, each ID once, without the
	 * one put: afterwards the walk finds every one of them unchanged, and
	 * the new one once, between the lower and the higher IDs
	 */
	for (k = 0; k < iters; k++) {
		u8 e[2 + 9];
		u8 id = (u8)(1 + t_rand(r) % 60), cur = 0;
		struct rtw_ie_iter it;
		struct rtw_ie ie;
		u32 seen = 0, got, pos = 0;

		len = 0;
		while (len + 2 + 9 <= 100) {
			u8 l = (u8)(t_rand(r) % 10);

			if (cur > 240)
				break;
			cur = (u8)(cur + (len ? 1 : 0) + t_rand(r) % 6);
			if (cur == id)
				cur++;
			src[len] = cur; src[len + 1] = l;
			for (i = 0; i < l; i++)
				src[len + 2 + i] = (u8)t_rand(r);
			len += 2 + l;
			if (t_rand(r) % 5 == 0)
				break;
		}
		e[0] = id; e[1] = (u8)(t_rand(r) % 10);
		for (i = 0; i < e[1]; i++)
			e[2 + i] = (u8)t_rand(r);
		n = 2u + e[1];

		got = bcn_put(src, len, len + n, e, n, out);
		CHECK(got == len + n, "random: %u + %u gives %u", len, n, got);
		rtw_ie_iter_init(&it, out, got);
		cur = 0;
		while (rtw_ie_next(&it, &ie)) {
			CHECK(ie.id >= cur, "random: ID %u behind ID %u", ie.id, cur);
			cur = ie.id;
			if (ie.id == id) {
				seen++;
				CHECK(ie.len == e[1] && !memcmp(ie.data, e + 2, e[1]), "random: the element put is not what was handed in");
			} else {
				CHECK(pos + 2u + ie.len <= len && !memcmp(ie.start, src + pos, 2u + ie.len),
				      "random: an element changed at %u", pos);
				pos += 2u + ie.len;
			}
		}
		CHECK(seen == 1 && pos == len && it.remain == 0, "random: seen %u, %u of %u bytes kept", seen, pos, len);
	}
}

/* rtw_bcn_ie_del() on elements of exactly len bytes: what it returns, the result copied to out */
static u32 bcn_del(const u8 *src, u32 len, u8 id, u8 *out)
{
	u8 *b = t_exact(src, len);
	u32 r = rtw_bcn_ie_del(b, len, id);

	memcpy(out, b, len);
	t_exact_free(b, len);
	return r;
}

static void test_bcn_ie_del(void)
{
	static const u8 ssid[] = { 0, 2, 'a', 'p' }, rates[] = { 1, 4, 0x8c, 0x12, 0x98, 0x24 };
	static const u8 erp[] = { 42, 1, 0 }, xr[] = { 50, 2, 0x30, 0x48 }, empty[] = { 42, 0 };
	u8 src[64], out[64], want[64];
	u32 len, n;

#define CAT(buf, at, e) do { memcpy((buf) + (at), e, sizeof(e)); (at) += sizeof(e); } while (0)
	/* from the middle: what is behind it moves up */
	len = 0; CAT(src, len, ssid); CAT(src, len, rates); CAT(src, len, erp); CAT(src, len, xr);
	n = 0; CAT(want, n, ssid); CAT(want, n, rates); CAT(want, n, xr);
	CHECK(bcn_del(src, len, 42, out) == n && !memcmp(out, want, n), "an element taken out of the middle");
	/* the last one, and the first one */
	n = 0; CAT(want, n, ssid); CAT(want, n, rates); CAT(want, n, erp);
	CHECK(bcn_del(src, len, 50, out) == n && !memcmp(out, want, n), "the last element taken out");
	n = 0; CAT(want, n, rates); CAT(want, n, erp); CAT(want, n, xr);
	CHECK(bcn_del(src, len, 0, out) == n && !memcmp(out, want, n), "the first element taken out");
	/* one that is not there: nothing changes */
	CHECK(bcn_del(src, len, 3, out) == len && !memcmp(out, src, len), "no such element: unchanged");
	/* only the first of two with the same ID */
	len = 0; CAT(src, len, ssid); CAT(src, len, erp); CAT(src, len, rates); CAT(src, len, erp);
	n = 0; CAT(want, n, ssid); CAT(want, n, rates); CAT(want, n, erp);
	CHECK(bcn_del(src, len, 42, out) == n && !memcmp(out, want, n), "the first of two with the ID");
	/* an element with no body is an element */
	len = 0; CAT(src, len, ssid); CAT(src, len, empty); CAT(src, len, xr);
	n = 0; CAT(want, n, ssid); CAT(want, n, xr);
	CHECK(bcn_del(src, len, 42, out) == n && !memcmp(out, want, n), "an element with no body");
	/* one that is cut short by the end of the buffer is not found, and nothing behind the buffer is read */
	len = 0; CAT(src, len, ssid); CAT(src, len, xr);
	CHECK(bcn_del(src, len - 1, 50, out) == len - 1 && !memcmp(out, src, len - 1), "a cut element stays");
	CHECK(rtw_bcn_ie_del(NULL, 0, 0) == 0, "no buffer");
#undef CAT
}

/*
 * The state that decides whether the line about an element that found no
 * room in a beacon is printed (rtw_bcn_ie_no_room() in core/rtw_ap.c): one
 * line per element per period on each adapter, so a refusal of one element
 * neither hides the refusal of another nor the same refusal on another
 * adapter. The period starts with its first line, whatever the tick value,
 * and the tick counter may wrap inside it.
 */
static void test_bcn_log(void)
{
	static const u32 starts[] = { 0, 1, 12345, 0x7fffffffu, 0xfffffff0u };
	const u32 period = 60 * 250;
	struct rtw_bcn_log a, b;
	unsigned int i, id;

	for (i = 0; i < sizeof(starts) / sizeof(starts[0]); i++) {
		u32 t = starts[i];

		memset(&a, 0, sizeof(a));
		memset(&b, 0, sizeof(b));
		CHECK(rtw_bcn_log_due(&a, 5, t, period) == 1, "start %#x: the first line", t);
		CHECK(rtw_bcn_log_due(&a, 5, t + 1, period) == 0, "start %#x: the same element in the period", t);
		CHECK(rtw_bcn_log_due(&a, 42, t + 2, period) == 1, "start %#x: another element in the period", t);
		CHECK(rtw_bcn_log_due(&a, 50, t + 3, period) == 1, "start %#x: a third element in the period", t);
		CHECK(rtw_bcn_log_due(&b, 5, t + 4, period) == 1, "start %#x: the same element on another adapter", t);
		CHECK(rtw_bcn_log_due(&a, 42, t + period - 1, period) == 0, "start %#x: the last tick of the period", t);
		CHECK(rtw_bcn_log_due(&a, 42, t + period, period) == 1, "start %#x: the element after the period", t);
		CHECK(rtw_bcn_log_due(&a, 42, t + period + 1, period) == 0, "start %#x: once in the next period", t);
		CHECK(rtw_bcn_log_due(&a, 5, t + period + 2, period) == 1, "start %#x: the first element again", t);
	}
	/* every ID, 0 and 255 included, once */
	memset(&a, 0, sizeof(a));
	for (id = 0; id < 256; id++)
		CHECK(rtw_bcn_log_due(&a, (u8)id, 7, period) == 1, "element %u: the first line", id);
	for (id = 0; id < 256; id++)
		CHECK(rtw_bcn_log_due(&a, (u8)id, 8, period) == 0, "element %u: no second line", id);
}

/*
 * The elements of a beacon at AP start, len bytes as "iw ap start" hands
 * them over (SSID, rates, a TIM of tim bytes when tim, then vendor elements
 * up to len) into b: 1, or 0 when no such split of len exists.
 */
static int bcn_room_ies(u8 *b, u32 len, u32 tim)
{
	static const u8 head[] = { 0, 2, 'a', 'p', 1, 4, 0x8c, 0x12, 0x98, 0x24 };
	u32 at = sizeof(head), r, n;

	if (len < at + tim)
		return 0;
	memcpy(b, head, at);
	if (tim) {
		b[at] = 5;
		b[at + 1] = (u8)(tim - 2);
		memset(b + at + 2, 0, tim - 2);
		if (tim >= 4)
			b[at + 3] = 1;	/* DTIM period */
		at += tim;
	}
	for (; at < len; at += n) {
		r = len - at;
		n = r > 257 ? (r - 257 >= 2 ? 257 : r - 2) : r;
		if (n < 2)
			return 0;
		b[at] = 221;
		b[at + 1] = (u8)(n - 2);
		memset(b + at + 2, 0, n - 2);
	}
	return 1;
}

/*
 * The room the DS parameter set is put in at AP start
 * (cfg80211_rtw_add_beacon() in os_dep/linux/ioctl_cfg80211.c): the
 * elements and the 24 bytes of header the buffer has to spare, at most what
 * a network holds (768 bytes, 12 of them fixed). The TIM the driver puts in
 * afterwards (rtw_set_tim_ie(), 6 bytes with no station asleep, in place of
 * a TIM the beacon brings) still fits wherever it fit without the DS
 * element, and the DS element goes in wherever both fit.
 */
static void test_bcn_room_keep_tim(void)
{
	static const u8 ds[] = { 3, 1, 36 }, tim[] = { 5, 4, 0, 1, 0, 0 };
	static const u32 tims[] = { 0, 6, 3, 8 };
	const u32 cap = 768 - 12;
	static u8 src[768 - 12];
	u32 i, len;

	for (i = 0; i < sizeof(tims) / sizeof(tims[0]); i++) {
		u32 have = tims[i];

		for (len = 10 + have; len <= cap; len++) {
			u32 max = len + 24 < cap ? len + 24 : cap, room, n, after;
			int fit, ds_fits, tim_fits;
			u8 *b;

			if (!bcn_room_ies(src, len, have))
				continue;
			fit = len - have + sizeof(tim) <= cap;
			ds_fits = len + sizeof(ds) <= max && len + sizeof(ds) - have + sizeof(tim) <= cap;

			b = t_exact(src, cap);
			room = rtw_bcn_room_keep_tim(b, len, max);
			n = rtw_bcn_ie_put(b, len, room, ds, sizeof(ds));
			after = n ? n : len;
			tim_fits = rtw_bcn_ie_put(b, after, cap, tim, sizeof(tim)) != 0;
			t_exact_free(b, cap);

			CHECK(!fit || tim_fits, "len %u, TIM %u: the TIM no longer fits behind the DS element", len, have);
			CHECK((n != 0) == ds_fits, "len %u, TIM %u: DS put %u, both fit %d", len, have, n, ds_fits);
		}
	}
}

/*
 * rtw_frame_room() and rtw_ie_put_room(): the frame is a heap buffer of
 * exactly its room, so the sanitizer flags the first byte written past the
 * end; a block that does not fit writes nothing, returns 0 and leaves the
 * pointer, and a later smaller block still goes in.
 */
static void test_ie_put_room(void)
{
	static const u8 big[40] = { 0xdd, 38 }, small[6] = { 0xdd, 4, 1, 2, 3, 4 };
	static u8 fill[48];
	u32 room, n;

	memset(fill, 0xee, sizeof(fill));
	for (room = 0; room <= 48; room++) {
		u8 *buf = t_exact(fill, room), *pframe, *end;
		u32 put, put2;

		pframe = buf;
		end = buf + room;
		CHECK(rtw_frame_room(pframe, end) == room, "room %u: the room of an empty frame is not it", room);

		put = rtw_ie_put_room(&pframe, end, big, sizeof(big));
		CHECK((put == sizeof(big)) == (room >= sizeof(big)), "room %u: a block of %zu bytes put %u", room, sizeof(big), put);
		CHECK(pframe == buf + put, "room %u: the pointer moved %ld for %u bytes put", room, (long)(pframe - buf), put);
		if (!put && room)
			CHECK(buf[0] == 0xee,"room %u: a block that does not fit wrote a byte", room);
		else
			CHECK(!memcmp(buf, big, put), "room %u: the bytes put are not the block", room);

		/* the next, smaller block goes in where it fits behind */
		put2 = rtw_ie_put_room(&pframe, end, small, sizeof(small));
		CHECK((put2 == sizeof(small)) == (room - put >= sizeof(small)), "room %u: a block of %zu bytes behind %u put %u", room, sizeof(small), put, put2);
		CHECK(pframe == buf + put + put2, "room %u: the pointer is not behind what was put", room);
		CHECK(rtw_frame_room(pframe, end) == room - put - put2, "room %u: the room left is wrong", room);
		for (n = put + put2; n < room; n++)
			CHECK(buf[n] == 0xee, "room %u: a byte behind what was put changed", room);

		/* nothing to put, a pointer at or past the end */
		CHECK(rtw_ie_put_room(&pframe, end, small, 0) == 0 && pframe == buf + put + put2, "room %u: an empty block moved the pointer", room);
		pframe = end;
		CHECK(rtw_frame_room(pframe, end) == 0 && rtw_ie_put_room(&pframe, end, small, 1) == 0 && pframe == end, "room %u: a block fits at the end", room);

		t_exact_free(buf, room);
	}

	/* exact: a block of the full room fits, one more byte does not, the frame being the room and no more */
	{
		u8 *frame = t_exact(big, sizeof(big)), *p = frame;

		CHECK(rtw_ie_put_room(&p, frame + sizeof(big), big, sizeof(big)) == sizeof(big) && p == frame + sizeof(big), "a block of exactly the room did not fit");
		t_exact_free(frame, sizeof(big));
		frame = malloc(sizeof(big));
		if (!frame)
			abort();
		p = frame;
		CHECK(rtw_ie_put_room(&p, frame + sizeof(big) - 1, big, sizeof(big)) == 0 && p == frame, "a block one byte over the room was put");
		/* a pointer already past the end has no room (the bytes are there, only the end says no) */
		p = frame + 8;
		CHECK(rtw_frame_room(p, frame + 4) == 0 && rtw_ie_put_room(&p, frame + 4, small, 1) == 0 && p == frame + 8, "a pointer past the end has room");
		free(frame);
	}
}

/*
 * rtw_sae_assoc_due(): an SAE join associates on the success status of its
 * external authentication while it is in the authentication stage, and on
 * nothing else. No PMKSA is asked for: the rule has no input for one.
 */
static void test_sae_assoc_due(void)
{
	static const u16 statuses[] = { 0, 1, 15, 53, 77, 255, 256, 0x8000, 0xffff };
	unsigned int i, m;

	CHECK(rtw_sae_assoc_due(1, 0, 1, 1) == 1, "sae assoc: a success status in the authentication stage");
	/* the callers hand over bits of their state words, not 0 or 1 */
	CHECK(rtw_sae_assoc_due(4, 0, 0x80, 0x100) == 1, "sae assoc: flags given as state bits");

	for (i = 0; i < sizeof(statuses) / sizeof(statuses[0]); i++) {
		for (m = 0; m < 8; m++) {
			int sae = m & 1, linking = (m >> 1) & 1, auth = (m >> 2) & 1;
			int want = sae && linking && auth && statuses[i] == 0;

			CHECK(!!rtw_sae_assoc_due(sae, statuses[i], linking, auth) == want,
			      "sae assoc: sae %d status %u linking %d auth %d", sae, statuses[i], linking, auth);
		}
	}
}

/*
 * rtw_sae_status_for_request(): the status of an external authentication
 * answers the request that is out only if it names that request's BSSID,
 * all six bytes of it. One that names another BSS is the late answer to a
 * join that is over.
 */
static void test_sae_status_for_request(void)
{
	static const u8 req[6] = { 0x02, 0x00, 0x5e, 0x10, 0x20, 0x30 };
	static const u8 zero[6], bcast[6] = { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff };
	u8 other[6];
	unsigned int i, bit;

	CHECK(rtw_sae_status_for_request(req, req), "sae status: the BSSID of the request");
	memcpy(other, req, 6);
	CHECK(rtw_sae_status_for_request(other, req), "sae status: the same BSSID in another buffer");
	CHECK(!rtw_sae_status_for_request(zero, req), "sae status: no BSSID");
	CHECK(!rtw_sae_status_for_request(bcast, req), "sae status: the broadcast address");
	CHECK(!rtw_sae_status_for_request(req, zero), "sae status: no request out");
	for (i = 0; i < 6; i++) {
		for (bit = 0; bit < 8; bit++) {
			memcpy(other, req, 6);
			other[i] ^= (u8)(1u << bit);
			CHECK(!rtw_sae_status_for_request(other, req), "sae status: another BSS, byte %u bit %u", i, bit);
			CHECK(!rtw_sae_status_for_request(req, other), "sae status: another request, byte %u bit %u", i, bit);
		}
	}
}

/*
 * rtw_sae_join_failed(): an SAE join ends on a status of its external
 * authentication that is no success, while it is in the authentication
 * stage, and on nothing else. No status both ends a join and associates it.
 */
static void test_sae_join_failed(void)
{
	static const u16 statuses[] = { 0, 1, 15, 53, 77, 255, 256, 0x8000, 0xffff };
	unsigned int i, m;

	CHECK(rtw_sae_join_failed(1, 1, 1, 1) == 1, "sae fail: a failure status in the authentication stage");
	CHECK(rtw_sae_join_failed(4, 0x100, 0x80, 0x100) == 1, "sae fail: flags given as state bits, a status above 8 bits");

	for (i = 0; i < sizeof(statuses) / sizeof(statuses[0]); i++) {
		for (m = 0; m < 8; m++) {
			int sae = m & 1, linking = (m >> 1) & 1, auth = (m >> 2) & 1;
			int want = sae && linking && auth && statuses[i] != 0;

			CHECK(!!rtw_sae_join_failed(sae, statuses[i], linking, auth) == want,
			      "sae fail: sae %d status %u linking %d auth %d", sae, statuses[i], linking, auth);
			CHECK(!(rtw_sae_join_failed(sae, statuses[i], linking, auth)
				&& rtw_sae_assoc_due(sae, statuses[i], linking, auth)),
			      "sae fail: status %u both ends and associates the join", statuses[i]);
		}
	}
}

/* the body of an HT operation element: the primary channel, then the byte with the secondary channel and the width */
static u8 *ht_op(u8 ch, u8 info, u32 len)
{
	u8 src[64];

	memset(src, 0, sizeof(src));
	src[0] = ch;
	src[1] = info;
	return t_exact(src, len);
}

#define HT_OP_20	0x00	/* no secondary channel, 20 MHz */
#define HT_OP_40_ABOVE	0x05	/* 40 MHz, the secondary channel above: the primary is the lower one */
#define HT_OP_40_BELOW	0x07	/* 40 MHz, the secondary channel below */

/*
 * What a beacon's HT operation element asks of a station's link
 * (rtw_sta_bw_follow()): a 40 MHz link narrows when the AP says 20 MHz and
 * goes back when the AP names the association's pair of channels again; it
 * never gets wider than it was joined, never changes its pair, and a link
 * 80 MHz wide or an element that is no HT operation element changes nothing.
 */
static void test_sta_bw_follow(void)
{
	static const u8 chs[] = { 1, 6 };
	unsigned int info, can40, link_bw, assoc_bw, assoc_offset, a, b, c;
	u32 len;
	u8 *e;

	/* a link the AP never narrows: nothing changes, whatever side the element names */
	e = ht_op(6, HT_OP_40_ABOVE, 22);
	CHECK(rtw_sta_bw_follow(e, 22, 1, 6, RTW_LINK_BW_40, 6, RTW_LINK_BW_40, RTW_LINK_OFFSET_LOWER) == RTW_BW_FOLLOW_KEEP,
	      "follow: a 40 MHz link whose AP says 40 MHz stays");
	t_exact_free(e, 22);
	e = ht_op(6, HT_OP_40_BELOW, 22);
	CHECK(rtw_sta_bw_follow(e, 22, 1, 6, RTW_LINK_BW_40, 6, RTW_LINK_BW_40, RTW_LINK_OFFSET_LOWER) == RTW_BW_FOLLOW_KEEP,
	      "follow: a 40 MHz link whose AP names the other side stays");
	t_exact_free(e, 22);

	/* the AP narrows: 20 MHz said outright, a width bit without a secondary channel, a secondary channel without the width bit */
	e = ht_op(6, HT_OP_20, 22);
	CHECK(rtw_sta_bw_follow(e, 22, 1, 6, RTW_LINK_BW_40, 6, RTW_LINK_BW_40, RTW_LINK_OFFSET_LOWER) == RTW_BW_FOLLOW_NARROW,
	      "follow: a 40 MHz link whose AP says 20 MHz narrows");
	CHECK(rtw_sta_bw_follow(e, 22, 1, 6, RTW_LINK_BW_20, 6, RTW_LINK_BW_40, RTW_LINK_OFFSET_LOWER) == RTW_BW_FOLLOW_KEEP,
	      "follow: a narrowed link whose AP still says 20 MHz stays");
	t_exact_free(e, 22);
	e = ht_op(6, 0x04, 22);
	CHECK(rtw_sta_bw_follow(e, 22, 1, 6, RTW_LINK_BW_40, 6, RTW_LINK_BW_40, RTW_LINK_OFFSET_LOWER) == RTW_BW_FOLLOW_NARROW,
	      "follow: the width bit without a secondary channel is 20 MHz");
	t_exact_free(e, 22);
	e = ht_op(6, 0x01, 22);
	CHECK(rtw_sta_bw_follow(e, 22, 1, 6, RTW_LINK_BW_40, 6, RTW_LINK_BW_40, RTW_LINK_OFFSET_LOWER) == RTW_BW_FOLLOW_NARROW,
	      "follow: a secondary channel without the width bit is 20 MHz");
	t_exact_free(e, 22);
	/* an adapter that may not use 40 MHz there takes every element as 20 MHz */
	e = ht_op(6, HT_OP_40_ABOVE, 22);
	CHECK(rtw_sta_bw_follow(e, 22, 0, 6, RTW_LINK_BW_40, 6, RTW_LINK_BW_40, RTW_LINK_OFFSET_LOWER) == RTW_BW_FOLLOW_NARROW,
	      "follow: 40 MHz the adapter may not use is 20 MHz");
	CHECK(rtw_sta_bw_follow(e, 22, 0, 6, RTW_LINK_BW_20, 6, RTW_LINK_BW_40, RTW_LINK_OFFSET_LOWER) == RTW_BW_FOLLOW_KEEP,
	      "follow: no widening to 40 MHz the adapter may not use");

	/* the AP widens again, to the pair the link was joined on: on either side, on either band */
	CHECK(rtw_sta_bw_follow(e, 22, 1, 6, RTW_LINK_BW_20, 6, RTW_LINK_BW_40, RTW_LINK_OFFSET_LOWER) == RTW_BW_FOLLOW_WIDEN,
	      "follow: a narrowed link whose AP says the association's 40 MHz again widens");
	/* never above what the join settled */
	CHECK(rtw_sta_bw_follow(e, 22, 1, 6, RTW_LINK_BW_20, 6, RTW_LINK_BW_20, RTW_LINK_OFFSET_NONE) == RTW_BW_FOLLOW_KEEP,
	      "follow: a link joined 20 MHz wide never widens");
	CHECK(rtw_sta_bw_follow(e, 22, 1, 6, RTW_LINK_BW_20, 6, RTW_LINK_BW_20, RTW_LINK_OFFSET_LOWER) == RTW_BW_FOLLOW_KEEP,
	      "follow: a link joined 20 MHz wide never widens, whatever offset is kept with it");
	CHECK(rtw_sta_bw_follow(e, 22, 1, 6, RTW_LINK_BW_20, 6, RTW_LINK_BW_80, RTW_LINK_OFFSET_LOWER) == RTW_BW_FOLLOW_KEEP,
	      "follow: a link joined 80 MHz wide is not this element's to widen");
	/* never to another pair of channels than the join's */
	CHECK(rtw_sta_bw_follow(e, 22, 1, 6, RTW_LINK_BW_20, 6, RTW_LINK_BW_40, RTW_LINK_OFFSET_UPPER) == RTW_BW_FOLLOW_KEEP,
	      "follow: no widening to the side the join did not settle");
	CHECK(rtw_sta_bw_follow(e, 22, 1, 6, RTW_LINK_BW_20, 6, RTW_LINK_BW_40, RTW_LINK_OFFSET_NONE) == RTW_BW_FOLLOW_KEEP,
	      "follow: no widening when the join kept no side");
	CHECK(rtw_sta_bw_follow(e, 22, 1, 1, RTW_LINK_BW_20, 6, RTW_LINK_BW_40, RTW_LINK_OFFSET_LOWER) == RTW_BW_FOLLOW_KEEP,
	      "follow: no widening of a link that left the channel it was joined on");
	CHECK(rtw_sta_bw_follow(e, 22, 1, 1, RTW_LINK_BW_20, 1, RTW_LINK_BW_40, RTW_LINK_OFFSET_LOWER) == RTW_BW_FOLLOW_KEEP,
	      "follow: no widening by an element that names another primary channel");
	t_exact_free(e, 22);
	e = ht_op(40, HT_OP_40_BELOW, 22);
	CHECK(rtw_sta_bw_follow(e, 22, 1, 40, RTW_LINK_BW_20, 40, RTW_LINK_BW_40, RTW_LINK_OFFSET_UPPER) == RTW_BW_FOLLOW_WIDEN,
	      "follow: a narrowed link widens again with the secondary channel below");
	CHECK(rtw_sta_bw_follow(e, 22, 1, 40, RTW_LINK_BW_20, 40, RTW_LINK_BW_40, RTW_LINK_OFFSET_LOWER) == RTW_BW_FOLLOW_KEEP,
	      "follow: no widening to the side below when the join settled the side above");

	/* a link 80 MHz wide or wider: its width is not this element's */
	CHECK(rtw_sta_bw_follow(e, 22, 1, 40, RTW_LINK_BW_80, 40, RTW_LINK_BW_80, RTW_LINK_OFFSET_UPPER) == RTW_BW_FOLLOW_KEEP,
	      "follow: an 80 MHz link stays at an element that says 40 MHz");
	t_exact_free(e, 22);
	e = ht_op(40, HT_OP_20, 22);
	CHECK(rtw_sta_bw_follow(e, 22, 1, 40, RTW_LINK_BW_80, 40, RTW_LINK_BW_80, RTW_LINK_OFFSET_UPPER) == RTW_BW_FOLLOW_KEEP,
	      "follow: an 80 MHz link stays at an element that says 20 MHz");
	CHECK(rtw_sta_bw_follow(e, 22, 1, 40, 3, 40, 3, RTW_LINK_OFFSET_UPPER) == RTW_BW_FOLLOW_KEEP,
	      "follow: a 160 MHz link stays at an element that says 20 MHz");
	t_exact_free(e, 22);

	/* an element longer than an HT operation element is none: neither narrowed nor widened by */
	e = ht_op(6, HT_OP_20, 23);
	CHECK(rtw_sta_bw_follow(e, 23, 1, 6, RTW_LINK_BW_40, 6, RTW_LINK_BW_40, RTW_LINK_OFFSET_LOWER) == RTW_BW_FOLLOW_KEEP,
	      "follow: an element of 23 bytes does not narrow");
	t_exact_free(e, 23);
	e = ht_op(6, HT_OP_40_ABOVE, 23);
	CHECK(rtw_sta_bw_follow(e, 23, 1, 6, RTW_LINK_BW_20, 6, RTW_LINK_BW_40, RTW_LINK_OFFSET_LOWER) == RTW_BW_FOLLOW_KEEP,
	      "follow: an element of 23 bytes does not widen");
	t_exact_free(e, 23);
	e = ht_op(6, HT_OP_40_ABOVE, 60);
	CHECK(rtw_sta_bw_follow(e, 255, 1, 6, RTW_LINK_BW_20, 6, RTW_LINK_BW_40, RTW_LINK_OFFSET_LOWER) == RTW_BW_FOLLOW_KEEP,
	      "follow: an element of 255 bytes does not widen");
	t_exact_free(e, 60);
	/* the two bytes read are all an element needs; of a shorter one nothing is read */
	e = ht_op(6, HT_OP_20, 2);
	CHECK(rtw_sta_bw_follow(e, 2, 1, 6, RTW_LINK_BW_40, 6, RTW_LINK_BW_40, RTW_LINK_OFFSET_LOWER) == RTW_BW_FOLLOW_NARROW,
	      "follow: an element of two bytes narrows");
	t_exact_free(e, 2);
	e = ht_op(6, HT_OP_40_ABOVE, 2);
	CHECK(rtw_sta_bw_follow(e, 2, 1, 6, RTW_LINK_BW_20, 6, RTW_LINK_BW_40, RTW_LINK_OFFSET_LOWER) == RTW_BW_FOLLOW_WIDEN,
	      "follow: an element of two bytes widens");
	t_exact_free(e, 2);
	for (len = 0; len < 2; len++) {
		e = ht_op(6, HT_OP_20, len);
		CHECK(rtw_sta_bw_follow(e, len, 1, 6, RTW_LINK_BW_40, 6, RTW_LINK_BW_40, RTW_LINK_OFFSET_LOWER) == RTW_BW_FOLLOW_KEEP,
		      "follow: an element of %u bytes changes nothing", len);
		CHECK(rtw_sta_bw_follow(e, len, 1, 6, RTW_LINK_BW_20, 6, RTW_LINK_BW_40, RTW_LINK_OFFSET_LOWER) == RTW_BW_FOLLOW_KEEP,
		      "follow: an element of %u bytes does not widen", len);
		t_exact_free(e, len);
	}

	/* every low nibble of the byte, against the rule written out once more */
	for (info = 0; info < 16; info++)
	for (can40 = 0; can40 < 2; can40++)
	for (link_bw = 0; link_bw < 4; link_bw++)
	for (assoc_bw = 0; assoc_bw < 4; assoc_bw++)
	for (assoc_offset = 0; assoc_offset < 3; assoc_offset++)
	for (a = 0; a < 2; a++)
	for (b = 0; b < 2; b++)
	for (c = 0; c < 2; c++) {
		u8 el_ch = chs[a], link_ch = chs[b], assoc_ch = chs[c];
		int el40 = can40 && (info & 4) && ((info & 3) == 1 || (info & 3) == 3);
		unsigned int el_offset = !el40 ? 0 : (info & 3) == 1 ? 1 : 2;
		int want = RTW_BW_FOLLOW_KEEP;

		if (link_bw == 1 && !el40)
			want = RTW_BW_FOLLOW_NARROW;
		else if (link_bw == 0 && el40 && assoc_bw == 1 && el_offset == assoc_offset
			 && el_ch == assoc_ch && link_ch == assoc_ch)
			want = RTW_BW_FOLLOW_WIDEN;
		e = ht_op(el_ch, (u8)info, 22);
		CHECK(rtw_sta_bw_follow(e, 22, (int)can40, link_ch, (u8)link_bw, assoc_ch, (u8)assoc_bw, (u8)assoc_offset) == want,
		      "follow: byte %#x can40 %u link ch %u bw %u, joined ch %u bw %u offset %u, element ch %u: want %d",
		      info, can40, link_ch, link_bw, assoc_ch, assoc_bw, assoc_offset, el_ch, want);
		t_exact_free(e, 22);
	}
}

/*
 * The step a widening queues, when its turn comes (rtw_sta_bw_widen_due()),
 * whether the radio has to be tuned for it (rtw_sta_bw_tune_due()), and
 * whether what the interfaces share carries the widened link
 * (rtw_sta_bw_carried()).
 */
static void test_sta_bw_widen(void)
{
	unsigned int m, link_bw, assoc_bw, rbw, bw, roff, off;

	CHECK(rtw_sta_bw_widen_due(1, 1, 6, RTW_LINK_BW_20, 6, RTW_LINK_BW_40, 1) == 1,
	      "widen: a narrowed station link the AP asked to widen, its pair in the plan");
	CHECK(rtw_sta_bw_widen_due(0, 1, 6, RTW_LINK_BW_20, 6, RTW_LINK_BW_40, 1) == 0,
	      "widen: not when the AP said 20 MHz again meanwhile");
	CHECK(rtw_sta_bw_widen_due(1, 0, 6, RTW_LINK_BW_20, 6, RTW_LINK_BW_40, 1) == 0,
	      "widen: not when the link is over");
	CHECK(rtw_sta_bw_widen_due(1, 1, 6, RTW_LINK_BW_40, 6, RTW_LINK_BW_40, 1) == 0,
	      "widen: not a link that is wide already");
	CHECK(rtw_sta_bw_widen_due(1, 1, 6, RTW_LINK_BW_20, 6, RTW_LINK_BW_20, 1) == 0,
	      "widen: not a link joined 20 MHz wide");
	CHECK(rtw_sta_bw_widen_due(1, 1, 6, RTW_LINK_BW_20, 6, RTW_LINK_BW_80, 1) == 0,
	      "widen: not a link joined 80 MHz wide");
	CHECK(rtw_sta_bw_widen_due(1, 1, 11, RTW_LINK_BW_20, 6, RTW_LINK_BW_40, 1) == 0,
	      "widen: not a link that left the channel it was joined on");
	CHECK(rtw_sta_bw_widen_due(1, 1, 6, RTW_LINK_BW_20, 6, RTW_LINK_BW_40, 0) == 0,
	      "widen: not to a pair the channel set in force lacks a channel of");

	for (m = 0; m < 16; m++)
	for (link_bw = 0; link_bw < 4; link_bw++)
	for (assoc_bw = 0; assoc_bw < 4; assoc_bw++) {
		int asked = m & 1, linked = (m >> 1) & 1, same_ch = (m >> 2) & 1, plan = (m >> 3) & 1;
		int want = asked && linked && same_ch && plan && link_bw == 0 && assoc_bw == 1;

		CHECK(!!rtw_sta_bw_widen_due(asked, linked, same_ch ? 6 : 11, (u8)link_bw, 6, (u8)assoc_bw, plan) == want,
		      "widen: asked %d linked %d same channel %d plan %d link bw %u joined bw %u", asked, linked, same_ch, plan, link_bw, assoc_bw);
	}

	CHECK(rtw_sta_bw_tune_due(6, RTW_LINK_BW_20, RTW_LINK_OFFSET_NONE, 6, RTW_LINK_BW_40, RTW_LINK_OFFSET_LOWER) == 1,
	      "tune: the radio stands 20 MHz wide on the widened link's channel");
	CHECK(rtw_sta_bw_tune_due(6, RTW_LINK_BW_40, RTW_LINK_OFFSET_LOWER, 6, RTW_LINK_BW_40, RTW_LINK_OFFSET_LOWER) == 0,
	      "tune: the radio never left the link's 40 MHz");
	CHECK(rtw_sta_bw_tune_due(6, RTW_LINK_BW_40, RTW_LINK_OFFSET_UPPER, 6, RTW_LINK_BW_40, RTW_LINK_OFFSET_LOWER) == 1,
	      "tune: the radio stands 40 MHz wide on the other side");
	CHECK(rtw_sta_bw_tune_due(11, RTW_LINK_BW_20, RTW_LINK_OFFSET_NONE, 6, RTW_LINK_BW_40, RTW_LINK_OFFSET_LOWER) == 0,
	      "tune: the radio is away on another channel");
	CHECK(rtw_sta_bw_tune_due(6, RTW_LINK_BW_40, RTW_LINK_OFFSET_LOWER, 6, RTW_LINK_BW_20, RTW_LINK_OFFSET_NONE) == 0,
	      "tune: never down");
	CHECK(rtw_sta_bw_tune_due(6, RTW_LINK_BW_80, RTW_LINK_OFFSET_LOWER, 6, RTW_LINK_BW_40, RTW_LINK_OFFSET_LOWER) == 0,
	      "tune: never down from 80 MHz");

	for (m = 0; m < 2; m++)
	for (rbw = 0; rbw < 3; rbw++)
	for (bw = 0; bw < 3; bw++)
	for (roff = 0; roff < 3; roff++)
	for (off = 0; off < 3; off++) {
		int want = m && (rbw < bw || (rbw == bw && roff != off));

		CHECK(!!rtw_sta_bw_tune_due(m ? 6 : 11, (u8)rbw, (u8)roff, 6, (u8)bw, (u8)off) == want,
		      "tune: radio on the channel %u, %u wide offset %u; link %u wide offset %u", m, rbw, roff, bw, off);
	}

	CHECK(rtw_sta_bw_carried(1, 6, RTW_LINK_BW_40, RTW_LINK_OFFSET_LOWER, 6, RTW_LINK_BW_40, RTW_LINK_OFFSET_LOWER) == 1,
	      "carried: the interfaces share the link's own pair");
	CHECK(rtw_sta_bw_carried(2, 36, RTW_LINK_BW_80, RTW_LINK_OFFSET_LOWER, 36, RTW_LINK_BW_40, RTW_LINK_OFFSET_LOWER) == 1,
	      "carried: two interfaces share 80 MHz with the pair inside");
	CHECK(rtw_sta_bw_carried(0, 0, RTW_LINK_BW_20, RTW_LINK_OFFSET_NONE, 6, RTW_LINK_BW_40, RTW_LINK_OFFSET_LOWER) == 0,
	      "carried: not when nothing is shared");
	CHECK(rtw_sta_bw_carried(0, 6, RTW_LINK_BW_40, RTW_LINK_OFFSET_LOWER, 6, RTW_LINK_BW_40, RTW_LINK_OFFSET_LOWER) == 0,
	      "carried: not when nothing is shared, whatever the values say");
	CHECK(rtw_sta_bw_carried(1, 11, RTW_LINK_BW_40, RTW_LINK_OFFSET_LOWER, 6, RTW_LINK_BW_40, RTW_LINK_OFFSET_LOWER) == 0,
	      "carried: not on another channel");
	CHECK(rtw_sta_bw_carried(1, 6, RTW_LINK_BW_20, RTW_LINK_OFFSET_NONE, 6, RTW_LINK_BW_40, RTW_LINK_OFFSET_LOWER) == 0,
	      "carried: not 20 MHz wide (a beacon narrowed the link again)");
	CHECK(rtw_sta_bw_carried(1, 6, RTW_LINK_BW_40, RTW_LINK_OFFSET_UPPER, 6, RTW_LINK_BW_40, RTW_LINK_OFFSET_LOWER) == 0,
	      "carried: not with the secondary channel on the other side");

	for (m = 0; m < 6; m++)
	for (rbw = 0; rbw < 3; rbw++)
	for (bw = 0; bw < 3; bw++)
	for (roff = 0; roff < 3; roff++)
	for (off = 0; off < 3; off++) {
		int n = (int)(m >> 1), same = m & 1;
		int want = n && same && rbw >= bw && roff == off;

		CHECK(!!rtw_sta_bw_carried(n, same ? 6 : 11, (u8)rbw, (u8)roff, 6, (u8)bw, (u8)off) == want,
		      "carried: %d share, on the channel %d, %u wide offset %u; link %u wide offset %u", n, same, rbw, roff, bw, off);
	}
}

/*
 * A link's life the way the driver runs the rules: the beacon path narrows
 * at once and only asks for a widening; the queued step widens the link,
 * tunes the radio when what the interfaces share carries the pair, brings
 * the copy the interfaces keep of it along, and then widens the AP's entry,
 * or takes the link back; the end of a scan tunes the radio to the link's
 * width and renews the copy; the way back from a frame sent on another
 * channel tunes the radio to the copy. Whatever the order, the entry is
 * never wider than the link, the entry is 40 MHz only when the radio is,
 * and a link whose AP keeps saying one width gets radio, link and entry
 * there.
 */
struct bw_life {
	u8 link_bw, link_off;	/* cur_bwmode, cur_ch_offset */
	u8 sta_bw;		/* the AP entry's width */
	u8 radio_bw, radio_off;
	u8 kept_bw, kept_off;	/* the copy the interfaces keep of what they share */
	int asked, queued, plan;
	int share;		/* whether the interfaces share anything now (not during a channel switch) */
};

static void bw_life_beacon(struct bw_life *l, u8 ap)
{
	u8 *e = ht_op(6, ap, 22);

	switch (rtw_sta_bw_follow(e, 22, 1, 6, l->link_bw, 6, RTW_LINK_BW_40, RTW_LINK_OFFSET_LOWER)) {
	case RTW_BW_FOLLOW_NARROW:
		l->link_bw = RTW_LINK_BW_20;
		l->link_off = RTW_LINK_OFFSET_NONE;
		l->sta_bw = RTW_LINK_BW_20;
		l->asked = 0;
		break;
	case RTW_BW_FOLLOW_WIDEN:
		if (!l->asked)
			l->queued++;
		l->asked = 1;
		break;
	default:
		l->asked = 0;
		break;
	}
	t_exact_free(e, 22);
}

static void bw_life_step(struct bw_life *l)
{
	u8 was_bw = l->link_bw, was_off = l->link_off;
	int due = rtw_sta_bw_widen_due(l->asked, 1, 6, l->link_bw, 6, RTW_LINK_BW_40, l->plan);

	l->asked = 0;
	if (!due)
		return;
	l->link_bw = RTW_LINK_BW_40;
	l->link_off = RTW_LINK_OFFSET_LOWER;
	if (!rtw_sta_bw_carried(l->share, 6, l->link_bw, l->link_off, 6, RTW_LINK_BW_40, RTW_LINK_OFFSET_LOWER)) {
		l->link_bw = was_bw;
		l->link_off = was_off;
		return;
	}
	if (rtw_sta_bw_tune_due(6, l->radio_bw, l->radio_off, 6, l->link_bw, l->link_off)) {
		l->radio_bw = l->link_bw;
		l->radio_off = l->link_off;
	}
	l->kept_bw = l->link_bw;
	l->kept_off = l->link_off;
	l->sta_bw = l->link_bw;
}

static void test_sta_bw_life(struct t_rng *r, unsigned long iters)
{
	struct bw_life l = {
		.link_bw = RTW_LINK_BW_40, .link_off = RTW_LINK_OFFSET_LOWER, .sta_bw = RTW_LINK_BW_40,
		.radio_bw = RTW_LINK_BW_40, .radio_off = RTW_LINK_OFFSET_LOWER,
		.kept_bw = RTW_LINK_BW_40, .kept_off = RTW_LINK_OFFSET_LOWER,
		.plan = 1, .share = 1,
	};
	u8 ap = HT_OP_40_ABOVE;	/* what the AP's beacons say */
	unsigned long i;

	for (i = 0; i < iters; i++) {
		switch (t_below(r, 8)) {
		case 0:	/* the AP changes its width */
			ap = t_below(r, 2) ? HT_OP_40_ABOVE : HT_OP_20;
			break;
		case 1:	/* a beacon is looked at */
		case 2:
			bw_life_beacon(&l, ap);
			break;
		case 3:	/* a queued step runs */
			if (!l.queued)
				break;
			l.queued--;
			bw_life_step(&l);
			break;
		case 4:	/* a scan ends: the radio is tuned to the link's width, and the copy is renewed */
			if (!l.share)
				break;
			l.radio_bw = l.kept_bw = l.link_bw;
			l.radio_off = l.kept_off = l.link_off;
			break;
		case 5:	/* the way back from a frame sent on another channel: the radio is tuned to the copy */
			l.radio_bw = l.kept_bw;
			l.radio_off = l.kept_off;
			break;
		case 6:	/* the channel set in force loses or gets back the secondary channel */
			l.plan = (int)t_below(r, 4) != 0;
			break;
		default: /* the interfaces share nothing for a while, or share again */
			l.share = (int)t_below(r, 4) != 0;
			break;
		}
		CHECK(l.sta_bw <= l.link_bw, "life: the entry is wider than the link at step %lu", i);
		CHECK(l.sta_bw != RTW_LINK_BW_40 || (l.radio_bw == RTW_LINK_BW_40 && l.radio_off == RTW_LINK_OFFSET_LOWER),
		      "life: the entry says 40 MHz while the radio is narrower at step %lu", i);
		CHECK((l.link_bw == RTW_LINK_BW_20) == (l.link_off == RTW_LINK_OFFSET_NONE), "life: width %u with offset %u at step %lu", l.link_bw, l.link_off, i);
	}

	/* the AP stays at 40 MHz, the plan has the pair, the interfaces share: two beacons and the step get all there */
	l.plan = 1;
	l.share = 1;
	for (i = 0; i < 2; i++) {
		bw_life_beacon(&l, HT_OP_40_ABOVE);
		bw_life_step(&l);
	}
	CHECK(l.link_bw == RTW_LINK_BW_40 && l.link_off == RTW_LINK_OFFSET_LOWER && l.sta_bw == RTW_LINK_BW_40
	      && l.radio_bw == RTW_LINK_BW_40 && l.radio_off == RTW_LINK_OFFSET_LOWER
	      && l.kept_bw == RTW_LINK_BW_40 && l.kept_off == RTW_LINK_OFFSET_LOWER,
	      "life: an AP back at 40 MHz gets link %u/%u, entry %u, radio %u/%u and the kept copy %u/%u there",
	      l.link_bw, l.link_off, l.sta_bw, l.radio_bw, l.radio_off, l.kept_bw, l.kept_off);
}

void test_ie(unsigned long iters, u64 seed)
{
	struct t_rng r = { seed ? seed : 0x243f6a8885a308d3ULL };

	test_sae_assoc_due();
	test_sae_status_for_request();
	test_sae_join_failed();
	test_assoc_req_user_ies();
	test_ie_fixed();
	test_attr_fixed();
	test_ie_wmm_last();
	test_attr_u8();
	test_noa();
	test_p2p_ps_beacon();
	test_client_desc();
	test_body_starts();
	test_bcn_ie_min_len();
	test_wmm_edca(iters / 8 + 2000, &r);
	test_sta_bw_follow();
	test_sta_bw_widen();
	test_sec_types_kept();
	test_bcn_data();
	test_ie_whole();
	test_ies_have_wpa();
	test_bcn_ie_put(&r, iters / 8 + 2000);
	test_bcn_ie_del();
	test_bcn_log();
	test_bcn_room_keep_tim();
	test_ie_put_room();
	test_ie_random(iters / 4 + 3000, &r);
	test_auth_challenge(iters / 4 + 3000, &r);
	test_sta_bw_life(&r, iters / 8 + 2000);
}
