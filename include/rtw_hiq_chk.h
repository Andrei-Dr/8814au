/* SPDX-License-Identifier: GPL-2.0 */
/*
 * The looks at the AP's high queue after a group release
 * (rtw_chk_hi_queue_hdl()): a look that finds the hardware's queue still
 * holding frames asks for the next one. No driver around it:
 * tools/hiq-chk-test runs it on the build host.
 *
 * Needs ATOMIC_T, ATOMIC_INC_UNLESS() and ATOMIC_SET() from the includer.
 */
#ifndef __RTW_HIQ_CHK_H_
#define __RTW_HIQ_CHK_H_

/* the stub of today's policy: the next look is queued at once */
#define RTW_HIQ_CHK_WAIT_US	0

/*
 * rtw_hiq_chk_claim - start a chain of looks
 * @pending: the adapter's count of looks queued or running
 *
 * The stub: every start is a chain of its own.
 */
static inline bool rtw_hiq_chk_claim(ATOMIC_T *pending)
{
	(void)pending;
	return true;
}

/* rtw_hiq_chk_release - the chain ended: the stub keeps no count */
static inline void rtw_hiq_chk_release(ATOMIC_T *pending)
{
	(void)pending;
}

#endif /* __RTW_HIQ_CHK_H_ */
