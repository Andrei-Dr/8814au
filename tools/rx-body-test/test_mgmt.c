// SPDX-License-Identifier: GPL-2.0
/*
 * The body of a protected management frame once it is decrypted
 * (include/rtw_rx_body.h, rtw_rx_mgmt_prot_body()): the frame must hold
 * its CCMP header and MIC and, behind them, the fixed fields of its
 * subtype, which the handlers read without looking at the length. Run on
 * frames of exactly their length.
 */
#include "t.h"
#include "rtw_rx_body.h"

/* the fixed fields of each management subtype, from IEEE 802.11-2020 9.3.3 */
static const u8 fixed[16] = { 4, 6, 10, 6, 0, 12, 10, 0, 12, 0, 2, 6, 2, 1, 1, 0 };

/* what validate_mgmt_protect() and the handler read of an exact-size frame; 0 when it reads nothing */
static int mgmt_read(u32 len, u32 hdrlen, u32 iv_len, u32 icv_len, u8 stype, u32 *data_len)
{
	u8 *f = malloc(len ? len : 1);	/* exactly the frame: ASan flags a read past it */
	int ok;

	if (!f)
		abort();
	memset(f, 0x4d, len);
	ok = rtw_rx_mgmt_prot_body(len, hdrlen, iv_len, icv_len, stype, data_len);
	if (ok) {
		/* the body moves over the CCMP header; the handler then reads the fixed fields */
		memmove(f + hdrlen, f + hdrlen + iv_len, *data_len);
		t_touch(f + hdrlen, fixed[stype >> 4]);
	}
	free(f);
	return ok;
}

static void test_mgmt_fixed(void)
{
	unsigned int s;
	u32 len, need, data_len;

	for (s = 0; s < 16; s++) {
		u8 stype = (u8)(s << 4);

		need = 24 + 8 + 8 + fixed[s];
		for (len = 0; len <= need + 12; len++) {
			int ok;

			data_len = 0xdeadbeef;
			ok = mgmt_read(len, 24, 8, 8, stype, &data_len);
			CHECK(ok == (len >= need), "subtype %u, %u bytes: %s", s, len, ok ? "taken" : "refused");
			if (ok)
				CHECK(data_len == len - 40 && data_len >= fixed[s], "subtype %u, %u bytes: body of %u",
				      s, len, data_len);
			else
				CHECK(data_len == 0xdeadbeef, "a refused frame set the body length");
		}
	}

	/* the subtypes the protection is for, by name: deauthentication, disassociation, action */
	CHECK(!mgmt_read(24 + 16 + 1, 24, 8, 8, 0xc0, &data_len), "a protected deauthentication without its reason taken");
	CHECK(mgmt_read(24 + 16 + 2, 24, 8, 8, 0xc0, &data_len) && data_len == 2, "a protected deauthentication refused");
	CHECK(!mgmt_read(24 + 16 + 1, 24, 8, 8, 0xa0, &data_len), "a protected disassociation without its reason taken");
	CHECK(!mgmt_read(24 + 16, 24, 8, 8, 0xd0, &data_len), "a protected action frame without its category taken");
	CHECK(mgmt_read(24 + 16 + 1, 24, 8, 8, 0xd0, &data_len) && data_len == 1, "a protected action frame refused");
	/* the subtype is read from its bits in place, not from the low nibble */
	CHECK(!mgmt_read(24 + 16 + 5, 24, 8, 8, 0x10, &data_len), "an association response read as a request");
}

static void test_mgmt_random(unsigned long iters, struct t_rng *r)
{
	unsigned long it;
	u32 len, hdrlen, iv, icv, data_len;
	u8 stype;

	for (it = 0; it < iters; it++) {
		len = t_below(r, 120);
		hdrlen = t_below(r, 40);
		iv = t_below(r, 20);
		icv = t_below(r, 20);
		stype = (u8)t_rand(r);
		CHECK(mgmt_read(len, hdrlen, iv, icv, stype, &data_len) == (len >= hdrlen + iv + icv + fixed[stype >> 4]),
		      "frame of %u bytes, %u + %u + %u around a body of subtype %u", len, hdrlen, iv, icv, stype >> 4);
	}
}

void test_mgmt(unsigned long iters, u64 seed)
{
	struct t_rng r = { seed ? seed ^ 0x3a6e : 0xe7037ed1a0b428dbULL };

	test_mgmt_fixed();
	test_mgmt_random(iters, &r);
}
