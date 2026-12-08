// SPDX-License-Identifier: GPL-2.0
/*
 * The bytes the Michael MIC of a TKIP frame covers (include/rtw_rx_body.h,
 * rtw_rx_tkip_mic_body()), run on frames of exactly their length: the MIC
 * check reads the body and the 8 bytes of MIC behind it, and nothing of a
 * frame too short to hold them.
 */
#include "t.h"
#include "rtw_rx_body.h"

/* what recvframe_chkmic() reads of an exact-size frame; 0 when it reads nothing */
static int mic_read(u32 len, u32 hdrlen, u32 iv_len, u32 icv_len, u32 *data_len)
{
	u8 *f = malloc(len ? len : 1);	/* exactly the frame: ASan flags a read past it */
	int ok;

	if (!f)
		abort();
	memset(f, 0x6d, len);
	ok = rtw_rx_tkip_mic_body(len, hdrlen, iv_len, icv_len, data_len);
	if (ok) {
		/* the MIC is computed over the body and compared with the 8 bytes behind it */
		t_touch(f + hdrlen + iv_len, *data_len);
		t_touch(f + hdrlen + iv_len + *data_len, RTW_BODY_TKIP_MIC_LEN);
	}
	free(f);
	return ok;
}

static void test_mic_fixed(void)
{
	/* the header lengths a TKIP data frame can have: 3 or 4 addresses, QoS, HT Control */
	static const u32 hdr[] = { 24, 26, 30, 32, 36 };
	unsigned int i;
	u32 len, data_len, need;

	for (i = 0; i < ARRAY_SIZE(hdr); i++) {
		need = hdr[i] + 8 + 4 + RTW_BODY_TKIP_MIC_LEN;	/* IV and extended IV, ICV, MIC */
		for (len = 0; len <= need + 40; len++) {
			int ok;

			data_len = 0xdeadbeef;
			ok = mic_read(len, hdr[i], 8, 4, &data_len);
			CHECK(ok == (len >= need), "header %u, frame of %u bytes: MIC body %s", hdr[i], len,
			      ok ? "taken" : "refused");
			if (ok)
				CHECK(data_len == len - need, "header %u, frame of %u bytes: %u bytes under the MIC",
				      hdr[i], len, data_len);
			else
				CHECK(data_len == 0xdeadbeef, "a refused frame set the MIC length");
		}
	}

	/* nothing but the MIC: an empty MSDU is covered by its MIC too */
	CHECK(mic_read(24 + 8 + 4 + 8, 24, 8, 4, &data_len) && data_len == 0, "an empty MSDU refused");
	/* a frame whose header alone is longer than it is */
	CHECK(!mic_read(20, 24, 8, 4, &data_len), "a frame shorter than its header taken");
	CHECK(!mic_read(0, 24, 8, 4, &data_len), "an empty frame taken");
}

static void test_mic_random(unsigned long iters, struct t_rng *r)
{
	unsigned long it;
	u32 len, hdrlen, iv, icv, data_len;

	for (it = 0; it < iters; it++) {
		len = t_below(r, 200);
		hdrlen = t_below(r, 40);
		iv = t_below(r, 20);
		icv = t_below(r, 20);
		CHECK(mic_read(len, hdrlen, iv, icv, &data_len) == (len >= hdrlen + iv + icv + 8),
		      "frame of %u bytes with %u + %u + %u around the body", len, hdrlen, iv, icv);
	}
}

void test_mic(unsigned long iters, u64 seed)
{
	struct t_rng r = { seed ? seed ^ 0x3c1c : 0xd1b54a32d192ed03ULL };

	test_mic_fixed();
	test_mic_random(iters, &r);
}
