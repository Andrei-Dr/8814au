// SPDX-License-Identifier: GPL-2.0
/*
 * Every header the monitor-mode radiotap builder (include/rtw_rx_radiotap.h)
 * can emit, one JSON line each: the header as hex and the values that went
 * in. A radiotap reader outside this directory checks itself against these
 * lines (make rtap-vectors): the builder is the oracle, its output is never
 * stored.
 *
 * The loops cover the builder's whole input domain: every rate code up to
 * three past the last VHT one, no PHY status and each bandwidth, A-MPDU or
 * not, every chain mask, signal known or not. "driver_test" is 1 for the
 * inputs test_rtap.c also runs (chains only with a PHY status and never for
 * CCK, a signal only with a PHY status) and 0 for the rest. Flags, channel,
 * signal values and the A-MPDU reference change from line to line and
 * differ from field to field, so that a reader which takes a value from the
 * wrong byte cannot agree by accident.
 */
#include <stdio.h>
#include "rtw_rx_radiotap.h"

int main(void)
{
	/* the flag bits the driver sets: WEP 0x04, FRAG 0x08, FCS 0x10, BADFCS 0x40 */
	static const u8 flag_set[8] = { 0x00, 0x10, 0x50, 0x14, 0x18, 0x1c, 0x04, 0x58 };
	static const u16 freq_set[6] = { 2412, 2437, 2484, 5180, 5500, 5825 };
	struct rtw_rx_rtap in;
	unsigned int rate, bwk, ampdu, mask, sig, i, len, n = 0;
	u8 buf[RTW_RX_RTAP_MAX_LEN];

	for (rate = 0; rate <= RTW_RTAP_RATE_VHT_LAST + 3; rate++) {
		for (bwk = 0; bwk < 5; bwk++) {	/* no PHY status, then 20/40/80/160 */
			for (ampdu = 0; ampdu < 2; ampdu++) {
				for (mask = 0; mask < 16; mask++) {
					for (sig = 0; sig < 2; sig++, n++) {
						int tested = !(mask && (!bwk || rate <= RTW_RTAP_RATE_CCK_LAST)) && !(!bwk && sig);

						memset(&in, 0, sizeof(in));
						in.rate = (u8)rate;
						in.have_bw = bwk > 0;
						in.bw = bwk ? (u8)(bwk - 1) : 0;
						in.in_ampdu = (u8)ampdu;
						in.ampdu_ref = 0x9e3779b9u * (n + 1);
						in.chain_mask = (u8)mask;
						for (i = 0; i < RTW_RX_RTAP_CHAINS; i++)
							in.chain_signal[i] = (s8)-(int)(30 + ((n + 13 * i) * (2 * i + 3)) % 67);
						in.have_signal = (u8)sig;
						in.signal = (s8)-(int)(20 + n % 77);
						in.flags = flag_set[n % 8];
						in.chan_freq = freq_set[(n / 8) % 6];
						in.chan_band = in.chan_freq >= 5000 ? RTW_RTAP_CHAN_5GHZ : RTW_RTAP_CHAN_2GHZ;

						len = rtw_rx_rtap_build(&in, buf);
						if (len > RTW_RX_RTAP_MAX_LEN) {
							fprintf(stderr, "rtap_vectors: header of %u bytes at rate 0x%02x\n", len, rate);
							return 1;
						}
						printf("{\"hex\":\"");
						for (i = 0; i < len; i++)
							printf("%02x", buf[i]);
						printf("\",\"rate\":%u,\"have_bw\":%u,\"bw\":%u,\"have_signal\":%u,\"signal\":%d,"
							"\"in_ampdu\":%u,\"ampdu_ref\":%u,\"chain_mask\":%u,\"chain_signal\":[%d,%d,%d,%d],"
							"\"flags\":%u,\"chan_freq\":%u,\"chan_band\":%u,\"driver_test\":%d}\n",
							rate, in.have_bw, in.bw, in.have_signal, in.signal, in.in_ampdu,
							(unsigned int)in.ampdu_ref, in.chain_mask, in.chain_signal[0], in.chain_signal[1],
							in.chain_signal[2], in.chain_signal[3], in.flags, in.chan_freq, in.chan_band,
							tested);
					}
				}
			}
		}
	}
	return 0;
}
