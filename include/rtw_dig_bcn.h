/* SPDX-License-Identifier: GPL-2.0 */
/*
 * When the gain control (DIG) takes the link for one that is losing beacons.
 *
 * DIG counts the beacons of our access point per watchdog period. With too
 * few of them, and few false alarms, it drops the initial gain to its floor
 * so that the receiver gets its full sensitivity back (phydm_get_new_igi()).
 * "Too few" used to be a fixed 5, a quarter of the beacons a period holds at
 * the usual interval of 100 TU, whatever interval the access point uses. This
 * file states it as a share of the beacons that are due.
 *
 * No driver or kernel API, so that tools/dig-bcn-test can compile it.
 */
#ifndef __RTW_DIG_BCN_H__
#define __RTW_DIG_BCN_H__

/*
 * The watchdog period is 2 s (PHYDM_WATCH_DOG_PERIOD) and a time unit is
 * 1.024 ms: a period holds 1953.125 TU = 15625 / 8 TU.
 */
#define RTW_DIG_WD_TU_NUM	15625
#define RTW_DIG_WD_TU_DEN	8

/*
 * The share of the due beacons below which the link is losing them, in
 * percent: the default of the rtw_dig_bcn_loss_pct module parameter.
 */
#define RTW_DIG_BCN_LOSS_PCT	25
/* the count that share comes to at 100 TU; used while the interval is unknown */
#define RTW_DIG_BCN_LOSS_TH	5

/*
 * The beacon count of one watchdog period below which the link is losing
 * beacons: pct percent of the beacons due at an interval of bcn_interval TU,
 * rounded up. 0 means the rule is off: pct is 0, or fewer than two beacons
 * are due per period (an interval above 976 TU), where a count says nothing.
 */
static inline u8 rtw_dig_bcn_loss_th(u16 bcn_interval, int pct)
{
	u32 num, den, th;

	if (pct <= 0)
		return 0;
	if (pct > 100)
		pct = 100;
	if (!bcn_interval)
		return RTW_DIG_BCN_LOSS_TH;
	if ((u32)bcn_interval * RTW_DIG_WD_TU_DEN * 2 > RTW_DIG_WD_TU_NUM)
		return 0;

	num = RTW_DIG_WD_TU_NUM * (u32)pct;
	den = (u32)bcn_interval * RTW_DIG_WD_TU_DEN * 100;
	th = (num + den - 1) / den;

	return th > 255 ? 255 : (u8)th;
}

#endif /* __RTW_DIG_BCN_H__ */
