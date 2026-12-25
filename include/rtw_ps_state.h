/* SPDX-License-Identifier: GPL-2.0 */
#ifndef __RTW_PS_STATE_H__
#define __RTW_PS_STATE_H__

/*
 * Whether power save can run on an interface: the answer of the ethtool -S
 * row power_save.
 *
 * `iw dev <if> get power_save` cannot say it. cfg80211 answers that read by
 * itself, from the last request the driver accepted, and the driver accepts
 * "on" in every build (cfg80211_rtw_set_power_mgmt()), so the read says what
 * was asked for. What the radio does with the request takes all four of:
 *
 * lps_built   the build has LPS (CONFIG_POWER_SAVING = y), the only power
 *             save a station's power save state drives: RTW_PS_LPS_BUILT
 * leisure_ps  the module was loaded with power save (rtw_power_mgnt other
 *             than 0): pwrctrl_priv.bLeisurePs, which the LPS entry tests
 * requested   power save is asked for on the interface: the state the
 *             handler recorded, which PS_RDY_CHECK() tests
 * station     the interface is a station: PS_RDY_CHECK() refuses every
 *             other role
 *
 * With all four the driver enters its low power state while the station is
 * linked to an AP and idle; that last part changes from second to second and
 * is not in the answer. Each input is a single word read as the LPS code
 * reads it, with no lock.
 */
#ifdef CONFIG_LPS
#define RTW_PS_LPS_BUILT 1
#else
#define RTW_PS_LPS_BUILT 0
#endif

static inline int rtw_ps_can_run(int lps_built, int leisure_ps, int requested, int station)
{
	return lps_built && leisure_ps && requested && station;
}

#endif /* __RTW_PS_STATE_H__ */
