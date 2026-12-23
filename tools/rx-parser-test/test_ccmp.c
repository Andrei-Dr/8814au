// SPDX-License-Identifier: GPL-2.0
/*
 * The driver's software CCMP (aes_cipher and aes_decipher in
 * core/rtw_security.c), against known answers from another implementation
 * and against itself: a frame encrypted by the one must decrypt and verify
 * with the other, at every payload size up to the largest MPDU, and must
 * not verify once a bit of the payload, the MIC, the packet number or of a
 * header field the MIC covers is changed.
 *
 * The two functions and the AES helpers between them are cut out of the
 * driver source at build time (ccmp_extract.h, see the Makefile), not copied.
 * Frames sit in heap buffers of their exact size, so the sanitizer sees any
 * access past the frame.
 */
#include "t.h"
#include "rtw_memneq.h"

/* what that part of rtw_security.c takes from the driver's headers */
typedef unsigned int uint;
typedef int sint;
#define _SUCCESS	1
#define _FAIL		0
#define _rtw_memset(p, c, n)	memset(p, c, n)
#define _rtw_memcpy(d, s, n)	memcpy(d, s, n)
#define rtw_malloc(n)		malloc(n)
#define rtw_mfree(p, n)		free(p)
#define RTW_INFO(...)		do { } while (0)
#define CONFIG_IEEE80211W
#define BIT(n)			(1u << (n))
/* include/wifi.h: frame control type and subtype, and the header lengths */
#define GetFrameType(p)		((p)[0] & 0x0c)
#define get_frame_sub_type(p)	((p)[0] & 0xfc)
#define WIFI_MGT_TYPE		0x00
#define WIFI_DATA_TYPE		0x08
#define WIFI_DATA		0x08
#define WIFI_DATA_CFACK		0x18
#define WIFI_DATA_CFPOLL	0x28
#define WIFI_DATA_CFACKPOLL	0x38
#define WLAN_HDR_A3_LEN		24
#define WLAN_HDR_A4_LEN		30
#define WLAN_HDR_A3_QOS_LEN	26
#define WLAN_HDR_A4_QOS_LEN	32

#include "ccmp_extract.h"

static void one(struct t_rng *r, unsigned int hdrlen, u8 fc0, u8 fc1, unsigned int n)
{
	unsigned int total = hdrlen + 8 + n + 8, i, at;
	int is_data = (fc0 & 0x0c) == 0x08;
	int a4 = is_data && (fc1 & 0x03) == 0x03, qos = is_data && (fc0 & 0x80);
	u8 key[16];
	u8 *plain = malloc(total), *frame, *bad;
	sint res;

	if (!plain)
		abort();
	for (i = 0; i < 16; i++)
		key[i] = (u8)t_rand(r);
	for (i = 0; i < total; i++)
		plain[i] = (u8)t_rand(r);
	plain[0] = fc0;
	plain[1] = fc1;
	/* CCMP header: PN0 PN1 reserved, key ID with the extended IV bit, PN2..PN5 */
	plain[hdrlen + 2] = 0;
	plain[hdrlen + 3] = 0x20;

	frame = t_exact(plain, total);
	aes_cipher(key, hdrlen, frame, n);
	if (n)
		CHECK(memcmp(frame + hdrlen + 8, plain + hdrlen + 8, n) != 0 || n < 4, "payload of %u bytes left in the clear", n);

	/* a changed bit anywhere the MIC covers must fail the check */
	for (i = 0; i < 9; i++) {
		u8 bit = (u8)(1u << t_below(r, 8));

		switch (i) {
		case 0: at = hdrlen + 8 + (n ? t_below(r, n) : 0); if (!n) at = hdrlen + 8 + n; break;	/* payload (or MIC) */
		case 1: at = hdrlen + 8 + n + t_below(r, 8); break;	/* MIC */
		case 2: at = 10 + t_below(r, 6); break;			/* address 2 */
		case 3: at = hdrlen + (t_below(r, 2) ? 0 : 4 + t_below(r, 4)); break;	/* packet number */
		case 4: at = 4 + t_below(r, 6); break;			/* address 1 */
		case 5: at = 16 + t_below(r, 6); break;			/* address 3 */
		case 6: at = 1; bit = (u8)(1u << t_below(r, 2)); break;	/* frame control: to DS, from DS */
		case 7:							/* address 4 */
			if (!a4)
				continue;
			at = 24 + t_below(r, 6);
			break;
		default:						/* QoS control: the TID */
			if (!qos)
				continue;
			at = 24 + (a4 ? 6 : 0);
			bit = (u8)(1u << t_below(r, 4));
			break;
		}
		bad = t_exact(frame, total);
		bad[at] ^= bit;
		res = aes_decipher(key, hdrlen, bad, n + 8);
		CHECK(res == _FAIL, "hdrlen %u fc %02x %02x payload %u: verified with bit %02x of byte %u changed",
		      hdrlen, fc0, fc1, n, bit, at);
		t_exact_free(bad, total);
	}

	res = aes_decipher(key, hdrlen, frame, n + 8);
	CHECK(res == _SUCCESS, "hdrlen %u fc %02x %02x payload %u: own encryption does not verify", hdrlen, fc0, fc1, n);
	CHECK(!memcmp(frame, plain, hdrlen + 8 + n), "hdrlen %u payload %u: decrypted frame differs", hdrlen, n);
	t_exact_free(frame, total);
	free(plain);
}

#include "ccmp_vectors.h"

/*
 * Known answers, from another implementation (see ccmp_vectors.py): what the
 * driver decrypts must be what a correct transmitter sent, and what it
 * encrypts what a correct receiver expects. The round trips above cannot
 * tell: both directions build the nonce and the authenticated header fields
 * with the same helpers.
 */
static void known_answers(void)
{
	/* AES-128, FIPS 197 appendix C.1 */
	static const u8 aes_key[16] = { 0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f };
	static const u8 aes_in[16] = { 0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88, 0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff };
	static const u8 aes_out[16] = { 0x69, 0xc4, 0xe0, 0xd8, 0x6a, 0x7b, 0x04, 0x30, 0xd8, 0xcd, 0xb7, 0x80, 0x70, 0xb4, 0xc5, 0x5a };
	u8 k16[16], in16[16], out16[16];
	unsigned int k;

	memcpy(k16, aes_key, 16);
	memcpy(in16, aes_in, 16);
	aes128k128d(k16, in16, out16);
	CHECK(!memcmp(out16, aes_out, 16), "AES-128 block encryption does not give the FIPS 197 answer");

	for (k = 0; k < ARRAY_SIZE(ccmp_vecs); k++) {
		const struct ccmp_vec *v = &ccmp_vecs[k];
		unsigned int plain_len = v->hdrlen + 8u + v->len, total = plain_len + 8;
		u8 key[16];
		u8 *f;
		sint res;

		memcpy(key, v->tk, 16);

		f = t_exact(v->cipher, total);
		res = aes_decipher(key, v->hdrlen, f, v->len + 8u);
		CHECK(res == _SUCCESS, "%s: a correct frame does not verify", v->name);
		CHECK(!memcmp(f, v->plain, plain_len), "%s: decrypted payload differs", v->name);
		t_exact_free(f, total);

		f = malloc(total);
		if (!f)
			abort();
		memcpy(f, v->plain, plain_len);
		memset(f + plain_len, 0, 8);
		aes_cipher(key, v->hdrlen, f, v->len);
		CHECK(!memcmp(f, v->cipher, plain_len), "%s: encrypted payload differs", v->name);
		CHECK(!memcmp(f + plain_len, v->cipher + plain_len, 8), "%s: MIC differs", v->name);
		free(f);
	}
}

void test_ccmp(unsigned long iters, u64 seed)
{
	struct t_rng r = { seed ? seed : 0x082efa98ec4e6c89ULL };
	static const struct { u8 hdrlen, fc0, fc1; } kinds[] = {
		{ 24, 0x08, 0x42 },	/* data from the DS */
		{ 26, 0x88, 0x42 },	/* QoS data */
		{ 30, 0x08, 0x43 },	/* four addresses */
		{ 32, 0x88, 0x43 },	/* QoS, four addresses */
		{ 24, 0xd0, 0x40 },	/* protected action frame */
		{ 24, 0xc0, 0x40 },	/* protected deauthentication */
	};
	static const unsigned int sizes[] = { 0, 1, 2, 15, 16, 17, 31, 32, 33, 1500, 2007, 2008, 2009, 2048, 4000, 11400 };
	unsigned long n;
	unsigned int k, i;
	u8 short_frame[40] = { 0x08, 0x42 };

	known_answers();

	for (k = 0; k < ARRAY_SIZE(kinds); k++)
		for (i = 0; i < ARRAY_SIZE(sizes); i++)
			one(&r, kinds[k].hdrlen, kinds[k].fc0, kinds[k].fc1, sizes[i]);
	for (n = 0; n < iters / 20 + 50; n++) {
		k = t_below(&r, ARRAY_SIZE(kinds));
		one(&r, kinds[k].hdrlen, kinds[k].fc0, kinds[k].fc1, t_below(&r, 2400));
	}

	/* a payload length without room for a MIC is refused before anything is read */
	for (i = 0; i < 8; i++) {
		u8 *f = t_exact(short_frame, 24 + 8 + i);

		CHECK(aes_decipher(short_frame + 2, 24, f, i) == _FAIL, "a %u-byte payload accepted without a MIC", i);
		t_exact_free(f, 24 + 8 + i);
	}
}
