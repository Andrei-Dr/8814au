// SPDX-License-Identifier: GPL-2.0
/*
 * The aggregate parser reads the RX descriptor with shifts and masks of its
 * own. The vendor driver's field macros (include/rtl8814a_recv.h) are the
 * definition of that layout the rest of the driver still uses: for random
 * descriptors both must read the same values.
 */
#include "t.h"

/* what basic_types.h gives the vendor macros: a field of a little-endian 32-bit word */
#define LE_BITS_TO_4BYTE(p, off, len) \
	((((u32)((const u8 *)(p))[0] | ((u32)((const u8 *)(p))[1] << 8) | \
	   ((u32)((const u8 *)(p))[2] << 16) | ((u32)((const u8 *)(p))[3] << 24)) >> (off)) & \
	 (0xffffffffu >> (32 - (len))))

struct rx_pkt_attrib;
#include "rtl8814a_recv.h"

void test_desc(unsigned long iters, u64 seed)
{
	struct t_rng r = { seed ? seed : 0xa4093822299f31d0ULL };
	/* room for the largest packet any descriptor can announce */
	static u8 buf[24 + 120 + 3 + 16383 + 8];
	struct rtl8814a_rx_agg agg;
	struct rtl8814a_rx_pkt pkt;
	enum rtl8814a_rx_res res;
	/* frames by PHY status and shift: the counter of a debug build against the vendor macros */
	struct rtl8814a_rx_physt_stat st = { 0, 0, 0 }, want = { 0, 0, 0 };
	unsigned long n;
	unsigned int i;

	for (n = 0; n < iters; n++) {
		for (i = 0; i < 24; i++)
			buf[i] = (u8)t_rand(&r);
		/* half of them plausible enough to be handed on, so that the lengths are compared too */
		if (n & 1) {
			buf[0] = (u8)(14 + t_below(&r, 200));
			buf[1] &= 0xc0;
			buf[2] = (u8)((buf[2] & 0xf0) | (t_below(&r, 2) ? 4 : 0));
			buf[12] = (u8)((buf[12] & 0x80) | t_below(&r, 0x54));
		}
		rtl8814a_rx_agg_init(&agg, buf, sizeof(buf), 4, 1, 1);
		res = rtl8814a_rx_agg_next(&agg, &pkt);
		CHECK(res != RTL8814A_RX_END, "a full buffer ended the walk");
		CHECK(pkt.crc_err == GET_RX_STATUS_DESC_CRC32_8814A(buf), "CRC32 bit");
		CHECK(pkt.icv_err == GET_RX_STATUS_DESC_ICV_8814A(buf), "ICV bit");
		CHECK(pkt.drvinfo_sz == GET_RX_STATUS_DESC_DRVINFO_SIZE_8814A(buf) * 8, "driver-info size");
		CHECK(pkt.shift_sz == GET_RX_STATUS_DESC_SHIFT_8814A(buf), "shift");
		CHECK(pkt.is_c2h == GET_RX_STATUS_C2H_8814A(buf), "report bit");
		CHECK(pkt.rate == GET_RX_STATUS_DESC_RX_RATE_8814A(buf), "rate");
		if (res == RTL8814A_RX_FRAME || res == RTL8814A_RX_C2H) {
			/* monitor configuration: the FCS is kept, the length is the field */
			CHECK(pkt.len == GET_RX_STATUS_DESC_PKT_LEN_8814A(buf), "packet length %u, field %u",
				pkt.len, (unsigned int)GET_RX_STATUS_DESC_PKT_LEN_8814A(buf));
			CHECK(pkt.data == buf + 24 + GET_RX_STATUS_DESC_DRVINFO_SIZE_8814A(buf) * 8
				+ GET_RX_STATUS_DESC_SHIFT_8814A(buf), "payload offset");
			if (res == RTL8814A_RX_FRAME)
				CHECK(!!pkt.phy_status == GET_RX_STATUS_DESC_PHY_STATUS_8814A(buf), "PHY status bit");
		}
		if (res == RTL8814A_RX_FRAME) {
			u32 physt = GET_RX_STATUS_DESC_PHY_STATUS_8814A(buf);
			u32 shift = GET_RX_STATUS_DESC_SHIFT_8814A(buf) != 0;

			rtl8814a_rx_physt_count(&st, &pkt);
			want.physt += physt;
			want.shift += shift;
			want.physt_shift += physt && shift;
			CHECK(st.physt == want.physt, "frames with a PHY status: %u counted, %u in the descriptors",
				st.physt, want.physt);
			CHECK(st.shift == want.shift, "frames with a shift: %u counted, %u in the descriptors",
				st.shift, want.shift);
			CHECK(st.physt_shift == want.physt_shift, "frames with both: %u counted, %u in the descriptors",
				st.physt_shift, want.physt_shift);
		}
		if (res == RTL8814A_RX_BAD_CHAIN)
			CHECK(GET_RX_STATUS_DESC_PKT_LEN_8814A(buf) == 0, "chain broken with a length of %u in a full buffer",
				(unsigned int)GET_RX_STATUS_DESC_PKT_LEN_8814A(buf));
	}
}
