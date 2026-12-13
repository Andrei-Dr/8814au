/* SPDX-License-Identifier: GPL-2.0 */
#ifndef __RTW_EDCCA_MODE_H__
#define __RTW_EDCCA_MODE_H__

/*
 * The EDCCA mode in force for a setting of rtw_adaptivity_en, which phydm
 * reads as its mode and not as an on/off switch (the hook of
 * ODM_CMNINFO_ADAPTIVITY hands it the mode: hal/hal_dm.c).
 *
 * No value of rtw_adaptivity_en turns energy detection off (a hold of
 * rtw_phydm_hold, edcca=7f:7f, stops the deferral on energy; preamble
 * carrier sense defers either way). The normal mode
 * writes an energy threshold that tracks the gain (phydm_edcca_thre_calc()
 * runs every 2 s in both modes, and the threshold of R_0x8a4 makes the radio
 * defer on strong non-Wi-Fi energy either way); the ETSI mode is ETSI
 * adaptivity, whose threshold follows the ETSI formula instead. So:
 * - 0 (normal): the gain-tracking threshold, whatever the channel plan;
 * - 1 (ETSI): ETSI adaptivity, whatever the channel plan;
 * - 2 (auto): ETSI adaptivity while the channel plan in force is an ETSI
 *   one, normal otherwise;
 * - any other value at load: normal, as the driver runs it (the config
 *   message says INVALID); written at runtime it is ignored, and the
 *   setting stays what it was, also for an adapter that loads later (a
 *   second device): loadparam() starts it with the setting the module
 *   last took (rtw_edcca_user_kept).
 *
 * The setting is the module parameter, which can be written while the module
 * runs: every use takes it (rtw_edcca_user_take()) and recomputes the mode
 * from it and the plan in force (rtw_edcca_mode_sync()), so a write and a
 * plan change take hold within one tick. The rule itself keeps no state: the
 * same pair of inputs answers the same mode every time.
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
#define RTW_EDCCA_REGD_ETSI 3

#define RTW_EDCCA_MODE_NORMAL	0	/* the gain-tracking threshold: still defers on energy */
#define RTW_EDCCA_MODE_ETSI	1	/* ETSI adaptivity */
#define RTW_EDCCA_MODE_AUTO	2	/* ETSI adaptivity on an ETSI plan, normal elsewhere */
#define RTW_EDCCA_MODE_INVALID	0xff	/* a value outside the setting, as loaded: runs as normal */

/*
 * The setting as the module parameter holds it: an unsigned int that a write
 * can set to anything, so it is checked as the wide value it is and narrowed
 * only after (257 is not 1).
 */
static inline int rtw_edcca_user_valid(unsigned int live)
{
	return live <= RTW_EDCCA_MODE_AUTO;
}

/* The setting stored at load, when there is none to keep: a value outside
 * the three is stored as the one value that stands for all of them. */
static inline u8 rtw_edcca_user_load(unsigned int param)
{
	return rtw_edcca_user_valid(param) ? (u8)param : RTW_EDCCA_MODE_INVALID;
}

/* The setting a tick runs with: what the parameter holds now (LIVE) when
 * that is one of the three, the setting it already had (KEPT) otherwise. */
static inline u8 rtw_edcca_user_take(u8 kept, unsigned int live)
{
	return rtw_edcca_user_valid(live) ? (u8)live : kept;
}

/* The mode phydm is to use for USER (the rtw_adaptivity_en setting) and the
 * regulation PLAN_REGD of the channel plan in force. */
static inline u8 rtw_edcca_mode_eff(u8 user, u8 plan_regd)
{
	if (user == RTW_EDCCA_MODE_AUTO)
		return plan_regd == RTW_EDCCA_REGD_ETSI ? RTW_EDCCA_MODE_ETSI : RTW_EDCCA_MODE_NORMAL;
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
