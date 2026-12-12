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
 *
 * A change of the mode moves the radio too. phydm applies the state of ETSI
 * adaptivity at its own init only, so entering the mode at runtime applies
 * what booting in it applies, and leaving it undoes that: the same mode
 * gives the same radio whatever order it came in (rtw_edcca_mode_transition()).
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

/*
 * What a change of the mode in force means for the radio. ETSI adaptivity
 * runs with the EDCCA forgetting factor of phydm's choice: phydm clears the
 * bits of R_0x8a0 for it, and only at its own init. So crossing into the
 * mode must apply that and crossing out must undo it. A value outside the
 * two modes reads as not-ETSI, the way the driver runs any value outside
 * the setting; a change that stays on one side of the line applies nothing.
 * The rule keeps no state: the same pair answers the same thing every time.
 */
#define RTW_EDCCA_ADAPT_NONE	0	/* the mode did not cross ETSI: nothing to apply */
#define RTW_EDCCA_ADAPT_ENTER	1	/* into ETSI adaptivity: apply what booting in it applies */
#define RTW_EDCCA_ADAPT_LEAVE	2	/* out of it: undo what entering applied */

static inline int rtw_edcca_mode_transition(u8 old_eff, u8 new_eff)
{
	if (new_eff == RTW_EDCCA_MODE_ETSI) {
		if (old_eff == RTW_EDCCA_MODE_ETSI)
			return RTW_EDCCA_ADAPT_NONE;
		return RTW_EDCCA_ADAPT_ENTER;
	}
	if (old_eff == RTW_EDCCA_MODE_ETSI)
		return RTW_EDCCA_ADAPT_LEAVE;
	return RTW_EDCCA_ADAPT_NONE;
}

/*
 * R_0x8a0[1:0], the EDCCA forgetting-factor bits, as the 8814A comes up:
 * the BB phy_reg table writes R_0x8a0 0x00000013 unconditionally
 * (hal/phydm/rtl8814a/halhwimg8814a_bb.c), ahead of phydm's init, which
 * clears the bits for ETSI adaptivity and never touches them again.
 * Leaving the mode restores this; tools/edcca-mode-test fails when the
 * table stops writing that row.
 */
#define RTW_EDCCA_8A0_FORGET_POWER_ON	0x3

#endif /* __RTW_EDCCA_MODE_H__ */
