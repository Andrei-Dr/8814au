/* SPDX-License-Identifier: GPL-2.0 */
/*
 * The initial gain written to make the baseband send its RF sections the
 * command to receive again (phy_rx_rearm_8814a()). Only a value that differs
 * from the one in the register does it, so this is never the value it is
 * given: two below, the step of the gain control, or two above where the
 * gain cannot go two below. The register field is 7 bits wide.
 *
 * In a header of its own so that the host test in tools/rx-rearm-test
 * compiles the rule the module is built from.
 */
#ifndef __RTW_RX_REARM_H__
#define __RTW_RX_REARM_H__

#define RTW_RX_REARM_IGI_MASK	0x7f
#define RTW_RX_REARM_IGI_STEP	2

static inline unsigned int rtw_rx_rearm_igi(unsigned int igi)
{
	igi &= RTW_RX_REARM_IGI_MASK;
	return igi >= RTW_RX_REARM_IGI_STEP ? igi - RTW_RX_REARM_IGI_STEP : igi + RTW_RX_REARM_IGI_STEP;
}

#endif /* __RTW_RX_REARM_H__ */
