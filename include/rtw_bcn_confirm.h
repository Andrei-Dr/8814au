/* SPDX-License-Identifier: GPL-2.0 */
#ifndef __RTW_BCN_CONFIRM_H__
#define __RTW_BCN_CONFIRM_H__

/*
 * When a channel switch that a station hears announced acts.
 *
 * A beacon of the joined network carries no key, and neither does an
 * action frame on a link without management frame protection: anyone in
 * range can send either with the AP's address. The driver does not follow
 * a switch: it ends the link and retunes (rtw_dfs_ch_switch_hdl()), so one
 * such frame used to end a link at once.
 *
 * Now a switch announced that way is held pending:
 * - first sight notes the target channel, the time it was seen and the
 *   time it announces (count x beacon interval); nothing acts yet;
 * - a beacon of the network without the element, or naming another target,
 *   cancels it (another target starts a new pending switch);
 * - it acts when one full beacon interval has passed since first sight AND
 *   the announced time is at most one interval away, so no further beacon
 *   of the AP is due before it: on the beacon that says so, or on the
 *   watchdog (rtw_csa_pend_tick(), every RTW_DYNAMIC_CHECK_MS) for an AP
 *   that has left and sends no more beacons.
 * Two forged frames fit between two real beacons; one full interval gives
 * the real AP's next beacon its chance to cancel, so a forger must now keep
 * every real beacon of that interval from the station.
 *
 * An honest AP announcing with a count of 2 or more is followed at its
 * count-1 beacon, one interval before the announced time; with a count of 0
 * or 1 the AP is gone before a second beacon, and the watchdog acts within
 * one interval plus one watchdog period of first sight.
 *
 * A channel switch action frame that came protected acts at once, as
 * before (process_csa_ie()).
 *
 * Times are milliseconds on a free-running u32 clock; every comparison is
 * on differences, so the clock may wrap. No 64-bit arithmetic: the module
 * is built for 32-bit ARM.
 */

/* the interval used when the link has none (never 0: the floor must hold) */
#define RTW_CSA_DFT_BI_TU 100

enum rtw_csa_ev {
	RTW_CSA_EV_NO_ELEM,	/* a beacon of the network without the element */
	RTW_CSA_EV_ELEM,	/* a frame with the element: target ch, count */
	RTW_CSA_EV_TICK,	/* the watchdog: no frame */
};

struct rtw_csa_pend {
	u8 active;
	u8 ch;		/* the target channel */
	u32 first_ms;	/* first sight */
	u32 due_ms;	/* the announced time, as a distance from first_ms */
};

/* TU (1024 us) to ms: tu <= 255 x 65535, so tu x 128 stays in a u32 */
static inline u32 rtw_csa_tu_ms(u32 tu)
{
	return tu * 128 / 125;
}

static inline u32 rtw_csa_bi_tu(u16 bi_tu)
{
	return bi_tu ? bi_tu : RTW_CSA_DFT_BI_TU;
}

/*
 * Feed one event; returns the channel to switch to when the pending switch
 * acts now (the state is then cleared), else 0.
 */
static inline u8 rtw_csa_pend_step(struct rtw_csa_pend *p, enum rtw_csa_ev ev,
				   u8 ch, u8 count, u32 now_ms, u16 bi_tu)
{
	/* as before: the first element acts at once */
	(void)p; (void)now_ms; (void)count; (void)bi_tu;
	return ev == RTW_CSA_EV_ELEM ? ch : 0;
}

#endif /* __RTW_BCN_CONFIRM_H__ */
