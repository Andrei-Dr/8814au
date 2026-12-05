/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Which of the per-path powers of a PHY status are measurements. No driver
 * around it: tools/sta-info-test runs it on the build host.
 *
 * The OFDM part of the PHY status (OFDM, HT and VHT frames) reports the
 * power of each RX path in dBm. A CCK frame has one value only, the combined
 * one. A path that is switched off, or reports the bottom of the scale or
 * no attenuation at all, has measured nothing.
 *
 * Needs u8 and s8 from the includer.
 */
#ifndef __RTW_CHAIN_SIGNAL_H_
#define __RTW_CHAIN_SIGNAL_H_

#define RTW_CHAIN_SIGNAL_NUM	4
#define RTW_CHAIN_RATE_CCK_LAST	0x03	/* DESC_RATE11M */
#define RTW_CHAIN_SIGNAL_MIN	(-110)	/* this and below: nothing measured */

/*
 * rtw_chain_signal_pick - the paths of a PHY status that measured the frame
 * @rate: the frame's rate code (DESC_RATE*)
 * @rx_paths: bit i set if RX path i is on
 * @pwr: the PHY status's power per path, in dBm
 * @out: gets the power of each path that is in the result; the others are
 *       left as they were
 *
 * Returns the mask of paths with a measurement, 0 if there is none.
 */
static inline u8 rtw_chain_signal_pick(u8 rate, u8 rx_paths, const s8 *pwr,
				       s8 *out)
{
	u8 mask = 0;
	u8 i;

	if (rate <= RTW_CHAIN_RATE_CCK_LAST)
		return 0;

	for (i = 0; i < RTW_CHAIN_SIGNAL_NUM; i++) {
		if (!(rx_paths & (1u << i))
		    || pwr[i] <= RTW_CHAIN_SIGNAL_MIN || pwr[i] >= 0)
			continue;
		mask |= 1u << i;
		out[i] = pwr[i];
	}

	return mask;
}

#endif /* __RTW_CHAIN_SIGNAL_H_ */
