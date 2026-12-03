// SPDX-License-Identifier: GPL-2.0
/*
 * Firmware report (C2H) parsing from include/rtl8814a_rxparse.h: the header
 * with its per-ID minimum payload.
 *
 * Reports sit in heap buffers of their exact length. An accepted report is
 * read at the offsets its handler in the driver reads (fixed_reads), so a
 * minimum that is too small is a sanitizer report.
 */
#include "t.h"
#include "rtl8814a_rxparse.h"

/* the highest payload offset each handler reads without looking at the length, plus one */
static unsigned int fixed_reads(unsigned int id)
{
	switch (id) {
	case 0x04: return 6;	/* C2HTxRPTHandler_8814: MAC ID, TX ok, TX fail, initial rate */
	case 0x0c: return 4;	/* phydm_c2h_ra_report_handler: rate, MAC ID, state */
	case 0x0d: return 5;	/* C2HSPC_STAT_8814: retry count at 3..4 */
	case 0xfe: return 12;	/* phydm_fw_trace_handler_code */
	default: return 1;	/* ID-specific first byte at most */
	}
}

static void test_c2h_parse(struct t_rng *r)
{
	unsigned int id, len, i;
	u8 raw[320];

	for (id = 0; id < 256; id++) {
		for (len = 0; len <= 300; len++) {
			struct rtl8814a_c2h c;
			enum rtl8814a_c2h_res res, want;
			u8 *b;

			for (i = 0; i < len; i++)
				raw[i] = (u8)t_rand(r);
			raw[0] = (u8)id;
			b = t_exact(raw, len);
			memset(&c, 0x5a, sizeof(c));
			res = rtl8814a_c2h_parse(b, len, &c);
			want = (len < 3 || len > 256) ? RTL8814A_C2H_BAD_LEN
				: (len - 2 < fixed_reads(id)) ? RTL8814A_C2H_SHORT : RTL8814A_C2H_OK;
			CHECK(res == want, "C2H id 0x%02x len %u: result %d, want %d", id, len, res, want);
			if (res == RTL8814A_C2H_OK) {
				CHECK(c.id == id && c.seq == raw[1], "C2H id/seq");
				CHECK(c.payload == b + 2 && c.plen == len - 2, "C2H payload span");
				t_touch(c.payload, c.plen);
				t_touch(c.payload, fixed_reads(id));
			}
			t_exact_free(b, len);
		}
	}
}

void test_c2h(unsigned long fuzz_iters, u64 seed)
{
	struct t_rng r = { seed ? seed : 0x13198a2e03707344ULL };

	(void)fuzz_iters;
	test_c2h_parse(&r);
}
