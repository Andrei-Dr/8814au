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

/*
 * The verdict once the MIC is computed (rtw_rx_tkip_mic_verdict()): a frame
 * whose association is over is dropped and never reported, whatever its MIC
 * says; so is a frame whose key is not in place; a wrong MIC is reported
 * only for a frame the MAC decrypted under the key in use.
 */
static void test_mic_verdict(void)
{
	/* sessions: odd while the entry is a station's, even while it is free */
	static const u32 sess[] = { 0, 1, 2, 3, 5, 0x7fffffff, 0x80000000u, 0xfffffffdu, 0xfffffffeu, 0xffffffffu };
	unsigned int a, b, ok, key, dec, cur;

	for (a = 0; a < sizeof(sess) / sizeof(sess[0]); a++)
		for (b = 0; b < sizeof(sess) / sizeof(sess[0]); b++)
			for (ok = 0; ok < 2; ok++)
				for (key = 0; key < 2; key++)
					for (dec = 0; dec < 2; dec++)
						for (cur = 0; cur < 2; cur++) {
							u32 now = sess[a], then = sess[b];
							enum rtw_rx_mic_verdict v = rtw_rx_tkip_mic_verdict(ok, now, then, key, dec, cur);
							enum rtw_rx_mic_verdict want;

							if (now != then || !(then & 1))
								want = RTW_RX_MIC_GONE;
							else if (!key)
								want = RTW_RX_MIC_BAD;
							else if (ok)
								want = RTW_RX_MIC_TAKE;
							else
								want = dec && cur ? RTW_RX_MIC_REPORT : RTW_RX_MIC_BAD;
							CHECK(v == want, "session %#x then %#x, MIC %s, key in place %u, decrypted %u, key in use %u: verdict %d, not %d",
							      now, then, ok ? "right" : "wrong", key, dec, cur, v, want);
						}

	/* the cases the RX path meets */
	CHECK(rtw_rx_tkip_mic_verdict(1, 3, 3, 1, 1, 1) == RTW_RX_MIC_TAKE, "a right MIC in its association refused");
	CHECK(rtw_rx_tkip_mic_verdict(0, 3, 3, 1, 1, 1) == RTW_RX_MIC_REPORT, "a wrong MIC in its association not reported");
	CHECK(rtw_rx_tkip_mic_verdict(0, 4, 3, 1, 1, 1) == RTW_RX_MIC_GONE, "a MIC failure reported for a station that left");
	CHECK(rtw_rx_tkip_mic_verdict(0, 5, 3, 1, 1, 1) == RTW_RX_MIC_GONE,
	      "a MIC failure reported for an entry handed out again, or a station that associated again");
	CHECK(rtw_rx_tkip_mic_verdict(1, 5, 3, 1, 1, 1) == RTW_RX_MIC_GONE, "a frame of an association that is over taken");
	CHECK(rtw_rx_tkip_mic_verdict(1, 0, 0, 1, 1, 1) == RTW_RX_MIC_GONE, "a frame bound to a free entry taken");
	CHECK(rtw_rx_tkip_mic_verdict(0, 3, 3, 1, 0, 1) == RTW_RX_MIC_BAD, "a MIC failure reported for a frame the MAC left encrypted");
	CHECK(rtw_rx_tkip_mic_verdict(0, 3, 3, 1, 1, 0) == RTW_RX_MIC_BAD, "a MIC failure reported under a group key index not in use");
	/* joined again in place, before the handshake's key: the MAC decrypted a frame with the key of before */
	CHECK(rtw_rx_tkip_mic_verdict(0, 5, 5, 0, 1, 1) == RTW_RX_MIC_BAD,
	      "a MIC failure reported for a frame checked with a pairwise key that is not in place");
	CHECK(rtw_rx_tkip_mic_verdict(1, 5, 5, 0, 1, 1) == RTW_RX_MIC_BAD,
	      "a frame taken by a MIC computed with a pairwise key that is not in place");
}

void test_mic(unsigned long iters, u64 seed)
{
	struct t_rng r = { seed ? seed ^ 0x3c1c : 0xd1b54a32d192ed03ULL };

	test_mic_fixed();
	test_mic_verdict();
	test_mic_random(iters, &r);
}
