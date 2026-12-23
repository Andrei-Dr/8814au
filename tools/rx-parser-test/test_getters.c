// SPDX-License-Identifier: GPL-2.0
/*
 * The element and attribute getters of core/rtw_ieee80211.c, and the two
 * parsers of that file that read a width and an action code, built from the
 * driver's source (getters_extract.h): known answers at the edges of the
 * buffer they are given. Every buffer is exactly as long as the length the
 * getter is handed, so a byte read past it trips the address sanitizer. The
 * stream-map rule an operating mode notification is built on, of
 * core/rtw_vht.c and cut out by the same walk, is checked here too.
 */
#include "t.h"
#include "getters_shim.h"

unsigned long t_getter_warnings;

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "getters_extract.h"
#pragma GCC diagnostic pop
#include "rtw_pmf.h"

static const u8 wpa_body[] = { 0x00, 0x50, 0xf2, 0x01, 0x01, 0x00 };	/* OUI, type, version 1 */
static const u8 p2p_oui[] = { 0x50, 0x6f, 0x9a, 0x09 };
static const u8 wfd_oui[] = { 0x50, 0x6f, 0x9a, 0x0a };
static const u8 wps_oui[] = { 0x00, 0x50, 0xf2, 0x04 };

static u32 put_ie(u8 *buf, u32 pos, u8 id, const u8 *body, u8 len)
{
	buf[pos] = id;
	buf[pos + 1] = len;
	if (len)
		memcpy(buf + pos + 2, body, len);
	return pos + 2 + len;
}

static void test_get_ie(void)
{
	static const u8 src[] = { 0x00, 3, 'a', 'b', 'c', 0xdd, 2, 0x11, 0x22, 0x30 };
	u8 *b;
	sint len;
	u8 *p;

	/* the last element ends exactly at the limit */
	b = t_exact(src, 9);
	p = rtw_get_ie(b, 0xdd, &len, 9);
	CHECK(p == b + 5 && len == 2, "last element at the limit: %p len %d", (void *)p, len);
	t_exact_free(b, 9);

	/* the limit 1 short of it */
	b = t_exact(src, 8);
	len = 77;
	p = rtw_get_ie(b, 0xdd, &len, 8);
	CHECK(p == NULL && len == 0, "limit 1 short: %p len %d", (void *)p, len);
	t_exact_free(b, 8);

	/* an ID byte with its length byte past the end */
	b = t_exact(src, 10);
	p = rtw_get_ie(b, 0x30, &len, 10);
	CHECK(p == NULL && len == 0, "header past the end: %p", (void *)p);
	CHECK(rtw_get_ie(b, 0x00, &len, 0) == NULL && len == 0, "limit 0");
	CHECK(rtw_get_ie(b, 0x00, &len, -1) == NULL, "negative limit");
	CHECK(rtw_get_ie(b, 256, &len, 10) == NULL, "index past 255");
	t_exact_free(b, 10);
}

static void test_get_ie_ex(void)
{
	u8 src[64], out[16];
	static const u8 body[] = { 0x50, 0x6f, 0x9a, 0x09, 0xaa, 0xbb };
	uint ielen = 99;
	u32 n;
	u8 *b, *p;

	n = put_ie(src, 0, 0xdd, wps_oui, 4);	/* a vendor element of another OUI first */
	n = put_ie(src, n, 0xdd, body, sizeof(body));
	b = t_exact(src, n);
	p = rtw_get_ie_ex_n(b, n, 0xdd, p2p_oui, 4, out, sizeof(out), &ielen);
	CHECK(p == b + 6 && ielen == 8 && out[7] == 0xbb, "found and copied: %p %u", (void *)p, ielen);
	/* a destination one byte too small: not found, nothing copied */
	ielen = 99;
	p = rtw_get_ie_ex_n(b, n, 0xdd, p2p_oui, 4, out, 7, &ielen);
	CHECK(p == NULL && ielen == 0, "copy that does not fit: %p %u", (void *)p, ielen);
	/* the element's last byte cut off */
	p = rtw_get_ie_ex_n(b, n - 1, 0xdd, p2p_oui, 4, NULL, 0, &ielen);
	CHECK(p == NULL && ielen == 0, "element 1 byte past the limit: %p", (void *)p);
	t_exact_free(b, n);
}

static void test_wpa_sec_wapi(void)
{
	u8 src[96];
	u8 rsn[] = { 0x01, 0x00, 0xaa, 0xbb };
	u8 wapi[8] = { 0x01, 0x00, 0x01, 0x00, 0x00, 0x14, 0x72, 0x01 };
	u8 wpa_out[32], rsn_out[32], wapi_out[32];
	u16 rsn_len, wpa_len, wapi_len;
	int ilen;
	u32 n;
	u8 *b, *p;

	/* the WPA element, version 1, ends exactly at the limit */
	n = put_ie(src, 0, 0xdd, wps_oui, 4);
	n = put_ie(src, n, 0xdd, wpa_body, sizeof(wpa_body));
	b = t_exact(src, n);
	p = rtw_get_wpa_ie(b, &ilen, n);
	CHECK(p == b + 6 && ilen == 6, "WPA at the limit: %p %d", (void *)p, ilen);
	p = rtw_get_wpa_ie(b, &ilen, n - 1);
	CHECK(p == NULL && ilen == 0, "WPA 1 byte short: %p %d", (void *)p, ilen);
	t_exact_free(b, n);

	/* no room for the version */
	n = put_ie(src, 0, 0xdd, wpa_body, 5);
	b = t_exact(src, n);
	CHECK(rtw_get_wpa_ie(b, &ilen, n) == NULL, "WPA without its version");
	t_exact_free(b, n);

	/* behind the 12 fixed bytes of a beacon: RSN, WPA, WAPI */
	memset(src, 0x5a, 12);
	n = put_ie(src, 12, 0x30, rsn, sizeof(rsn));
	n = put_ie(src, n, 0xdd, wpa_body, sizeof(wpa_body));
	n = put_ie(src, n, 68, wapi, sizeof(wapi));
	b = t_exact(src, n);
	rsn_len = wpa_len = 0;
	CHECK(rtw_get_sec_ie_n(b, n, rsn_out, sizeof(rsn_out), &rsn_len, wpa_out, sizeof(wpa_out), &wpa_len) == 14
	      && rsn_len == 6 && wpa_len == 8 && rsn_out[5] == 0xbb && wpa_out[7] == 0x00,
	      "RSN and WPA: %u %u", rsn_len, wpa_len);
	/* the WPA copy does not fit: it is skipped, the RSN one is not */
	rsn_len = wpa_len = 0;
	rtw_get_sec_ie_n(b, n, rsn_out, sizeof(rsn_out), &rsn_len, wpa_out, 7, &wpa_len);
	CHECK(rsn_len == 6 && wpa_len == 0, "WPA copy too large: %u %u", rsn_len, wpa_len);
	/* nothing behind the fixed fields */
	rsn_len = wpa_len = 0;
	CHECK(rtw_get_sec_ie_n(b, 12, NULL, 0, &rsn_len, NULL, 0, &wpa_len) == 0, "fixed fields only");
	CHECK(rtw_get_sec_ie_n(b, 5, NULL, 0, &rsn_len, NULL, 0, &wpa_len) == 0, "shorter than the fixed fields");

	CHECK(rtw_get_wapi_ie_n(b, n, wapi_out, sizeof(wapi_out), &wapi_len) == 10 && wapi_len == 10
	      && wapi_out[9] == 0x01, "WAPI at the limit: %u", wapi_len);
	CHECK(rtw_get_wapi_ie_n(b, n - 1, NULL, 0, &wapi_len) == 0 && wapi_len == 0, "WAPI 1 byte short");
	CHECK(rtw_get_wapi_ie_n(b, 12, NULL, 0, &wapi_len) == 0, "WAPI: fixed fields only");
	t_exact_free(b, n);

	/* a WAPI element too short for the suite at offset 4 */
	memset(src, 0x5a, 12);
	n = put_ie(src, 12, 68, wapi, 7);
	b = t_exact(src, n);
	CHECK(rtw_get_wapi_ie_n(b, n, NULL, 0, &wapi_len) == 0, "WAPI suite cut off");
	t_exact_free(b, n);
}

/* a vendor element: OUI and type, then the attributes */
static u32 put_vendor(u8 *buf, u32 pos, const u8 *oui4, const u8 *attrs, u8 attrs_len)
{
	buf[pos] = 0xdd;
	buf[pos + 1] = 4 + attrs_len;
	memcpy(buf + pos + 2, oui4, 4);
	memcpy(buf + pos + 6, attrs, attrs_len);
	return pos + 6 + attrs_len;
}

static void test_vendor_attrs(void)
{
	/* P2P: ID, length 2 bytes little endian */
	static const u8 p2p_attrs[] = { 0x02, 0x01, 0x00, 0x0f, 0x11, 0x05, 0x00, 1, 2, 3, 4, 5 };
	/* WFD: ID, length 2 bytes big endian */
	static const u8 wfd_attrs[] = { 0x00, 0x00, 0x06, 0x00, 0x10, 0x1c, 0x44, 0x00, 0x32 };
	/* WPS: ID 2 bytes, length 2 bytes, both big endian */
	static const u8 wps_attrs[] = { 0x10, 0x4a, 0x00, 0x01, 0x10, 0x10, 0x44, 0x00, 0x01, 0x02 };
	u8 src[64], out[16];
	uint clen;
	u32 alen, n;
	u8 *b, *ie, *p;

	n = put_vendor(src, 0, wps_oui, wps_attrs, sizeof(wps_attrs));
	n = put_vendor(src, n, p2p_oui, p2p_attrs, sizeof(p2p_attrs));
	b = t_exact(src, n);
	ie = rtw_get_p2p_ie_n(b, n, NULL, 0, &clen);
	CHECK(ie == b + 16 && clen == 18, "P2P element last: %p %u", (void *)ie, clen);
	/* the attribute run ends in the last byte of the buffer */
	p = rtw_get_p2p_attr_content_n(ie, clen, 0x11, out, sizeof(out), &clen);
	CHECK(p == ie + 6 + 7 && clen == 5 && out[4] == 5, "attribute in the last byte: %p %u", (void *)p, clen);
	p = rtw_get_p2p_attr_n(ie, 18, 0x02, out, sizeof(out), &alen);
	CHECK(p == ie + 6 && alen == 4 && out[3] == 0x0f, "whole attribute: %u", alen);
	/* the element's length cut 1 short: its last attribute is not whole */
	p = rtw_get_p2p_attr_content_n(ie, 17, 0x11, NULL, 0, &clen);
	CHECK(p == NULL && clen == 0, "attribute 1 byte past the limit: %p", (void *)p);
	/* a copy that does not fit */
	p = rtw_get_p2p_attr_content_n(ie, 18, 0x11, out, 4, &clen);
	CHECK(p == NULL && clen == 0, "content copy too large: %p", (void *)p);
	/* the P2P element 1 byte past the limit */
	CHECK(rtw_get_p2p_ie_n(b, n - 1, NULL, 0, &clen) == NULL && clen == 0, "P2P element cut");
	/* a WPS attribute content */
	ie = rtw_get_wps_ie_n(b, n, NULL, 0, &clen);
	p = rtw_get_wps_attr_content_n(ie, clen, 0x1044, out, sizeof(out), &clen);
	CHECK(ie == b && p == b + 6 + 5 + 4 && clen == 1 && out[0] == 0x02, "WPS attribute content: %u", clen);
	/* a negative length is a caller's mistake: nothing found, and a warning */
	alen = t_getter_warnings;
	CHECK(rtw_get_p2p_ie_n(b, -1, NULL, 0, &clen) == NULL && clen == 0, "negative length");
	CHECK(t_getter_warnings == alen + 1, "negative length warns");
	t_exact_free(b, n);

	/* a length above INT_MAX is a caller's mistake too: refused, as the siblings refuse theirs */
	{
		u8 run[MAX_IE_SZ];

		n = put_vendor(run, 0, wps_oui, wps_attrs, sizeof(wps_attrs));
		memset(run + n, 0, MAX_IE_SZ - n);	/* zero-length elements to the end of the run */
		b = t_exact(run, MAX_IE_SZ);
		alen = t_getter_warnings;
		CHECK(rtw_get_wps_ie_n(b, (u32)INT_MAX + 1, NULL, 0, &clen) == NULL && clen == 0,
		      "length above INT_MAX");
		/* the length is data a caller computed: its refusal warns nothing */
		CHECK(t_getter_warnings == alen, "length above INT_MAX does not warn");
		/* the NULL pointer is a caller's mistake: it still warns */
		alen = t_getter_warnings;
		CHECK(rtw_get_wps_ie_n(NULL, 16, NULL, 0, &clen) == NULL && clen == 0,
		      "WPS null pointer");
		CHECK(t_getter_warnings == alen + 1, "WPS null pointer warns");
		/* the largest legal length still walks the whole run: the element at its start is found */
		CHECK(rtw_get_wps_ie_n(b, INT_MAX, NULL, 0, &clen) == b && clen == 16,
		      "largest legal length");
		t_exact_free(b, MAX_IE_SZ);
	}

	/* the length handed in is larger than the element: the attributes behind it are not its own */
	n = put_vendor(src, 0, p2p_oui, p2p_attrs, 4);
	memcpy(src + n, p2p_attrs + 4, 8);
	b = t_exact(src, n + 8);
	CHECK(rtw_get_p2p_attr_content_n(b, n + 8, 0x11, NULL, 0, &clen) == NULL, "attribute behind the element");
	CHECK(rtw_get_p2p_attr_content_n(b, n + 8, 0x02, NULL, 0, &clen) == b + 9 && clen == 1, "attribute inside");
	t_exact_free(b, n + 8);

	/* a vendor element whose length byte is below the OUI */
	src[0] = 0xdd;
	src[1] = 3;
	memcpy(src + 2, p2p_oui, 4);
	b = t_exact(src, 6);
	CHECK(rtw_get_p2p_attr_content_n(b, 6, 0x02, NULL, 0, &clen) == NULL, "OUI past the element");
	t_exact_free(b, 6);

	/* WFD: device information 6 bytes, the last attribute */
	n = put_vendor(src, 0, wfd_oui, wfd_attrs, sizeof(wfd_attrs));
	b = t_exact(src, n);
	ie = rtw_get_wfd_ie_n(b, n, NULL, 0, &clen);
	p = rtw_get_wfd_attr_content_n(ie, clen, 0x00, out, sizeof(out), &clen);
	CHECK(p == b + 9 && clen == 6 && out[5] == 0x32, "WFD device information: %u", clen);
	p = rtw_get_wfd_attr_n(ie, n - 1, 0x00, NULL, 0, &alen);
	CHECK(p == NULL && alen == 0, "WFD attribute 1 byte past the limit");
	t_exact_free(b, n);

	/* nothing is looked for behind MAX_IE_SZ */
	{
		u8 big[MAX_IE_SZ + 16];
		u32 i;

		for (i = 0; i + 257 <= MAX_IE_SZ; i += 257) {
			big[i] = 0x07;
			big[i + 1] = 255;
			memset(big + i + 2, 0, 255);
		}
		memset(big + i, 0, sizeof(big) - i);
		big[i] = 0x07;
		big[i + 1] = (u8)(MAX_IE_SZ - i - 2);
		n = put_vendor(big, MAX_IE_SZ, p2p_oui, p2p_attrs, 4);
		b = t_exact(big, n);
		CHECK(rtw_get_p2p_ie_n(b, n, NULL, 0, &clen) == NULL, "element behind MAX_IE_SZ");
		t_exact_free(b, n);
	}
}

/*
 * The WPS element of a P2P group owner's probe response: the push button bit
 * of its Config Methods (WPS_CM_PUSH_BUTTON, include/wifi.h) is cleared in the
 * driver's copy, only when the attribute holds its two bytes; the caller's
 * element is never written. The attribute has 0 to 3 bytes, is the element's
 * last or not, and the copy of a 2-byte one is what the base stored.
 */
#define T_WPS_CM_PBC	0x0080

static void test_wps_cm_clear(void)
{
	static const u8 version[] = { 0x10, 0x4a, 0x00, 0x01, 0x10 };
	static const u8 state[] = { 0x10, 0x44, 0x00, 0x01, 0x02 };
	static const u8 cms[][3] = { { 0x00, 0x80, 0x5a }, { 0x01, 0x88, 0x5a }, { 0xff, 0xff, 0xff },
				     { 0x00, 0x00, 0x00 }, { 0x43, 0x08, 0x80 } };
	const u32 off = 2 + 4 + sizeof(version) + 4;
	u8 attrs[32], src[64], saved[64], base[64], dst[2 + 255];
	u32 len, last, c, a, n, ielen, cmlen, i, o;
	uint clen;
	u8 *b, *ie, *cm;
	int r, untouched;

	for (len = 0; len <= 3; len++) {
		for (last = 0; last <= 1; last++) {
			for (c = 0; c < sizeof(cms) / sizeof(cms[0]); c++) {
				memcpy(attrs, version, sizeof(version));
				a = sizeof(version);
				attrs[a++] = 0x10;
				attrs[a++] = 0x08;
				attrs[a++] = 0x00;
				attrs[a++] = (u8)len;
				memcpy(attrs + a, cms[c], len);
				a += len;
				if (!last) {
					memcpy(attrs + a, state, sizeof(state));
					a += sizeof(state);
				}
				n = put_vendor(src, 0, wps_oui, attrs, (u8)a);
				b = t_exact(src, n);
				memcpy(saved, b, n);

				ie = rtw_get_wps_ie_n(b, n, NULL, 0, &clen);
				ielen = clen;
				CHECK(ie == b && ielen == n, "WPS element: %p %u", (void *)ie, ielen);
				cm = rtw_get_wps_attr_content_n(ie, ielen, 0x1008, NULL, 0, &clen);
				cmlen = clen;
				CHECK(cm == b + off && cmlen == len, "config methods of %u bytes: %p %u", len, (void *)cm, cmlen);

				memset(dst, 0xa5, sizeof(dst));
				r = rtw_wps_ie_copy_clear_cm(dst, sizeof(dst), ie, ielen, cm, cmlen, T_WPS_CM_PBC);
				CHECK(memcmp(b, saved, n) == 0, "config methods of %u bytes, last %u: the caller's element written",
				      len, last);
				if (len == 2) {
					/* the base: a 2-byte read-modify-write of ~cpu_to_be16(WPS_CM_PUSH_BUTTON), on a copy */
					static const u8 mb[2] = { 0x00, 0x80 };
					u16 m, v;

					memcpy(base, saved, n);
					memcpy(&m, mb, 2);
					memcpy(&v, base + off, 2);
					v &= ~m;
					memcpy(base + off, &v, 2);
					CHECK(r == 1 && memcmp(dst, base, n) == 0, "config methods %02x %02x: the copy is not what the base stored",
					      cms[c][0], cms[c][1]);
					CHECK(dst[off] == cms[c][0] && dst[off + 1] == (cms[c][1] & 0x7f),
					      "config methods %02x %02x: %02x %02x", cms[c][0], cms[c][1], dst[off], dst[off + 1]);
					CHECK(dst[n] == 0xa5, "copy past the element");
				} else {
					untouched = 1;
					for (i = 0; i < sizeof(dst); i++)
						if (dst[i] != 0xa5)
							untouched = 0;
					CHECK(r == 0 && untouched, "config methods of %u bytes, last %u: edited (%d)", len, last, r);
				}

				/* one byte less room than the element: nothing edited */
				if (len == 2) {
					memset(dst, 0xa5, sizeof(dst));
					r = rtw_wps_ie_copy_clear_cm(dst, ielen - 1, ie, ielen, cm, cmlen, T_WPS_CM_PBC);
					CHECK(r == 0 && dst[0] == 0xa5, "copy into too little room");
					r = rtw_wps_ie_copy_clear_cm(dst, ielen, ie, ielen, cm, cmlen, T_WPS_CM_PBC);
					CHECK(r == 1, "copy into exactly the room");
				}
				t_exact_free(b, n);
			}
		}
	}

	/* every place of the content in an element of 20 bytes, lengths 0 to 4, against the rule */
	memset(src, 0xb3, sizeof(src));
	b = t_exact(src, 20);
	for (o = 0; o <= 20; o++) {
		for (cmlen = 0; cmlen <= 4; cmlen++) {
			int want = cmlen == 2 && o + 2 <= 20;

			memset(dst, 0xa5, sizeof(dst));
			r = rtw_wps_ie_copy_clear_cm(dst, sizeof(dst), b, 20, b + o, cmlen, T_WPS_CM_PBC);
			CHECK(r == want, "content at %u, %u bytes: %d", o, cmlen, r);
			if (want)
				CHECK(dst[o] == 0xb3 && dst[o + 1] == 0x33 && dst[20] == 0xa5
				      && memcmp(dst, b, o) == 0 && memcmp(dst + o + 2, b + o + 2, 20 - o - 2) == 0,
				      "content at %u", o);
			else
				CHECK(dst[0] == 0xa5, "content at %u, %u bytes: written", o, cmlen);
		}
	}
	/* no attribute; an element shorter than the content */
	CHECK(rtw_wps_ie_copy_clear_cm(dst, sizeof(dst), b, 20, NULL, 2, T_WPS_CM_PBC) == 0, "no attribute");
	CHECK(rtw_wps_ie_copy_clear_cm(dst, sizeof(dst), b, 1, b, 2, T_WPS_CM_PBC) == 0, "element of 1 byte");
	CHECK(rtw_wps_ie_copy_clear_cm(dst, sizeof(dst), b, 0, b, 2, T_WPS_CM_PBC) == 0, "element of 0 bytes");
	/* both bytes of the mask */
	memset(dst, 0xa5, sizeof(dst));
	src[0] = 0xff;
	src[1] = 0xff;
	t_exact_free(b, 20);
	b = t_exact(src, 2);
	CHECK(rtw_wps_ie_copy_clear_cm(dst, sizeof(dst), b, 2, b, 2, 0x0180) == 1 && dst[0] == 0xfe && dst[1] == 0x7f,
	      "mask 0x0180: %02x %02x", dst[0], dst[1]);
	t_exact_free(b, 2);
}

static void test_p2p_merge(void)
{
	/* two P2P elements of 4 + 200 bytes: 400 bytes of attributes, more than one length byte holds */
	u8 src[2 * 206 + 8], merged[512];
	u8 run[200];
	u32 n, len, i;
	uint clen;
	u8 *b, *p;

	/* the first run: one attribute of 197 bytes; the second: 190 bytes of attribute 0x20, then 0x21 of 7 */
	run[0] = 0x10;
	run[1] = 197;
	run[2] = 0;
	for (i = 3; i < 200; i++)
		run[i] = (u8)i;
	n = put_vendor(src, 0, p2p_oui, run, 200);
	run[0] = 0x20;
	run[1] = 187;
	run[2] = 0;
	run[190] = 0x21;
	run[191] = 7;
	run[192] = 0;
	for (i = 193; i < 200; i++)
		run[i] = 0xe0 + (u8)(i - 193);
	n = put_vendor(src, n, p2p_oui, run, 200);
	n = put_ie(src, n, 0x30, run, 6);	/* not P2P */
	b = t_exact(src, n);

	len = rtw_get_p2p_merged_ies_len(b, n);
	CHECK(len == 404, "merged length: %u", len);
	CHECK(rtw_p2p_merge_ies(b, n, merged) == 404, "merged copy");
	CHECK(merged[0] == 0xdd && memcmp(merged + 2, p2p_oui, 4) == 0, "merged header");
	/* the attribute of the second element ends in the last byte of the run */
	p = rtw_get_p2p_attr_content_from_attrs_n(merged + 6, len - 4, 0x21, NULL, 0, &clen);
	CHECK(p == merged + 6 + 200 + 193 && clen == 7 && p[6] == 0xe6, "attribute at the end of the run: %u", clen);
	p = rtw_get_p2p_attr_content_from_attrs_n(merged + 6, len - 5, 0x21, NULL, 0, &clen);
	CHECK(p == NULL && clen == 0, "run 1 byte short");
	/* a P2P element whose length byte is past the end does not count */
	CHECK(rtw_get_p2p_merged_ies_len(b, 205) == 4, "second element cut: %u", rtw_get_p2p_merged_ies_len(b, 205));
	CHECK(rtw_get_p2p_merged_ies_len(b, 206) == 204, "first element at the limit");
	t_exact_free(b, n);
}

/* channel, width and offset of the elements in src, from a buffer of exactly n bytes */
/*
 * The P2P device address of an element, read where it lies: the Device ID
 * attribute (0x03) first, else the head of the Device Info attribute (0x0d),
 * however long the device name and the secondary device types make that one.
 */
static void test_p2p_dev_addr(void)
{
	static const u8 a1[6] = { 0x02, 0x11, 0x22, 0x33, 0x44, 0x55 };
	static const u8 a2[6] = { 0x02, 0xaa, 0xbb, 0xcc, 0xdd, 0xee };
	u8 attrs[251], src[6 + 251], small[50];
	uint clen;
	u32 n;
	u8 *b, *p;

	/* a Device Info of 60 bytes: a device name of 30 and one secondary device type */
	attrs[0] = 0x0d;
	attrs[1] = 60;
	attrs[2] = 0;
	memset(attrs + 3, 0x5a, 248);
	memcpy(attrs + 3, a2, 6);
	n = put_vendor(src, 0, p2p_oui, attrs, 3 + 60);
	b = t_exact(src, n);
	p = rtw_get_p2p_dev_addr(b, n);
	CHECK(p == b + 9 && memcmp(p, a2, 6) == 0, "address at the head of a 60-byte Device Info: %p", (void *)p);
	/* the copy into 50 bytes that used to stand in front of the address reports nothing */
	p = rtw_get_p2p_attr_content_n(b, n, 0x0d, small, sizeof(small), &clen);
	CHECK(p == NULL && clen == 0, "60 bytes into 50: %p %u", (void *)p, clen);
	/* the element cut 1 short: its attribute is not whole */
	CHECK(rtw_get_p2p_dev_addr(b, n - 1) == NULL, "Device Info cut");
	t_exact_free(b, n);

	/* the largest Device Info one element holds: 248 bytes behind the OUI and the attribute's header */
	attrs[1] = 248;
	n = put_vendor(src, 0, p2p_oui, attrs, 3 + 248);
	b = t_exact(src, n);
	p = rtw_get_p2p_dev_addr(b, n);
	CHECK(n == 257 && p == b + 9 && memcmp(p, a2, 6) == 0, "address of the largest Device Info: %p", (void *)p);
	t_exact_free(b, n);

	/* a Device ID ahead of a Device Info: the Device ID's address */
	attrs[0] = 0x03;
	attrs[1] = 6;
	attrs[2] = 0;
	memcpy(attrs + 3, a1, 6);
	attrs[9] = 0x0d;
	attrs[10] = 17;
	attrs[11] = 0;
	memcpy(attrs + 12, a2, 6);
	n = put_vendor(src, 0, p2p_oui, attrs, 12 + 17);
	b = t_exact(src, n);
	p = rtw_get_p2p_dev_addr(b, n);
	CHECK(p == b + 9 && memcmp(p, a1, 6) == 0, "Device ID first: %p", (void *)p);
	t_exact_free(b, n);

	/* a Device ID too short for an address: the Device Info's */
	attrs[1] = 5;
	attrs[8] = 0x0d;
	attrs[9] = 6;
	attrs[10] = 0;
	memcpy(attrs + 11, a2, 6);
	n = put_vendor(src, 0, p2p_oui, attrs, 11 + 6);
	b = t_exact(src, n);
	p = rtw_get_p2p_dev_addr(b, n);
	CHECK(p == b + 6 + 11 && memcmp(p, a2, 6) == 0, "short Device ID, Device Info behind it: %p", (void *)p);
	t_exact_free(b, n);

	/* neither holds an address */
	attrs[9] = 5;
	n = put_vendor(src, 0, p2p_oui, attrs, 11 + 5);
	b = t_exact(src, n);
	CHECK(rtw_get_p2p_dev_addr(b, n) == NULL, "5 bytes of Device ID and of Device Info");
	t_exact_free(b, n);

	/* an element without either attribute, and no element */
	attrs[0] = 0x02;
	attrs[1] = 2;
	n = put_vendor(src, 0, p2p_oui, attrs, 5);
	b = t_exact(src, n);
	CHECK(rtw_get_p2p_dev_addr(b, n) == NULL, "capability only");
	t_exact_free(b, n);
	CHECK(rtw_get_p2p_dev_addr(NULL, 0) == NULL, "no element");
}

static void chbw(const u8 *src, u32 n, u8 ht, u8 vht, u8 *ch, u8 *bw, u8 *offset)
{
	u8 *b = t_exact(src, n);

	*ch = *bw = *offset = 0xee;
	rtw_ies_get_chbw(b, (int)n, ch, bw, offset, ht, vht);
	t_exact_free(b, n);
}

static void test_chbw(void)
{
	static const u8 ds6[] = { 6 };
	u8 src[128], cap[26] = { 0 }, op[22] = { 0 }, vop[5] = { 0 };
	u8 ch, bw, offset;
	u32 n, n_cap;

	/* a DSSS parameter set alone */
	n = put_ie(src, 0, _DSSET_IE_, ds6, 1);
	chbw(src, n, 1, 1, &ch, &bw, &offset);
	CHECK(ch == 6 && bw == CHANNEL_WIDTH_20 && offset == HAL_PRIME_CHNL_OFFSET_DONT_CARE,
	      "DSSS only: %u %u %u", ch, bw, offset);
	chbw(src, 0, 1, 1, &ch, &bw, &offset);
	CHECK(ch == 0 && bw == CHANNEL_WIDTH_20 && offset == HAL_PRIME_CHNL_OFFSET_DONT_CARE,
	      "no elements: %u %u %u", ch, bw, offset);

	/* 40 MHz: the capability allows it, the operation element says it and where */
	cap[0] = 0x02;			/* supported channel width set */
	op[0] = 6;
	op[1] = 0x04 | SCA;		/* any width, secondary channel above */
	n_cap = put_ie(src, n, EID_HTCapability, cap, sizeof(cap));
	n = put_ie(src, n_cap, EID_HTInfo, op, sizeof(op));
	chbw(src, n, 1, 0, &ch, &bw, &offset);
	CHECK(ch == 6 && bw == CHANNEL_WIDTH_40 && offset == HAL_PRIME_CHNL_OFFSET_LOWER,
	      "40 MHz above: %u %u %u", ch, bw, offset);
	chbw(src, n, 0, 0, &ch, &bw, &offset);
	CHECK(ch == 6 && bw == CHANNEL_WIDTH_20 && offset == HAL_PRIME_CHNL_OFFSET_DONT_CARE,
	      "HT not asked for: %u %u %u", ch, bw, offset);
	op[1] = 0x04 | SCB;
	put_ie(src, n_cap, EID_HTInfo, op, sizeof(op));
	chbw(src, n, 1, 0, &ch, &bw, &offset);
	CHECK(bw == CHANNEL_WIDTH_40 && offset == HAL_PRIME_CHNL_OFFSET_UPPER, "40 MHz below: %u %u", bw, offset);
	op[1] = SCA;			/* 20 MHz only, whatever the capability */
	put_ie(src, n_cap, EID_HTInfo, op, sizeof(op));
	chbw(src, n, 1, 0, &ch, &bw, &offset);
	CHECK(bw == CHANNEL_WIDTH_20 && offset == HAL_PRIME_CHNL_OFFSET_DONT_CARE, "20 MHz only: %u %u", bw, offset);

	/* 80 MHz from the VHT operation element, when asked for */
	op[1] = 0x04 | SCA;
	put_ie(src, n_cap, EID_HTInfo, op, sizeof(op));
	vop[0] = 1;
	n = put_ie(src, n, EID_VHTOperation, vop, sizeof(vop));
	chbw(src, n, 1, 1, &ch, &bw, &offset);
	CHECK(bw == CHANNEL_WIDTH_80 && offset == HAL_PRIME_CHNL_OFFSET_LOWER, "80 MHz: %u %u", bw, offset);
	chbw(src, n, 1, 0, &ch, &bw, &offset);
	CHECK(bw == CHANNEL_WIDTH_40, "VHT not asked for: %u", bw);

	/* the primary channel of the operation element where there is no DSSS parameter set */
	op[0] = 11;
	n = put_ie(src, 0, EID_HTInfo, op, sizeof(op));
	chbw(src, n, 1, 0, &ch, &bw, &offset);
	CHECK(ch == 11 && bw == CHANNEL_WIDTH_20, "primary channel: %u %u", ch, bw);

	/*
	 * An operation element that ends the buffer with 2 bytes is read, with
	 * 1 byte or none it is not: its second byte, and for an empty one the
	 * first, would be the byte behind the buffer. One that is not read names
	 * no secondary-channel side, so the capability's 40 MHz stays 20 MHz.
	 */
	op[0] = 6;
	n_cap = put_ie(src, 0, _DSSET_IE_, ds6, 1);
	n_cap = put_ie(src, n_cap, EID_HTCapability, cap, sizeof(cap));
	n = put_ie(src, n_cap, EID_HTInfo, op, 2);
	chbw(src, n, 1, 1, &ch, &bw, &offset);
	CHECK(ch == 6 && bw == CHANNEL_WIDTH_40 && offset == HAL_PRIME_CHNL_OFFSET_LOWER,
	      "operation element of 2 bytes: %u %u %u", ch, bw, offset);
	n = put_ie(src, n_cap, EID_HTInfo, op, 1);
	chbw(src, n, 1, 1, &ch, &bw, &offset);
	CHECK(ch == 6 && bw == CHANNEL_WIDTH_20 && offset == HAL_PRIME_CHNL_OFFSET_DONT_CARE,
	      "operation element of 1 byte: %u %u %u", ch, bw, offset);
	n = put_ie(src, n_cap, EID_HTInfo, op, 0);
	chbw(src, n, 1, 1, &ch, &bw, &offset);
	CHECK(ch == 6 && bw == CHANNEL_WIDTH_20 && offset == HAL_PRIME_CHNL_OFFSET_DONT_CARE,
	      "empty operation element: %u %u %u", ch, bw, offset);
	/* and it gives no primary channel either */
	n = put_ie(src, 0, EID_HTInfo, op, 1);
	chbw(src, n, 1, 1, &ch, &bw, &offset);
	CHECK(ch == 0 && bw == CHANNEL_WIDTH_20, "1 byte, no DSSS parameter set: %u %u", ch, bw);
	n = put_ie(src, 0, EID_HTInfo, op, 0);
	chbw(src, n, 1, 1, &ch, &bw, &offset);
	CHECK(ch == 0 && bw == CHANNEL_WIDTH_20, "empty, no DSSS parameter set: %u %u", ch, bw);
}

/* the answer of rtw_action_frame_parse() for the first n bytes of src, from a buffer of exactly n bytes.
 * The pointer is volatile so that the compiler's analysis of the call cannot follow it back into
 * t_exact's empty frame, a pointer past the end of a one-byte block that no writer ever touched:
 * a parser that reads an empty frame must still trip the sanitizer, and the same call is made. */
static int action_parse(const u8 *src, u32 n, u8 *category, u8 *action)
{
	u8 * volatile b = t_exact(src, n);
	int r;

	*category = *action = 0xee;
	r = rtw_action_frame_parse(b, n, category, action);
	t_exact_free(b, n);
	return r;
}

static void test_action_parse(void)
{
	u8 src[32] = { 0xd0, 0x00 };	/* action */
	u8 c, a;
	u32 n;

	src[24] = 4;	/* public */
	src[25] = 9;	/* vendor specific */

	/* no frame, a cut header, a header alone: nothing behind it is read */
	for (n = 0; n <= 24; n++)
		CHECK(action_parse(src, n, &c, &a) == _FALSE && c == 0xee && a == 0xee, "%u bytes", n);
	/* the category alone is not enough where the category has an action code */
	CHECK(action_parse(src, 25, &c, &a) == _FALSE && c == 0xee && a == 0xee, "category without an action code");
	CHECK(action_parse(src, 26, &c, &a) == _TRUE && c == 4 && a == 9, "category and action code: %u %u", c, a);
	CHECK(action_parse(src, 32, &c, &a) == _TRUE && c == 4 && a == 9, "longer body: %u %u", c, a);
	CHECK(rtw_action_frame_parse(src, 26, NULL, NULL) == _TRUE, "nobody asks for the fields");

	/* the Wi-Fi Direct category has none: the answer says so */
	src[24] = RTW_WLAN_CATEGORY_P2P;
	CHECK(action_parse(src, 24, &c, &a) == _FALSE, "Wi-Fi Direct, no body");
	CHECK(action_parse(src, 25, &c, &a) == _TRUE && c == RTW_WLAN_CATEGORY_P2P && a == ACT_PUBLIC_MAX,
	      "Wi-Fi Direct, one byte: %u %u", c, a);
	CHECK(action_parse(src, 26, &c, &a) == _TRUE && c == RTW_WLAN_CATEGORY_P2P && a == ACT_PUBLIC_MAX,
	      "Wi-Fi Direct, two bytes: %u %u", c, a);

	/* other frames are no action frames, whatever their length */
	src[24] = 4;
	src[0] = 0x80;	/* beacon */
	CHECK(action_parse(src, 32, &c, &a) == _FALSE && c == 0xee, "beacon");
	src[0] = 0xd8;	/* a data frame with the subtype bits of an action frame */
	CHECK(action_parse(src, 32, &c, &a) == _FALSE && c == 0xee, "data frame");
	src[0] = 0xe0;	/* action no ack */
	CHECK(action_parse(src, 32, &c, &a) == _FALSE && c == 0xee, "action no ack");
}

/*
 * rtw_parse_wpa_ie(): the element is handed over with its total length, and
 * that is all there is of it.
 */
static void test_parse_wpa(void)
{
	static const u8 full[] = {
		0xdd, 22, 0x00, 0x50, 0xf2, 0x01, 0x01, 0x00,	/* header, OUI, type, version */
		0x00, 0x50, 0xf2, 0x02,				/* group: TKIP */
		0x01, 0x00, 0x00, 0x50, 0xf2, 0x04,		/* 1 pairwise: CCMP */
		0x01, 0x00, 0x00, 0x50, 0xf2, 0x01,		/* 1 AKM: 802.1X */
	};
	/* what a cut after n bytes must give: 1 parsed, 0 refused */
	static const u8 cut_ok[sizeof(full) + 1] = {
		[8] = 1,	/* version, nothing behind it */
		[12] = 1,	/* the group suite */
		[18] = 1,	/* the pairwise list */
		[19] = 1, [20] = 1, [21] = 1, [22] = 1, [23] = 1,	/* an AKM part too short to read: left alone */
		[24] = 1,
	};
	u8 tmp[sizeof(full)];
	int group, pairwise, n;
	u32 akm;
	u8 *b;

	for (n = 1; n <= (int)sizeof(full); n++) {
		memcpy(tmp, full, sizeof(full));
		tmp[1] = (u8)(n - 2);
		b = t_exact(tmp, n);
		group = -1;
		pairwise = 0;
		akm = 0;
		CHECK(rtw_parse_wpa_ie(b, n, &group, &pairwise, &akm) == (cut_ok[n] ? _SUCCESS : _FAIL),
		      "WPA element cut after %d bytes", n);
		if (n == 8)
			CHECK(group == -1 && pairwise == 0 && akm == 0, "version only: %d %d %u", group, pairwise, akm);
		if (n >= 12 && cut_ok[n])
			CHECK(group == WPA_CIPHER_TKIP, "group suite at %d: %d", n, group);
		if (n >= 18 && cut_ok[n])
			CHECK(pairwise == WPA_CIPHER_CCMP, "pairwise suite at %d: %d", n, pairwise);
		CHECK(akm == (n == 24 ? WLAN_AKM_TYPE_8021X : 0), "AKM at %d: %u", n, akm);
		t_exact_free(b, n);
	}

	b = t_exact(full, sizeof(full));
	CHECK(rtw_parse_wpa_ie(b, 0, &group, &pairwise, NULL) == _FAIL, "length 0");
	CHECK(rtw_parse_wpa_ie(b, -1, &group, &pairwise, NULL) == _FAIL, "negative length");
	CHECK(rtw_parse_wpa_ie(b, sizeof(full) - 1, &group, &pairwise, NULL) == _FAIL,
	      "length byte that disagrees with the length");
	t_exact_free(b, sizeof(full));

	/* a pairwise count of 0, and one that claims a suite more than there is */
	memcpy(tmp, full, sizeof(full));
	tmp[12] = 0;
	b = t_exact(tmp, sizeof(full));
	CHECK(rtw_parse_wpa_ie(b, sizeof(full), &group, &pairwise, NULL) == _FAIL, "pairwise count 0");
	t_exact_free(b, sizeof(full));
	tmp[12] = 2;
	tmp[1] = 16;
	b = t_exact(tmp, 18);
	pairwise = 0;
	CHECK(rtw_parse_wpa_ie(b, 18, &group, &pairwise, NULL) == _FAIL && pairwise == 0,
	      "pairwise count 2 with one suite: %d", pairwise);
	t_exact_free(b, 18);
	tmp[12] = 0xff;
	tmp[13] = 0xff;
	b = t_exact(tmp, 18);
	CHECK(rtw_parse_wpa_ie(b, 18, &group, &pairwise, NULL) == _FAIL, "pairwise count 65535");
	t_exact_free(b, 18);
}

/* rtw_rsne_info_parse() and rtw_parse_wpa2_ie(), the same way */
static void test_parse_rsn(void)
{
	static const u8 full[] = {
		0x30, 42, 0x01, 0x00,				/* header, version */
		0x00, 0x0f, 0xac, 0x04,				/* group: CCMP */
		0x01, 0x00, 0x00, 0x0f, 0xac, 0x04,		/* 1 pairwise: CCMP */
		0x01, 0x00, 0x00, 0x0f, 0xac, 0x02,		/* 1 AKM: PSK */
		0xc0, 0x00,					/* capabilities: MFP capable and required */
		0x01, 0x00,					/* 1 PMKID */
		1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16,
		0x00, 0x0f, 0xac, 0x06,				/* group management suite */
	};
	/*
	 * A cut is taken where a field ends. Behind a count of suites the list
	 * is there in full (10 and 16 are refused). Behind the AKM list, a field
	 * the element holds only part of is ignored, as hostapd and
	 * wpa_supplicant ignore it (21, 23, 41-43): it ends the element. A
	 * count of PMKIDs is not a count of suites: behind it the list is there
	 * in full (24 is refused, the count here is 1).
	 */
	static const u8 cut_ok[sizeof(full) + 1] = {
		[4] = 1, [8] = 1, [14] = 1, [20] = 1, [21] = 1, [22] = 1, [23] = 1,
		[40] = 1, [41] = 1, [42] = 1, [43] = 1, [44] = 1,
	};
	u8 tmp[sizeof(full)];
	struct rsne_info info;
	int group, pairwise, n;
	u32 akm;
	u8 mfp;
	u8 *b;

	for (n = 1; n <= (int)sizeof(full); n++) {
		memcpy(tmp, full, sizeof(full));
		tmp[1] = (u8)(n - 2);
		b = t_exact(tmp, n);
		CHECK(rtw_rsne_info_parse(b, n, &info) == (cut_ok[n] ? _SUCCESS : _FAIL) && info.err == !cut_ok[n],
		      "RSN element cut after %d bytes", n);
		if (cut_ok[n]) {
			CHECK((info.gcs != NULL) == (n >= 8) && info.pcs_cnt == (n >= 14) && info.akm_cnt == (n >= 20)
			      && (info.cap != NULL) == (n >= 22) && info.pmkid_cnt == (n >= 40)
			      && (info.gmcs != NULL) == (n >= 44), "fields of an RSN element of %d bytes", n);
			CHECK(!info.gcs || info.gcs == b + 4, "group suite position at %d", n);
			CHECK(!info.pcs_cnt || info.pcs_list == b + 10, "pairwise list position at %d", n);
			CHECK(!info.akm_cnt || info.akm_list == b + 16, "AKM list position at %d", n);
			CHECK(!info.cap || info.cap == b + 20, "capabilities position at %d", n);
			CHECK(!info.pmkid_cnt || info.pmkid_list == b + 24, "PMKID list position at %d", n);
			CHECK(!info.gmcs || info.gmcs == b + 40, "group management suite position at %d", n);
		}
		group = pairwise = -1;
		akm = 77;
		mfp = 77;
		CHECK(rtw_parse_wpa2_ie(b, n, &group, &pairwise, &akm, &mfp) == (cut_ok[n] ? _SUCCESS : _FAIL),
		      "RSN element cut after %d bytes, through rtw_parse_wpa2_ie()", n);
		if (cut_ok[n])
			CHECK(group == (n >= 8 ? WPA_CIPHER_CCMP : 0) && pairwise == (n >= 14 ? WPA_CIPHER_CCMP : 0)
			      && akm == (n >= 20 ? WLAN_AKM_TYPE_PSK : 0) && mfp == (n >= 22 ? 3 : MFP_NO),
			      "answers at %d: %d %d %u %u", n, group, pairwise, akm, mfp);
		else
			CHECK(group == -1 && pairwise == -1 && akm == 77 && mfp == 77, "answers of a refused element at %d", n);
		t_exact_free(b, n);
	}

	/* lengths no element has: nothing of the buffer is read */
	b = t_exact(full, 1);
	CHECK(rtw_rsne_info_parse(b, 0, &info) == _FAIL, "length 0");
	CHECK(rtw_rsne_info_parse(b, 3, &info) == _FAIL, "length 3");
	CHECK(rtw_rsne_info_parse(b, (uint)-1, &info) == _FAIL, "length -1 as unsigned");
	CHECK(rtw_rsne_info_parse(b, 258, &info) == _FAIL, "longer than an element can be");
	CHECK(rtw_parse_wpa2_ie(b, -1, NULL, NULL, NULL, NULL) == _FAIL, "negative length");
	t_exact_free(b, 1);

	b = t_exact(full, sizeof(full));
	CHECK(rtw_rsne_info_parse(b, sizeof(full) - 1, &info) == _FAIL, "length byte that disagrees with the length");
	/* a length at which a cut element is taken, with the length byte of the whole one */
	CHECK(rtw_rsne_info_parse(b, 8, &info) == _FAIL, "length byte of 42 in 8 bytes");
	t_exact_free(b, sizeof(full));

	/* counts that claim more than the element holds */
	memcpy(tmp, full, sizeof(full));
	tmp[8] = 2;
	tmp[1] = 12;
	b = t_exact(tmp, 14);
	CHECK(rtw_rsne_info_parse(b, 14, &info) == _FAIL, "pairwise count 2 with one suite");
	t_exact_free(b, 14);
	tmp[8] = 0xff;
	tmp[9] = 0xff;
	b = t_exact(tmp, 14);
	CHECK(rtw_rsne_info_parse(b, 14, &info) == _FAIL, "pairwise count 65535");
	t_exact_free(b, 14);
	memcpy(tmp, full, sizeof(full));
	tmp[14] = 2;
	tmp[1] = 18;
	b = t_exact(tmp, 20);
	CHECK(rtw_rsne_info_parse(b, 20, &info) == _FAIL, "AKM count 2 with one suite");
	t_exact_free(b, 20);
	memcpy(tmp, full, sizeof(full));
	tmp[22] = 0xff;
	tmp[23] = 0xff;
	tmp[1] = 38;
	b = t_exact(tmp, 40);
	CHECK(rtw_rsne_info_parse(b, 40, &info) == _FAIL, "PMKID count 65535 with one PMKID");
	t_exact_free(b, 40);

	/*
	 * An element that ends behind its PMKID count: a count of 0 is an
	 * empty list, any other count states PMKIDs the element does not hold.
	 */
	{
		static const u16 counts[] = { 0, 1, 2, 16, 255, 256, 0xffff };
		unsigned int i;

		for (i = 0; i < sizeof(counts) / sizeof(counts[0]); i++) {
			int want = counts[i] == 0 ? _SUCCESS : _FAIL;

			memcpy(tmp, full, sizeof(full));
			tmp[22] = (u8)counts[i];
			tmp[23] = (u8)(counts[i] >> 8);
			tmp[1] = 22;
			b = t_exact(tmp, 24);
			CHECK(rtw_rsne_info_parse(b, 24, &info) == want && info.err == (want == _FAIL),
			      "PMKID count %u with no list behind it", counts[i]);
			if (want == _SUCCESS)
				CHECK(info.pmkid_cnt == 0 && info.pmkid_list == b + 24 && info.gmcs == NULL,
				      "an empty PMKID list at the end of the element");
			else
				CHECK(info.pmkid_cnt == 0 && info.pmkid_list == NULL,
				      "no list handed out for a count of %u the element does not hold", counts[i]);
			mfp = 77;
			CHECK(rtw_parse_wpa2_ie(b, 24, &group, &pairwise, &akm, &mfp) == want,
			      "PMKID count %u with no list behind it, through rtw_parse_wpa2_ie()", counts[i]);
			t_exact_free(b, 24);
		}
	}

	/*
	 * The same for a count of suites, pairwise and AKM: an element that
	 * ends behind one holds an empty list for a count of 0, and is no RSN
	 * element for any other count. Taken, it went out as it was, in an
	 * association request, and from a beacon it was an RSN BSS with no
	 * pairwise cipher and no AKM.
	 */
	{
		static const u16 counts[] = { 0, 1, 2, 16, 255, 256, 0xffff };
		static const struct { unsigned int at; const char *what; } list[] = {
			{ 8, "pairwise" }, { 14, "AKM" },
		};
		unsigned int i, k;

		for (k = 0; k < sizeof(list) / sizeof(list[0]); k++) {
			unsigned int at = list[k].at, len = at + 2;

			for (i = 0; i < sizeof(counts) / sizeof(counts[0]); i++) {
				int want = counts[i] == 0 ? _SUCCESS : _FAIL;

				memcpy(tmp, full, sizeof(full));
				tmp[at] = (u8)counts[i];
				tmp[at + 1] = (u8)(counts[i] >> 8);
				tmp[1] = (u8)(len - 2);
				b = t_exact(tmp, len);
				CHECK(rtw_rsne_info_parse(b, len, &info) == want && info.err == (want == _FAIL),
				      "%s count %u with no list behind it", list[k].what, counts[i]);
				if (want == _SUCCESS && at == 8)
					CHECK(info.pcs_cnt == 0 && info.pcs_list == b + len && info.akm_list == NULL,
					      "an empty pairwise list at the end of the element");
				else if (want == _SUCCESS)
					CHECK(info.pcs_cnt == 1 && info.akm_cnt == 0 && info.akm_list == b + len
					      && info.cap == NULL, "an empty AKM list at the end of the element");
				else
					CHECK((at == 8 ? info.pcs_cnt == 0 && info.pcs_list == NULL
					       : info.akm_cnt == 0 && info.akm_list == NULL),
					      "no %s list handed out for a count of %u the element does not hold",
					      list[k].what, counts[i]);
				group = pairwise = -1;
				CHECK(rtw_parse_wpa2_ie(b, len, &group, &pairwise, &akm, &mfp) == want,
				      "%s count %u with no list behind it, through rtw_parse_wpa2_ie()",
				      list[k].what, counts[i]);
				t_exact_free(b, len);
			}
		}
	}
}

/*
 * What rtw_parse_wpa2_ie() says of the management frame protection an AP
 * advertises (MFPC, MFPR), from the elements of a beacon or probe response
 * as a caller finds the RSN element there (rtw_get_ie()). The AP's elements
 * are built here: an SSID element, an RSN element with the given
 * capabilities, an empty PMKID list and a group management suite (its first
 * len bytes; 0: none) and a supported rates element.
 *
 * No station decides by these elements any more whether its association
 * protects management frames: a beacon is no proof of who sent it, and the
 * mark of an AP's entry is set by the management group key of the
 * association (rtw_pmf_sta_mark(), tools/pmf-test). What the parser answers
 * for each of these elements stays as it was.
 */
static u32 t_ap_ies(u8 *buf, u16 cap, int len)
{
	u8 rsn[] = {
		0x30, 0, 0x01, 0x00,				/* header, version */
		0x00, 0x0f, 0xac, 0x04,				/* group: CCMP */
		0x01, 0x00, 0x00, 0x0f, 0xac, 0x04,		/* 1 pairwise: CCMP */
		0x01, 0x00, 0x00, 0x0f, 0xac, 0x02,		/* 1 AKM: PSK */
		(u8)cap, (u8)(cap >> 8),			/* capabilities */
		0x00, 0x00,					/* no PMKID */
		0x00, 0x0f, 0xac, 0x06,				/* group management suite */
	};
	static const u8 rates[] = { 0x82, 0x84, 0x8b, 0x96 };
	u32 pos;

	pos = put_ie(buf, 0, 0, (const u8 *)"ap", 2);
	if (len) {
		rsn[1] = (u8)(len - 2);
		memcpy(buf + pos, rsn, len);
		pos += len;
	}
	return put_ie(buf, pos, 1, rates, sizeof(rates));
}

/* the AP's capability as its elements say it; MFP_NO without an RSN element or with one that does not parse */
static u8 t_ap_mfp(u8 *ies, u32 n, int *parsed)
{
	u8 *rsne;
	sint rsne_len = 0;
	u8 mfp = MFP_NO;

	*parsed = 0;
	rsne = rtw_get_ie(ies, WLAN_EID_RSN, &rsne_len, (sint)n);
	if (rsne && rtw_parse_wpa2_ie(rsne, rsne_len + 2, NULL, NULL, NULL, &mfp) == _SUCCESS)
		*parsed = 1;
	else
		mfp = MFP_NO;
	return mfp;
}

static void test_rsn_ap_mfp(void)
{
	/* capabilities of the AP: MFPR is bit 6, MFPC bit 7; MFPR alone is no capability */
	static const struct {
		u16 cap;
		u8 want;
	} caps[] = {
		{ 0x0000, MFP_NO }, { 0x0040, MFP_INVALID }, { 0x0080, MFP_OPTIONAL },
		{ 0x00c0, MFP_REQUIRED }, { 0x0c80, MFP_OPTIONAL }, { 0x000c, MFP_NO },
	};
	u8 buf[64];
	unsigned int j;
	int parsed;
	u32 n;
	u8 *b;
	u8 mfp;

	for (j = 0; j < sizeof(caps) / sizeof(caps[0]); j++) {
		n = t_ap_ies(buf, caps[j].cap, 22);
		b = t_exact(buf, n);
		mfp = t_ap_mfp(b, n, &parsed);
		CHECK(parsed && mfp == caps[j].want, "AP capabilities %04x: parsed %d, protection %u, want %u", caps[j].cap, parsed,
		      mfp, caps[j].want);
		t_exact_free(b, n);
	}

	/* an AP without an RSN element, or with one that ends before its capabilities, advertises none */
	n = t_ap_ies(buf, 0x00c0, 0);
	b = t_exact(buf, n);
	CHECK(t_ap_mfp(b, n, &parsed) == MFP_NO && !parsed, "an AP without an RSN element");
	t_exact_free(b, n);
	n = t_ap_ies(buf, 0x00c0, 20);
	b = t_exact(buf, n);
	CHECK(t_ap_mfp(b, n, &parsed) == MFP_NO, "an AP whose RSN element ends before its capabilities");
	t_exact_free(b, n);
	/* one that does not parse: a pairwise count of 2 with one suite */
	n = t_ap_ies(buf, 0x00c0, 22);
	buf[4 + 8] = 2;
	b = t_exact(buf, n);
	CHECK(t_ap_mfp(b, n, &parsed) == MFP_NO, "an AP whose RSN element does not parse");
	t_exact_free(b, n);
	/* the elements end inside the RSN element: nothing behind them is read */
	n = t_ap_ies(buf, 0x00c0, 22);
	b = t_exact(buf, 4 + 21);
	CHECK(t_ap_mfp(b, 4 + 21, &parsed) == MFP_NO && !parsed, "elements that end inside the RSN element");
	t_exact_free(b, 4 + 21);
	CHECK(t_ap_mfp(buf, 0, &parsed) == MFP_NO && !parsed, "no elements");

	/* bytes behind the last whole field of the AP's element: what it says stands */
	for (j = 22; j <= 28; j++) {
		n = t_ap_ies(buf, 0x0080, (int)j);
		b = t_exact(buf, n);
		CHECK(t_ap_mfp(b, n, &parsed) == MFP_OPTIONAL && parsed, "an AP whose RSN element is %u bytes long", j);
		t_exact_free(b, n);
		n = t_ap_ies(buf, 0x0000, (int)j);
		b = t_exact(buf, n);
		CHECK(t_ap_mfp(b, n, &parsed) == MFP_NO && parsed, "an AP without MFPC whose RSN element is %u bytes long", j);
		t_exact_free(b, n);
	}
}

/*
 * rtw_rsne_set_pmkid(). The elements are built here: version, group suite,
 * one pairwise suite, akms AKM suites and the capabilities; behind them a
 * PMKID count (cnt < 0: the element ends without one) with the PMKIDs named
 * in ids, a group management suite (gm) and tail more bytes.
 */
#define T_RSNE_MAX	(2 + 255)

static void t_pmkid(u8 *p, u8 id)
{
	int i;

	for (i = 0; i < 16; i++)
		p[i] = (u8)(id + i);
}

static uint t_rsne(u8 *b, int akms, int cnt, const char *ids, int gm, int tail)
{
	static const u8 head[] = {
		0x30, 0, 0x01, 0x00, 0x00, 0x0f, 0xac, 0x04, 0x01, 0x00, 0x00, 0x0f, 0xac, 0x04,
	};
	static const u8 akm[] = { 0x00, 0x0f, 0xac, 0x08 }, gmcs[] = { 0x00, 0x0f, 0xac, 0x06 };
	uint len = sizeof(head);
	int i;

	memcpy(b, head, len);
	b[len++] = (u8)akms;
	b[len++] = 0;
	for (i = 0; i < akms; i++, len += 4)
		memcpy(b + len, akm, 4);
	b[len++] = 0xc0;
	b[len++] = 0x00;
	if (cnt >= 0) {
		b[len++] = (u8)cnt;
		b[len++] = 0;
		for (; *ids; ids++, len += 16)
			t_pmkid(b + len, (u8)*ids);
		if (gm) {
			memcpy(b + len, gmcs, 4);
			len += 4;
		}
		for (i = 0; i < tail; i++)
			b[len++] = (u8)(0xe0 + i);
	}
	b[1] = (u8)(len - 2);
	return len;
}

/*
 * One rewrite in a buffer of exactly room bytes: the answer is want_len, and
 * the element is want (NULL: the bytes it was given). A write or a read
 * behind the buffer is the sanitizer's to report.
 */
static void t_set_pmkid(const char *what, const u8 *in, uint in_len, uint room, const u8 *pmkid,
			const u8 *want, uint want_len)
{
	u8 tmp[2 * T_RSNE_MAX];
	uint got, cmp_len = want ? want_len : in_len;
	u8 *b;

	memset(tmp, 0xa5, sizeof(tmp));
	memcpy(tmp, in, in_len);
	b = t_exact(tmp, room);
	got = rtw_rsne_set_pmkid(b, in_len, room, pmkid);
	CHECK(got == want_len, "%s: length %u, not %u", what, got, want_len);
	CHECK(memcmp(b, want ? want : in, cmp_len) == 0, "%s: bytes of the element", what);
	CHECK(room <= in_len || room <= want_len || b[room - 1] == 0xa5, "%s: byte behind the element", what);
	t_exact_free(b, room);
}

/*
 * rtw_rsn_names_mgmt_group_cipher(): whether elements hold an RSN element
 * that names a management group cipher. It is asked of the elements of a
 * connect request, user space's own, built for the association it asks for.
 * The elements here are shaped as a supplicant builds its RSN element:
 * version, group cipher, pairwise ciphers, AKMs, capabilities, and a PMKID
 * count and the management group cipher only where it selected one.
 */
static void test_rsn_names_cipher(void)
{
	static const struct {
		u16 cap;
		int len;
		int want;
		const char *what;
	} c[] = {
		{ 0x0080, 28, 1, "capable, the cipher named (protection negotiated with an AP that is capable)" },
		{ 0x00c0, 28, 1, "required, the cipher named" },
		{ 0x0080, 22, 0, "capable, the element ends with its capabilities (no cipher selected)" },
		{ 0x0080, 24, 0, "capable, a PMKID count of 0 and no cipher" },
		{ 0x0080, 26, 0, "capable, half a cipher behind the PMKID count" },
		{ 0x0000, 22, 0, "no protection" },
		{ 0x0000, 28, 1, "the cipher named without the capability (the capability is asked apart)" },
		{ 0x0080, 20, 0, "the element ends before its capabilities" },
		{ 0x0080, 0, 0, "no RSN element" },
	};
	/* with one PMKID (a cached association): the count, the PMKID, then the cipher */
	static const u8 cached[] = {
		0x30, 42, 0x01, 0x00,
		0x00, 0x0f, 0xac, 0x04,
		0x01, 0x00, 0x00, 0x0f, 0xac, 0x04,
		0x01, 0x00, 0x00, 0x0f, 0xac, 0x02,
		0x80, 0x00,
		0x01, 0x00,
		0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11,
		0x00, 0x0f, 0xac, 0x06,
	};
	u8 buf[96];
	unsigned int j;
	u32 n;
	u8 *b;

	for (j = 0; j < sizeof(c) / sizeof(c[0]); j++) {
		n = t_ap_ies(buf, c[j].cap, c[j].len);
		b = t_exact(buf, n);
		CHECK(rtw_rsn_names_mgmt_group_cipher(b, n) == c[j].want, "%s: %d, want %d", c[j].what,
		      rtw_rsn_names_mgmt_group_cipher(b, n), c[j].want);
		t_exact_free(b, n);
	}

	b = t_exact(cached, sizeof(cached));
	CHECK(rtw_rsn_names_mgmt_group_cipher(b, sizeof(cached)) == 1, "the cipher behind a PMKID");
	t_exact_free(b, sizeof(cached));
	memcpy(buf, cached, sizeof(cached) - 4);
	buf[1] = 38;
	b = t_exact(buf, sizeof(cached) - 4);
	CHECK(rtw_rsn_names_mgmt_group_cipher(b, sizeof(cached) - 4) == 0, "a PMKID and no cipher behind it");
	t_exact_free(b, sizeof(cached) - 4);

	/* an element that does not parse names none: a pairwise count of 2 with one suite */
	n = t_ap_ies(buf, 0x0080, 28);
	buf[4 + 8] = 2;
	b = t_exact(buf, n);
	CHECK(rtw_rsn_names_mgmt_group_cipher(b, n) == 0, "an RSN element that does not parse");
	t_exact_free(b, n);
	/* the elements end inside the RSN element: nothing behind them is read */
	n = t_ap_ies(buf, 0x0080, 28);
	b = t_exact(buf, 4 + 27);
	CHECK(rtw_rsn_names_mgmt_group_cipher(b, 4 + 27) == 0, "elements that end inside the RSN element");
	t_exact_free(b, 4 + 27);
	CHECK(rtw_rsn_names_mgmt_group_cipher(buf, 0) == 0, "no elements");
	CHECK(rtw_rsn_names_mgmt_group_cipher(NULL, 0) == 0, "no elements at all");
}

static void test_rsne_set_pmkid(void)
{
	u8 in[2 * T_RSNE_MAX], want[2 * T_RSNE_MAX], a[16], b[16];
	uint n, w;
	int gm;

	t_pmkid(a, 'A');
	t_pmkid(b, 'B');

	for (gm = 0; gm <= 1; gm++) {
		/* one or more PMKIDs become the one asked for */
		n = t_rsne(in, 1, 1, "A", gm, 0);
		w = t_rsne(want, 1, 1, "B", gm, 0);
		t_set_pmkid("another PMKID in place of the one", in, n, n, b, want, w);
		n = t_rsne(in, 1, 2, "AC", gm, 0);
		t_set_pmkid("one PMKID in place of two", in, n, n, b, want, w);
		n = t_rsne(in, 1, 3, "ABC", gm, 0);
		t_set_pmkid("one PMKID in place of three with it among them", in, n, n, b, want, w);

		/* and none when none is asked for */
		w = t_rsne(want, 1, 0, "", gm, 0);
		n = t_rsne(in, 1, 1, "A", gm, 0);
		t_set_pmkid("the PMKID taken out", in, n, n, NULL, want, w);
		n = t_rsne(in, 1, 2, "AB", gm, 0);
		t_set_pmkid("two PMKIDs taken out", in, n, n, NULL, want, w);

		/* nothing to do: the bytes stay */
		n = t_rsne(in, 1, 1, "A", gm, 0);
		t_set_pmkid("the same PMKID", in, n, n, a, NULL, n);
		n = t_rsne(in, 1, 0, "", gm, 0);
		t_set_pmkid("no PMKID in an empty list", in, n, n, NULL, NULL, n);

		/* an empty list takes the PMKID where the buffer has the 16 bytes */
		w = t_rsne(want, 1, 1, "B", gm, 0);
		t_set_pmkid("a PMKID into an empty list", in, n, n + 16, b, want, w);
	}

	/* an element without a count, and no PMKID to set */
	n = t_rsne(in, 1, -1, "", 0, 0);
	t_set_pmkid("no PMKID in an element without a count", in, n, n, NULL, NULL, n);

	/* an element that ends with its capabilities gets a count and the PMKID, 18 bytes, where the buffer has them */
	n = t_rsne(in, 1, -1, "", 0, 0);
	w = t_rsne(want, 1, 1, "B", 0, 0);
	CHECK(w == n + 18, "a count and a PMKID are 18 bytes: %u %u", n, w);
	t_set_pmkid("a PMKID into an element without a count", in, n, n + 18, b, want, w);
	t_set_pmkid("a PMKID into an element without a count, in the longest buffer", in, n, T_RSNE_MAX, b, want, w);
	t_set_pmkid("a PMKID into an element without a count, one byte short", in, n, n + 17, b, NULL, n);
	t_set_pmkid("a PMKID into an element without a count, no room", in, n, n, b, NULL, n);

	/*
	 * A count of PMKIDs with no list behind it is no element: it does not
	 * parse, with a PMKID to set or without, and its bytes stay. Left to
	 * pass as an element without a list, it went out unchanged where no
	 * PMKID was to be named: a count of PMKIDs and none behind it.
	 */
	n = t_rsne(in, 1, 1, "", 0, 0);
	t_set_pmkid("no PMKID in an element that ends behind a count of 1", in, n, n, NULL, NULL, 0);
	t_set_pmkid("a PMKID into an element that ends behind a count of 1", in, n, n + 16, b, NULL, 0);
	n = t_rsne(in, 1, 3, "", 0, 0);
	t_set_pmkid("no PMKID in an element that ends behind a count of 3", in, n, n, NULL, NULL, 0);
	t_set_pmkid("a PMKID into an element that ends behind a count of 3", in, n, T_RSNE_MAX, b, NULL, 0);

	/* an empty list in a buffer without the 16 bytes stays empty */
	for (gm = 0; gm <= 1; gm++) {
		n = t_rsne(in, 1, 0, "", gm, 0);
		t_set_pmkid("a PMKID into an empty list, one byte short", in, n, n + 15, b, NULL, n);
		t_set_pmkid("a PMKID into an empty list, no room", in, n, n, b, NULL, n);
	}

	/*
	 * An element that ends before its capabilities has no place for a
	 * count; one cut right behind a count of suites, 10 or 16, is no
	 * element and stays as it is too.
	 */
	n = t_rsne(in, 1, -1, "", 0, 0);
	for (w = 4; w < n; w++) {
		static const u8 cut_ok[22] = { [4] = 1, [8] = 1, [14] = 1, [20] = 1, [21] = 1 };

		memcpy(want, in, w);
		want[1] = (u8)(w - 2);
		t_set_pmkid("a PMKID into an element cut before its capabilities", want, w, T_RSNE_MAX, b, NULL,
			    cut_ok[w] ? w : 0);
		t_set_pmkid("no PMKID in an element cut before its capabilities", want, w, w, NULL, NULL,
			    cut_ok[w] ? w : 0);
	}

	/* what follows the list moves with its end, whatever it is: up over itself, and down */
	n = t_rsne(in, 1, 0, "", 1, 20);
	w = t_rsne(want, 1, 1, "B", 1, 20);
	t_set_pmkid("a PMKID in front of 24 more bytes", in, n, w, b, want, w);
	n = t_rsne(in, 1, 3, "ABC", 1, 20);
	t_set_pmkid("one PMKID in place of three in front of 24 more bytes", in, n, n, b, want, w);
	w = t_rsne(want, 1, 0, "", 1, 20);
	t_set_pmkid("three PMKIDs taken out in front of 24 more bytes", in, n, n, NULL, want, w);

	/*
	 * A part of a field behind the last whole one moves with the end of
	 * the list too: one byte behind the capabilities, where the count goes
	 * (the rewrite puts the count in front of it), and up to three behind
	 * the list, where a group management suite goes.
	 */
	n = t_rsne(in, 1, -1, "", 0, 0);
	in[n++] = 0xee;
	in[1]++;
	w = t_rsne(want, 1, 1, "B", 0, 0);
	want[w++] = 0xee;
	want[1]++;
	t_set_pmkid("a PMKID into an element with one byte behind its capabilities", in, n, T_RSNE_MAX, b, want, w);
	t_set_pmkid("no PMKID in an element with one byte behind its capabilities", in, n, n, NULL, NULL, n);
	for (gm = 1; gm <= 3; gm++) {
		n = t_rsne(in, 1, 1, "A", 0, gm);
		w = t_rsne(want, 1, 1, "B", 0, gm);
		t_set_pmkid("a PMKID in front of 1-3 bytes", in, n, n, b, want, w);
		w = t_rsne(want, 1, 0, "", 0, gm);
		t_set_pmkid("a PMKID taken out in front of 1-3 bytes", in, n, n, NULL, want, w);
	}

	/* no element is longer than its length byte says: 257 bytes are the last that take the PMKID */
	n = t_rsne(in, 54, 0, "", 1, 1);
	w = t_rsne(want, 54, 1, "B", 1, 1);
	CHECK(n == T_RSNE_MAX - 16 && w == T_RSNE_MAX, "241 and 257 bytes: %u %u", n, w);
	t_set_pmkid("a PMKID that makes 257 bytes", in, n, 2 * T_RSNE_MAX, b, want, w);
	t_set_pmkid("a PMKID that makes 257 bytes in 256", in, n, T_RSNE_MAX - 1, b, NULL, n);
	n = t_rsne(in, 54, 0, "", 1, 2);
	t_set_pmkid("a PMKID that would make 258 bytes", in, n, 2 * T_RSNE_MAX, b, NULL, n);
	n = t_rsne(in, 59, -1, "", 0, 0);
	CHECK(n == T_RSNE_MAX - 3, "254 bytes: %u", n);
	t_set_pmkid("a count and a PMKID that would make 272 bytes", in, n, 2 * T_RSNE_MAX, b, NULL, n);

	/* an element that does not parse is left alone */
	n = t_rsne(in, 1, 1, "A", 0, 0);
	in[1]++;
	t_set_pmkid("a length byte that disagrees with the length", in, n, n, b, NULL, 0);
	t_set_pmkid("three bytes of an element", in, 3, 3, b, NULL, 0);
}

/*
 * rtw_bcn_sec_parse(): the security elements of the beacon data an AP is
 * started with. The elements are the ones hostapd writes for its usual
 * configurations, in its order: SSID, rates and DS parameter set (the head),
 * then ERP, extended rates, the RSN element, HT, extended capabilities, and
 * the vendor elements with the WPA one first.
 */
static const u8 bcn_head[] = {
	0x00, 0x04, 't', 'e', 's', 't',
	0x01, 0x08, 0x82, 0x84, 0x8b, 0x96, 0x0c, 0x12, 0x18, 0x24,
	0x03, 0x01, 0x06,
	0x2a, 0x01, 0x04,				/* ERP */
	0x32, 0x04, 0x30, 0x48, 0x60, 0x6c,		/* extended rates */
};
static const u8 bcn_zeros[26];
static const u8 bcn_wmm[] = {
	0xdd, 0x18, 0x00, 0x50, 0xf2, 0x02, 0x01, 0x01, 0x01, 0x00,
	0x03, 0xa4, 0x00, 0x00, 0x27, 0xa4, 0x00, 0x00, 0x42, 0x43, 0x5e, 0x00, 0x62, 0x32, 0x2f, 0x00,
};
static const u8 bcn_wps[] = {
	0xdd, 0x0e, 0x00, 0x50, 0xf2, 0x04, 0x10, 0x4a, 0x00, 0x01, 0x10, 0x10, 0x44, 0x00, 0x01, 0x02,
};

#define T_RSN_CCMP	0x00, 0x0f, 0xac, 0x04
#define T_RSN_TKIP	0x00, 0x0f, 0xac, 0x02
#define T_RSN_BIP		0x00, 0x0f, 0xac, 0x06
#define T_WPA_CCMP	0x00, 0x50, 0xf2, 0x04
#define T_WPA_TKIP	0x00, 0x50, 0xf2, 0x02

/* wpa=2, wpa_key_mgmt=WPA-PSK, rsn_pairwise=CCMP */
static const u8 rsn_wpa2_psk[] = {
	0x30, 0x14, 0x01, 0x00, T_RSN_CCMP, 0x01, 0x00, T_RSN_CCMP, 0x01, 0x00, 0x00, 0x0f, 0xac, 0x02, 0x0c, 0x00,
};
/* the same with ieee80211w=1: MFP capable, and the group management cipher behind an empty PMKID list */
static const u8 rsn_wpa2_psk_mfpc[] = {
	0x30, 0x1a, 0x01, 0x00, T_RSN_CCMP, 0x01, 0x00, T_RSN_CCMP, 0x01, 0x00, 0x00, 0x0f, 0xac, 0x02, 0x8c, 0x00,
	0x00, 0x00, T_RSN_BIP,
};
/* wpa_key_mgmt=WPA-EAP */
static const u8 rsn_wpa2_eap[] = {
	0x30, 0x14, 0x01, 0x00, T_RSN_CCMP, 0x01, 0x00, T_RSN_CCMP, 0x01, 0x00, 0x00, 0x0f, 0xac, 0x01, 0x0c, 0x00,
};
/* wpa_key_mgmt=SAE, ieee80211w=2 */
static const u8 rsn_wpa3_sae[] = {
	0x30, 0x1a, 0x01, 0x00, T_RSN_CCMP, 0x01, 0x00, T_RSN_CCMP, 0x01, 0x00, 0x00, 0x0f, 0xac, 0x08, 0xcc, 0x00,
	0x00, 0x00, T_RSN_BIP,
};
/* wpa_key_mgmt=WPA-PSK SAE, ieee80211w=1 */
static const u8 rsn_wpa3_transition[] = {
	0x30, 0x1e, 0x01, 0x00, T_RSN_CCMP, 0x01, 0x00, T_RSN_CCMP,
	0x02, 0x00, 0x00, 0x0f, 0xac, 0x02, 0x00, 0x0f, 0xac, 0x08, 0x8c, 0x00, 0x00, 0x00, T_RSN_BIP,
};
/* wpa=3, wpa_pairwise=TKIP CCMP: both elements, the group cipher TKIP */
static const u8 rsn_mixed[] = {
	0x30, 0x18, 0x01, 0x00, T_RSN_TKIP, 0x02, 0x00, T_RSN_CCMP, T_RSN_TKIP, 0x01, 0x00, 0x00, 0x0f, 0xac, 0x02, 0x0c, 0x00,
};
static const u8 wpa_mixed[] = {
	0xdd, 0x1a, 0x00, 0x50, 0xf2, 0x01, 0x01, 0x00, T_WPA_TKIP, 0x02, 0x00, T_WPA_CCMP, T_WPA_TKIP,
	0x01, 0x00, 0x00, 0x50, 0xf2, 0x02,
};
/* wpa=1, wpa_pairwise=TKIP */
static const u8 wpa_tkip[] = {
	0xdd, 0x16, 0x00, 0x50, 0xf2, 0x01, 0x01, 0x00, T_WPA_TKIP, 0x01, 0x00, T_WPA_TKIP, 0x01, 0x00, 0x00, 0x50, 0xf2, 0x02,
};
/* wpa_key_mgmt=OWE, ieee80211w=2: an AKM the parser has no name for */
static const u8 rsn_owe[] = {
	0x30, 0x1a, 0x01, 0x00, T_RSN_CCMP, 0x01, 0x00, T_RSN_CCMP, 0x01, 0x00, 0x00, 0x0f, 0xac, 0x12, 0xcc, 0x00,
	0x00, 0x00, T_RSN_BIP,
};
/* wpa_key_mgmt=WPA-EAP-SUITE-B-192, GCMP-256 and BIP-GMAC-256 */
static const u8 rsn_suite_b_192[] = {
	0x30, 0x1a, 0x01, 0x00, 0x00, 0x0f, 0xac, 0x09, 0x01, 0x00, 0x00, 0x0f, 0xac, 0x09,
	0x01, 0x00, 0x00, 0x0f, 0xac, 0x0c, 0xcc, 0x00, 0x00, 0x00, 0x00, 0x0f, 0xac, 0x0c,
};

struct bcn_sec_case {
	const char *name;
	const u8 *rsn, *wpa;	/* the whole elements, or NULL */
	u8 wps;			/* a WPS element behind the WMM one */
	/* what the BSS must start with */
	u8 want_rsn, want_wpa, mfp;
	int rsn_group, rsn_pairwise;
	u32 akm;
	int wpa_group, wpa_pairwise;
};

/* the beacon data of a case: the elements as hostapd orders them; the length */
static u32 bcn_sec_build(const struct bcn_sec_case *c, u8 *buf)
{
	u32 n = 0;

	memcpy(buf + n, bcn_head, sizeof(bcn_head));
	n += sizeof(bcn_head);
	if (c->rsn) {
		memcpy(buf + n, c->rsn, 2 + c->rsn[1]);
		n += 2 + c->rsn[1];
	}
	n = put_ie(buf, n, 0x2d, bcn_zeros, 26);	/* HT capabilities */
	n = put_ie(buf, n, 0x3d, bcn_zeros, 22);	/* HT operation */
	n = put_ie(buf, n, 0x7f, bcn_zeros, 8);		/* extended capabilities */
	if (c->wpa) {
		memcpy(buf + n, c->wpa, 2 + c->wpa[1]);
		n += 2 + c->wpa[1];
	}
	memcpy(buf + n, bcn_wmm, sizeof(bcn_wmm));
	n += sizeof(bcn_wmm);
	if (c->wps) {
		memcpy(buf + n, bcn_wps, sizeof(bcn_wps));
		n += sizeof(bcn_wps);
	}
	return n;
}

/*
 * The two searches rtw_check_beacon_data() made itself before it had
 * rtw_bcn_sec_parse(), statement for statement: the first RSN element, if
 * its body is not empty and it parses; then the vendor elements in turn up
 * to the first one with the WPA OUI and type, or an empty one.
 */
static void bcn_sec_before(u8 *ies, int len, struct rtw_bcn_sec *sec)
{
	static const u8 oui1[] = { 0x00, 0x50, 0xf2, 0x01 };
	int group = 0, pairwise = 0;
	sint ie_len = 0;
	u8 *p;

	memset(sec, 0, sizeof(*sec));
	sec->mfp_opt = MFP_NO;
	p = rtw_get_ie(ies, _WPA2_IE_ID_, &ie_len, len);
	if (p && ie_len > 0
	    && rtw_parse_wpa2_ie(p, ie_len + 2, &sec->rsn_group_cipher, &sec->rsn_pairwise_cipher, &sec->akm, &sec->mfp_opt) == _SUCCESS)
		sec->rsn = 1;

	ie_len = 0;
	for (p = ies; ; p += (ie_len + 2)) {
		p = rtw_get_ie(p, _VENDOR_SPECIFIC_IE_, &ie_len, (sint)(ies + len - p));
		if (p && rtw_ie_body_starts(p + 2, ie_len, oui1, 4)) {
			if (rtw_parse_wpa_ie(p, ie_len + 2, &group, &pairwise, NULL) == _SUCCESS) {
				sec->wpa = 1;
				sec->wpa_group_cipher = group;
				sec->wpa_pairwise_cipher = pairwise;
			}
			break;
		}
		if (p == NULL || ie_len == 0)
			break;
	}
}

static int bcn_sec_same(const struct rtw_bcn_sec *a, const struct rtw_bcn_sec *b)
{
	return a->rsn == b->rsn && a->wpa == b->wpa && a->mfp_opt == b->mfp_opt
	       && a->rsn_group_cipher == b->rsn_group_cipher && a->rsn_pairwise_cipher == b->rsn_pairwise_cipher
	       && a->akm == b->akm
	       && a->wpa_group_cipher == b->wpa_group_cipher && a->wpa_pairwise_cipher == b->wpa_pairwise_cipher;
}

/* 1 when the bytes behind the last whole element start like an RSN element or a vendor element */
static int bcn_sec_cut_tail(const u8 *ies, u32 len)
{
	struct rtw_ie_iter it;
	struct rtw_ie ie;

	rtw_ie_iter_init(&it, ies, len);
	while (rtw_ie_next(&it, &ie))
		;
	return it.remain && (it.pos[0] == _WPA2_IE_ID_ || it.pos[0] == _WPA_IE_ID_);
}

static void test_bcn_sec(void)
{
	static u8 gcmp256[] = { 0x00, 0x0f, 0xac, 0x09 };
	static u8 akm_owe[] = { 0x00, 0x0f, 0xac, 0x12 };
	static u8 akm_suite_b_192[] = { 0x00, 0x0f, 0xac, 0x0c };
	struct bcn_sec_case cases[] = {
		{ .name = "open" },
		{ .name = "open with WPS", .wps = 1 },
		{ .name = "WPA2-PSK", .rsn = rsn_wpa2_psk, .want_rsn = 1, .mfp = MFP_NO,
		  .rsn_group = WPA_CIPHER_CCMP, .rsn_pairwise = WPA_CIPHER_CCMP, .akm = WLAN_AKM_TYPE_PSK },
		{ .name = "WPA2-PSK with WPS", .rsn = rsn_wpa2_psk, .wps = 1, .want_rsn = 1, .mfp = MFP_NO,
		  .rsn_group = WPA_CIPHER_CCMP, .rsn_pairwise = WPA_CIPHER_CCMP, .akm = WLAN_AKM_TYPE_PSK },
		{ .name = "WPA2-PSK, MFP capable", .rsn = rsn_wpa2_psk_mfpc, .want_rsn = 1, .mfp = MFP_OPTIONAL,
		  .rsn_group = WPA_CIPHER_CCMP, .rsn_pairwise = WPA_CIPHER_CCMP, .akm = WLAN_AKM_TYPE_PSK },
		{ .name = "WPA2-EAP", .rsn = rsn_wpa2_eap, .want_rsn = 1, .mfp = MFP_NO,
		  .rsn_group = WPA_CIPHER_CCMP, .rsn_pairwise = WPA_CIPHER_CCMP, .akm = WLAN_AKM_TYPE_8021X },
		{ .name = "WPA3-SAE", .rsn = rsn_wpa3_sae, .want_rsn = 1, .mfp = MFP_REQUIRED,
		  .rsn_group = WPA_CIPHER_CCMP, .rsn_pairwise = WPA_CIPHER_CCMP, .akm = WLAN_AKM_TYPE_SAE },
		{ .name = "WPA3 transition", .rsn = rsn_wpa3_transition, .want_rsn = 1, .mfp = MFP_OPTIONAL,
		  .rsn_group = WPA_CIPHER_CCMP, .rsn_pairwise = WPA_CIPHER_CCMP, .akm = WLAN_AKM_TYPE_PSK | WLAN_AKM_TYPE_SAE },
		{ .name = "WPA and WPA2 mixed", .rsn = rsn_mixed, .wpa = wpa_mixed, .want_rsn = 1, .want_wpa = 1, .mfp = MFP_NO,
		  .rsn_group = WPA_CIPHER_TKIP, .rsn_pairwise = WPA_CIPHER_CCMP | WPA_CIPHER_TKIP, .akm = WLAN_AKM_TYPE_PSK,
		  .wpa_group = WPA_CIPHER_TKIP, .wpa_pairwise = WPA_CIPHER_CCMP | WPA_CIPHER_TKIP },
		{ .name = "WPA and WPA2 mixed with WPS", .rsn = rsn_mixed, .wpa = wpa_mixed, .wps = 1, .want_rsn = 1, .want_wpa = 1,
		  .mfp = MFP_NO, .rsn_group = WPA_CIPHER_TKIP, .rsn_pairwise = WPA_CIPHER_CCMP | WPA_CIPHER_TKIP,
		  .akm = WLAN_AKM_TYPE_PSK, .wpa_group = WPA_CIPHER_TKIP, .wpa_pairwise = WPA_CIPHER_CCMP | WPA_CIPHER_TKIP },
		{ .name = "WPA with TKIP", .wpa = wpa_tkip, .want_wpa = 1, .mfp = MFP_NO,
		  .wpa_group = WPA_CIPHER_TKIP, .wpa_pairwise = WPA_CIPHER_TKIP },
		/* suites the parser may have no name for: the element is read all the same */
		{ .name = "OWE", .rsn = rsn_owe, .want_rsn = 1, .mfp = MFP_REQUIRED,
		  .rsn_group = WPA_CIPHER_CCMP, .rsn_pairwise = WPA_CIPHER_CCMP, .akm = rtw_get_akm_suite_bitmap(akm_owe) },
		{ .name = "WPA3 192-bit", .rsn = rsn_suite_b_192, .want_rsn = 1, .mfp = MFP_REQUIRED,
		  .rsn_group = rtw_get_wpa2_cipher_suite(gcmp256), .rsn_pairwise = rtw_get_wpa2_cipher_suite(gcmp256),
		  .akm = rtw_get_akm_suite_bitmap(akm_suite_b_192) },
	};
	struct rtw_bcn_sec sec, before;
	u8 buf[256];
	u32 i, n, cut;
	u8 *b;

	for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		const struct bcn_sec_case *c = &cases[i];

		n = bcn_sec_build(c, buf);
		CHECK(rtw_ies_whole(buf, n), "%s: the test's own data is whole elements", c->name);
		b = t_exact(buf, n);
		memset(&sec, 0xa5, sizeof(sec));
		CHECK(rtw_bcn_sec_parse(b, (int)n, &sec) == _SUCCESS, "%s: the beacon data is taken", c->name);
		CHECK(sec.rsn == c->want_rsn && sec.wpa == c->want_wpa, "%s: RSN %u WPA %u", c->name, sec.rsn, sec.wpa);
		CHECK(sec.mfp_opt == c->mfp, "%s: MFP %u", c->name, sec.mfp_opt);
		CHECK(sec.rsn_group_cipher == c->rsn_group && sec.rsn_pairwise_cipher == c->rsn_pairwise,
		      "%s: RSN ciphers %#x %#x", c->name, sec.rsn_group_cipher, sec.rsn_pairwise_cipher);
		CHECK(sec.akm == c->akm, "%s: AKMs %#x", c->name, sec.akm);
		CHECK(sec.wpa_group_cipher == c->wpa_group && sec.wpa_pairwise_cipher == c->wpa_pairwise,
		      "%s: WPA ciphers %#x %#x", c->name, sec.wpa_group_cipher, sec.wpa_pairwise_cipher);
		/* exactly what the BSS started with before this function was there */
		bcn_sec_before(b, (int)n, &before);
		CHECK(bcn_sec_same(&sec, &before), "%s: the answer of the two searches this function stands for", c->name);
		t_exact_free(b, n);

		/*
		 * Cut anywhere, nothing behind the cut is read (the buffer ends
		 * there). A cut inside an RSN element or a vendor element
		 * leaves the start of one at the end, which may be the
		 * network's security element: such data is refused. Any other
		 * cut is taken, with the answer of the two searches, and never
		 * as a network without key management while its elements hold
		 * an RSN or a WPA element.
		 */
		for (cut = 0; cut < n; cut++) {
			int tail = bcn_sec_cut_tail(buf, cut);
			int ret;

			b = t_exact(buf, cut);
			memset(&sec, 0xa5, sizeof(sec));
			ret = rtw_bcn_sec_parse(b, (int)cut, &sec);
			CHECK(ret == (tail ? _FAIL : _SUCCESS), "%s cut after %u bytes: %s", c->name, cut,
			      tail ? "the start of an RSN or vendor element at the end, not refused" : "refused");
			if (ret == _SUCCESS) {
				bcn_sec_before(b, (int)cut, &before);
				CHECK(bcn_sec_same(&sec, &before), "%s cut after %u bytes: the answer of the two searches", c->name, cut);
				CHECK(!rtw_ies_have_wpa(b, cut) || sec.rsn || sec.wpa,
				      "%s cut after %u bytes: a security element in the data, and no key management", c->name, cut);
			}
			t_exact_free(b, cut);
		}
	}

	/* no elements at all, and a length a caller got wrong */
	b = t_exact(buf, 0);
	memset(&sec, 0xa5, sizeof(sec));
	CHECK(rtw_bcn_sec_parse(b, 0, &sec) == _SUCCESS && !sec.rsn && !sec.wpa && sec.mfp_opt == MFP_NO, "no elements");
	memset(&sec, 0xa5, sizeof(sec));
	CHECK(rtw_bcn_sec_parse(b, -1, &sec) == _SUCCESS && !sec.rsn && !sec.wpa && sec.mfp_opt == MFP_NO, "a negative length");
	t_exact_free(b, 0);
}

/* beacon data with the element elem at the place hostapd puts an RSN element (rsn) or the WPA one; the length */
static u32 bcn_sec_with(u8 *buf, const u8 *elem, int rsn, int empty_vendor_first)
{
	u32 n = 0;

	memcpy(buf + n, bcn_head, sizeof(bcn_head));
	n += sizeof(bcn_head);
	if (rsn)
		n = put_ie(buf, n, elem[0], elem + 2, elem[1]);
	n = put_ie(buf, n, 0x2d, bcn_zeros, 26);
	n = put_ie(buf, n, 0x3d, bcn_zeros, 22);
	if (empty_vendor_first)
		n = put_ie(buf, n, 0xdd, NULL, 0);
	if (!rsn)
		n = put_ie(buf, n, elem[0], elem + 2, elem[1]);
	memcpy(buf + n, bcn_wmm, sizeof(bcn_wmm));
	n += sizeof(bcn_wmm);
	return n;
}

/*
 * A security element the driver cannot read. Beacon data that holds an RSN
 * element or a WPA element is the data of a network with key management:
 * the element is read, or the data is refused. It is never taken as the
 * data of an open network, which is what the BSS would then run as while
 * its beacon says otherwise. What "cannot be read" means is the parsers'
 * own answer on the element (test_parse_rsn(), test_parse_wpa()).
 */
static void test_bcn_sec_unreadable(void)
{
	struct rtw_bcn_sec sec;
	u8 buf[256], elem[40];
	int group, pairwise, ret, want, is_wpa;
	u32 n, cut, refused = 0;
	u8 *b;

	/* an RSN element of cut bytes (its length byte says so), from the empty body up to the whole element */
	for (cut = 2; cut <= sizeof(rsn_wpa3_sae); cut++) {
		memcpy(elem, rsn_wpa3_sae, cut);
		elem[1] = (u8)(cut - 2);
		want = rtw_parse_wpa2_ie(elem, (int)cut, NULL, NULL, NULL, NULL);
		refused += want != _SUCCESS;
		n = bcn_sec_with(buf, elem, 1, 0);
		b = t_exact(buf, n);
		memset(&sec, 0xa5, sizeof(sec));
		ret = rtw_bcn_sec_parse(b, (int)n, &sec);
		CHECK(ret == want, "an RSN element of %u bytes that %s", cut,
		      want == _SUCCESS ? "parses: refused" : "does not parse: the data is taken");
		if (ret == _SUCCESS)
			CHECK(sec.rsn == 1 && !sec.wpa, "an RSN element of %u bytes: RSN %u WPA %u", cut, sec.rsn, sec.wpa);
		t_exact_free(b, n);
	}
	CHECK(refused >= 8, "the cuts of the RSN element hold ones that do not parse: %u", refused);

	/*
	 * A WPA element the same way. Without the OUI and the type (less
	 * than 6 bytes) a vendor element is not the WPA element, and no
	 * security element at all.
	 */
	refused = 0;
	for (cut = 2; cut <= sizeof(wpa_tkip); cut++) {
		memcpy(elem, wpa_tkip, cut);
		elem[1] = (u8)(cut - 2);
		is_wpa = cut >= 6;
		group = 0;
		pairwise = 0;
		want = is_wpa ? rtw_parse_wpa_ie(elem, (int)cut, &group, &pairwise, NULL) : _SUCCESS;
		refused += want != _SUCCESS;
		n = bcn_sec_with(buf, elem, 0, 0);
		b = t_exact(buf, n);
		memset(&sec, 0xa5, sizeof(sec));
		ret = rtw_bcn_sec_parse(b, (int)n, &sec);
		CHECK(ret == want, "a WPA element of %u bytes that %s", cut,
		      want == _SUCCESS ? "parses, or is none: refused" : "does not parse: the data is taken");
		if (ret == _SUCCESS)
			CHECK(sec.wpa == is_wpa && !sec.rsn, "a vendor element of %u bytes: WPA %u RSN %u", cut, sec.wpa, sec.rsn);
		t_exact_free(b, n);
	}
	CHECK(refused >= 8, "the cuts of the WPA element hold ones that do not parse: %u", refused);

	/* a WPA element whose pairwise list is empty */
	memcpy(elem, wpa_tkip, sizeof(wpa_tkip));
	elem[12] = 0;
	n = bcn_sec_with(buf, elem, 0, 0);
	b = t_exact(buf, n);
	CHECK(rtw_bcn_sec_parse(b, (int)n, &sec) == _FAIL, "a WPA element with a pairwise count of 0");
	t_exact_free(b, n);

	/* a vendor element with an empty body ahead of the WPA element does not hide it */
	n = bcn_sec_with(buf, wpa_tkip, 0, 1);
	b = t_exact(buf, n);
	memset(&sec, 0xa5, sizeof(sec));
	ret = rtw_bcn_sec_parse(b, (int)n, &sec);
	CHECK(ret == _SUCCESS && sec.wpa == 1 && sec.wpa_group_cipher == WPA_CIPHER_TKIP && sec.wpa_pairwise_cipher == WPA_CIPHER_TKIP,
	      "the WPA element behind an empty vendor element: %d, WPA %u, ciphers %#x %#x", ret, sec.wpa,
	      sec.wpa_group_cipher, sec.wpa_pairwise_cipher);
	t_exact_free(b, n);

	/* the first RSN element is the network's; a second one behind it is not looked at, as before */
	n = bcn_sec_with(buf, rsn_wpa2_psk, 1, 0);
	buf[n++] = 0x30;
	buf[n++] = 0x00;
	b = t_exact(buf, n);
	memset(&sec, 0xa5, sizeof(sec));
	ret = rtw_bcn_sec_parse(b, (int)n, &sec);
	CHECK(ret == _SUCCESS && sec.rsn == 1 && sec.rsn_pairwise_cipher == WPA_CIPHER_CCMP && sec.akm == WLAN_AKM_TYPE_PSK,
	      "a second RSN element behind the one that was read: %d, RSN %u", ret, sec.rsn);
	t_exact_free(b, n);
}

/*
 * The stream maps of core/rtw_vht.c, the rule an operating mode notification
 * is built on: the notification of n streams keeps every stream of the map
 * it is computed from that is within n and every stream already marked
 * unsupported unsupported, so a map rebuilt from itself can only lose
 * streams. The driver rebuilds from the map of the association, kept beside
 * the entry's, which gives the streams back when the peer asks for them
 * again; the last case computes from the lowered map, the behavior the fix
 * replaces, and shows it stays lowered.
 */
static void test_vht_stream_maps(void)
{
	/* an association of 2 streams: NSS 1-2 to MCS 9, NSS 3-8 unsupported */
	u8 assoc[2] = { 0xfa, 0xff };
	u8 lowered[2], rebuilt[2];

	CHECK(rtw_vht_mcsmap_to_nss(assoc) == 2, "the association's map reads as %u streams", (unsigned)rtw_vht_mcsmap_to_nss(assoc));

	/* the notification of 1 stream, computed over the association's map: a 1-stream map */
	rtw_vht_nss_to_mcsmap(1, lowered, assoc);
	CHECK(rtw_vht_mcsmap_to_nss(lowered) == 1, "1 stream of the 2-stream map: %02x %02x", lowered[0], lowered[1]);

	/* computed from the association's map, as the driver does: the notification
	 * of 2 streams gives them back, and one of 3 changes nothing */
	rtw_vht_nss_to_mcsmap(2, rebuilt, assoc);
	CHECK(rebuilt[0] == assoc[0] && rebuilt[1] == assoc[1], "2 streams from the association's map: %02x %02x", rebuilt[0], rebuilt[1]);
	rtw_vht_nss_to_mcsmap(3, rebuilt, assoc);
	CHECK(rebuilt[0] == assoc[0] && rebuilt[1] == assoc[1], "3 streams from the association's map: %02x %02x", rebuilt[0], rebuilt[1]);

	/* the behavior the fix replaces: the same notification computed from the
	 * lowered map keeps it lowered */
	rtw_vht_nss_to_mcsmap(2, rebuilt, lowered);
	CHECK(rebuilt[0] == lowered[0] && rebuilt[1] == lowered[1] && rebuilt[0] != assoc[0],
	      "2 streams from the lowered map: %02x %02x", rebuilt[0], rebuilt[1]);
}

void test_getters(void)
{
	test_get_ie();
	test_get_ie_ex();
	test_wpa_sec_wapi();
	test_vendor_attrs();
	test_wps_cm_clear();
	test_p2p_merge();
	test_p2p_dev_addr();
	test_chbw();
	test_action_parse();
	test_parse_wpa();
	test_parse_rsn();
	test_rsn_ap_mfp();
	test_rsn_names_cipher();
	test_rsne_set_pmkid();
	test_bcn_sec_unreadable();
	test_bcn_sec();
	test_vht_stream_maps();
}
