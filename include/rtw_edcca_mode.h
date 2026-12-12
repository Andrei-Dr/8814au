/* SPDX-License-Identifier: GPL-2.0 */
#ifndef __RTW_EDCCA_MODE_H__
#define __RTW_EDCCA_MODE_H__

/*
 * The EDCCA mode in force for a setting of rtw_adaptivity_en, which phydm
 * reads as its mode and not as an on/off switch (the hook of
 * ODM_CMNINFO_ADAPTIVITY hands it the mode: hal/hal_dm.c).
 *
 * There is no setting that turns energy detection off. The normal mode
 * writes an energy threshold that tracks the gain (phydm_edcca_thre_calc()
 * runs every 2 s in both modes, and the threshold of R_0x8a4 makes the radio
 * defer on strong non-Wi-Fi energy either way); the ETSI mode is ETSI
 * adaptivity, whose threshold follows the ETSI formula instead. So:
 * - 0 (normal): the gain-tracking threshold, whatever the channel plan;
 * - 1 (ETSI): ETSI adaptivity, whatever the channel plan;
 * - 2 (auto): ETSI adaptivity while the channel plan in force is an ETSI
 *   one, normal otherwise;
 * - any other value: normal, as the driver runs it (the config message
 *   says INVALID).
 *
 * The value is recomputed from the setting and the plan in force before
 * every use (rtw_edcca_mode_sync()), so a plan change takes hold within one
 * tick. The rule itself keeps no state: the same pair of inputs answers the
 * same mode every time.
 */

/* The regulation an ETSI plan carries. The driver reads it from the plan
 * table (rtw_chplan_get_default_regd(), include/rtw_rf.h numbers the
 * regulations); this header fixes the value so that a host test can compile
 * the rule without the driver's headers. tools/edcca-mode-test fails when
 * the enum and this value part company. */
#ifndef TXPWR_LMT_ETSI
#define TXPWR_LMT_ETSI 3
#endif

#define RTW_EDCCA_MODE_NORMAL	0	/* the gain-tracking threshold: still defers on energy */
#define RTW_EDCCA_MODE_ETSI	1	/* ETSI adaptivity */
#define RTW_EDCCA_MODE_AUTO	2	/* ETSI adaptivity on an ETSI plan, normal elsewhere */

/* The mode phydm is to use for USER (the rtw_adaptivity_en setting) and the
 * regulation PLAN_REGD of the channel plan in force. */
static inline u8 rtw_edcca_mode_eff(u8 user, u8 plan_regd)
{
	if (user == RTW_EDCCA_MODE_AUTO)
		return plan_regd == TXPWR_LMT_ETSI ? RTW_EDCCA_MODE_ETSI : RTW_EDCCA_MODE_NORMAL;
	if (user == RTW_EDCCA_MODE_ETSI)
		return RTW_EDCCA_MODE_ETSI;
	return RTW_EDCCA_MODE_NORMAL;	/* 0, and every value outside the setting */
}

#endif /* __RTW_EDCCA_MODE_H__ */
