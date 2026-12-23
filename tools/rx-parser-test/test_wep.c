// SPDX-License-Identifier: GPL-2.0
/*
 * Software WEP of core/rtw_security.c (wep_extract.h: RC4, the CRC-32 and
 * the ICV check, cut out of the driver's source): a known answer made with
 * Python's zlib.crc32 and a reference RC4, decrypted and checked; any bit
 * changed in the ciphertext, and a body without room for an ICV, fail; a
 * key slot without a key decrypts nothing.
 */
#include "t.h"
#include "rtw_memneq.h"

typedef int sint;

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "wep_extract.h"
#pragma GCC diagnostic pop

/* RC4 key: IV 01 02 03, then the 40-bit key */
static const u8 wep_key[] = { 0x01, 0x02, 0x03, 0xa1, 0xb2, 0xc3, 0xd4, 0xe5 };
/* LLC/SNAP for IPv4, then "WEP known answer" */
static const u8 wep_plain[] = {
	0xaa, 0xaa, 0x03, 0x00, 0x00, 0x00, 0x08, 0x00, 0x57, 0x45, 0x50, 0x20, 0x6b, 0x6e, 0x6f, 0x77,
	0x6e, 0x20, 0x61, 0x6e, 0x73, 0x77, 0x65, 0x72,
};
/* the body above and its ICV 3f 0d c9 07, encrypted */
static const u8 wep_cipher[] = {
	0x8b, 0x3c, 0x84, 0xbe, 0x1b, 0xc7, 0xe7, 0xc4, 0xb9, 0xaa, 0xb3, 0xc8, 0xbe, 0xe0, 0x72, 0x93,
	0x33, 0xb4, 0xd1, 0xc1, 0x71, 0xc5, 0x98, 0x6b, 0xae, 0x75, 0xf3, 0x31,
};

static int wep_open(const u8 *cipher, sint len, u8 *out)
{
	struct arc4context ctx;
	u8 key[sizeof(wep_key)];

	memcpy(key, wep_key, sizeof(key));
	memcpy(out, cipher, len);
	arcfour_init(&ctx, key, sizeof(key));
	arcfour_encrypt(&ctx, out, out, len);
	return wep_icv_ok(out, len);
}

void test_wep(void)
{
	sint len = sizeof(wep_cipher);
	u8 c[sizeof(wep_cipher)], *b;
	int i, bit;

	b = t_exact(wep_cipher, len);
	CHECK(wep_open(b, len, b) && memcmp(b, wep_plain, sizeof(wep_plain)) == 0, "known answer");
	t_exact_free(b, len);

	/* every bit of the body and of the ICV is covered */
	for (i = 0; i < len; i++)
		for (bit = 0; bit < 8; bit++) {
			memcpy(c, wep_cipher, len);
			c[i] ^= (u8)(1 << bit);
			b = t_exact(c, len);
			CHECK(!wep_open(b, len, b), "bit %d of byte %d changed", bit, i);
			t_exact_free(b, len);
		}

	/* no room for an ICV; an empty body has the ICV of nothing */
	b = t_exact(wep_cipher, 3);
	CHECK(!wep_icv_ok(b, 3) && !wep_icv_ok(b, 0) && !wep_icv_ok(b, -1), "body shorter than an ICV");
	t_exact_free(b, 3);
	{
		static const u8 empty_icv[] = { 0x00, 0x00, 0x00, 0x00 };	/* CRC-32 of no bytes */

		b = t_exact(empty_icv, 4);
		CHECK(wep_icv_ok(b, 4), "ICV of an empty body");
		t_exact_free(b, 4);
	}

	/*
	 * A slot without a key: RC4 would be keyed by the IV alone, which the
	 * frame carries in clear, so anyone can make a body whose ICV checks
	 * out. Only a slot holding a WEP key of 5 or 13 bytes may decrypt.
	 */
	{
		struct arc4context ctx;
		u8 iv_only[3] = { 0x01, 0x02, 0x03 }, f[sizeof(wep_plain) + 4];
		u32 crc = getcrc32((u8 *)wep_plain, sizeof(wep_plain));
		u32 kl;

		memcpy(f, wep_plain, sizeof(wep_plain));
		for (i = 0; i < 4; i++)
			f[sizeof(wep_plain) + i] = (u8)(crc >> (8 * i));
		arcfour_init(&ctx, iv_only, sizeof(iv_only));
		arcfour_encrypt(&ctx, f, f, sizeof(f));
		arcfour_init(&ctx, iv_only, sizeof(iv_only));
		arcfour_encrypt(&ctx, f, f, sizeof(f));
		CHECK(wep_icv_ok(f, sizeof(f)), "a body made under the IV alone fails its ICV");

		for (kl = 0; kl <= 32; kl++)
			CHECK(rtw_wep_keylen_ok(kl) == (kl == 5 || kl == 13), "a key slot of %u bytes", kl);
		CHECK(!rtw_wep_keylen_ok(0xffffffffu), "a key slot of 2^32 - 1 bytes");
	}
}
