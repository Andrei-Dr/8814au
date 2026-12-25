/* SPDX-License-Identifier: GPL-2.0 */
/*
 * The looks at the AP's high queue after a group release
 * (rtw_chk_hi_queue_hdl()): a look that finds the hardware's queue still
 * holding frames asks for the next one. No driver around it:
 * tools/hiq-chk-test runs it on the build host.
 *
 * One chain of looks runs at a time: a group release that comes while a
 * look is queued or running starts none, since that look sees the frames
 * the release queued. A chain ends only on an empty queue (and when its
 * look cannot run): there is no count after which it gives up. Each next
 * look waits RTW_HIQ_CHK_WAIT_US first, in the command thread with no lock
 * held, then goes to the tail of the command queue: a chain of control
 * reads at bus speed until the hardware sent the queue is one read every
 * few milliseconds, and a command queued meanwhile waits at most one wait
 * and one read more than it did.
 *
 * Needs ATOMIC_T, ATOMIC_INC_UNLESS() and ATOMIC_SET() from the includer.
 */
#ifndef __RTW_HIQ_CHK_H_
#define __RTW_HIQ_CHK_H_

/* the wait ahead of each next look: an hrtimer sleep (rtw_usleep_os()), not jiffies */
#define RTW_HIQ_CHK_WAIT_US	5000

/*
 * rtw_hiq_chk_claim - start a chain of looks
 * @pending: the adapter's count of looks queued or running (0 or 1)
 *
 * True when no look was queued or running: the caller queues the first
 * look and the chain holds the claim until it ends. False when one is: the
 * caller queues none.
 */
static inline bool rtw_hiq_chk_claim(ATOMIC_T *pending)
{
	return ATOMIC_INC_UNLESS(pending, 1);
}

/*
 * rtw_hiq_chk_release - the chain ended: its last look ran or was dropped,
 * or could not be queued. Setting, not counting down, so a way out that
 * lets go twice leaves one claim possible, never two.
 */
static inline void rtw_hiq_chk_release(ATOMIC_T *pending)
{
	ATOMIC_SET(pending, 0);
}

#endif /* __RTW_HIQ_CHK_H_ */
