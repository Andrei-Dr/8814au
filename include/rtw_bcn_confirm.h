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
 * - it acts when more than one full beacon interval has passed since first
 *   sight, as the clock can tell it (rtw_csa_floor_ms()), AND the announced
 *   time is at most one interval away (plus one clock step), so no further
 *   beacon of the AP is due before it: on the beacon that says so, or on the
 *   watchdog (rtw_csa_pend_tick(), every RTW_DYNAMIC_CHECK_MS) for an AP
 *   that has left and sends no more beacons.
 * Two forged frames fit between two real beacons; a wait longer than one
 * whole interval holds a real beacon of the AP between them, which cancels,
 * so a forger must now keep every real beacon of that wait from the station.
 * The clock is jiffies: a difference read on it may be one step longer than
 * the time that passed, and the interval in ms is rounded, so the floor is
 * the interval rounded up plus the coarsest step (HZ 100: 10 ms).
 *
 * An honest AP announcing with a count of 3 or more is followed at its
 * count-1 beacon, one interval before the announced time. With a count of
 * 2 that beacon comes one interval after first sight, under the floor;
 * with a count of 0 or 1 the AP is gone before a second beacon. The
 * watchdog then acts within the floor plus one watchdog period of first
 * sight.
 *
 * An element in mode 1 asks for silence: from first sight the data frames
 * sent on the radio, by every interface on it, are held
 * (rtw_xmit_radio_held()) until the switch acts or the
 * pending state ends (rtw_csa_pend_event()). That is the residual no
 * receiver can remove without beacon protection: a forged mode-1 element
 * holds the radio's data frames until the next beacon of the network without
 * it; when every real beacon of the wait is missed, until the switch acts,
 * at most count - 1 intervals (the floor, a little over one interval, for a
 * count of 0 to 2) after first sight plus one watchdog period: 254
 * intervals plus 2 s at a count of 255.
 *
 * A channel switch action frame that came protected from the link's AP acts
 * at once, as before (process_csa_ie()).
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
	u8 quiet;	/* an element for this target asked for silence (mode 1), on a channel the plan has */
	u8 held;	/* the channel whose transmission hold (rfctl->csa_ch) is this switch's; 0: none */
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
 * The coarsest step of the clock the times come from (jiffies at HZ 100): a
 * difference read on it may be up to one step longer than the time that
 * passed. A kernel built with a slower tick is refused here, so the claim
 * holds for every build.
 */
#define RTW_CSA_CLOCK_STEP_MS 10
#ifdef __KERNEL__
#include <linux/param.h>
#if HZ < 100
#error "RTW_CSA_CLOCK_STEP_MS is the tick of HZ 100: a slower tick breaks the floor of a pending switch"
#endif
#endif

/*
 * The least wait from first sight to acting: the interval in ms rounded up,
 * plus one clock step, so a wait the clock reads as this long really is
 * longer than one whole interval.
 */
static inline u32 rtw_csa_floor_ms(u16 bi_tu)
{
	return (rtw_csa_bi_tu(bi_tu) * 128 + 124) / 125 + RTW_CSA_CLOCK_STEP_MS;
}

/*
 * Feed one event; returns the channel to switch to when the pending switch
 * acts now (the state is then cleared), else 0.
 */
static inline u8 rtw_csa_pend_step(struct rtw_csa_pend *p, enum rtw_csa_ev ev,
				   u8 ch, u8 count, u32 now_ms, u16 bi_tu)
{
	u32 bi_ms = rtw_csa_tu_ms(rtw_csa_bi_tu(bi_tu));
	u32 elapsed, left;
	u8 act;

	/* an element naming no channel announces nothing */
	if (ev == RTW_CSA_EV_ELEM && !ch)
		ev = RTW_CSA_EV_NO_ELEM;

	if (ev == RTW_CSA_EV_NO_ELEM) {
		p->active = 0;
		p->quiet = 0;
		return 0;
	}

	if (ev == RTW_CSA_EV_ELEM) {
		u32 due = rtw_csa_tu_ms((u32)count * rtw_csa_bi_tu(bi_tu));

		if (!p->active || p->ch != ch) {
			p->active = 1;
			p->ch = ch;
			p->quiet = 0;
			p->first_ms = now_ms;
			p->due_ms = due;
			return 0;
		}
		/* the same switch again: the earlier of the two announced times */
		elapsed = now_ms - p->first_ms;
		if (elapsed < p->due_ms && due < p->due_ms - elapsed)
			p->due_ms = elapsed + due;
	}

	if (!p->active)
		return 0;

	elapsed = now_ms - p->first_ms;
	if (elapsed < rtw_csa_floor_ms(bi_tu))
		return 0;
	left = elapsed < p->due_ms ? p->due_ms - elapsed : 0;
	if (left > bi_ms + RTW_CSA_CLOCK_STEP_MS)
		return 0;

	act = p->ch;
	p->active = 0;
	p->quiet = 0;
	return act;
}

/*
 * What the driver does with its transmission hold after an event. The hold
 * is the one a switch on its way already sets (rfctl->csa_ch, which
 * rtw_xmit_radio_held() reads): an element in mode 1 asks the station to
 * send nothing of its own until the switch, so from first sight the pending
 * switch holds transmission for its target, when the plan in force has that
 * channel, and lets it go on every way out of the pending state: a cancel
 * (here), the switch acting (the hold goes with the switch, whose end clears
 * it), and a reset (rtw_csa_pend_reset()).
 */
struct rtw_csa_hold_op {
	u8 release;	/* let go of the hold set for this channel, if it is still the one set */
	u8 take;	/* set the hold for this channel, if no hold is set */
	u8 act;		/* switch to this channel now */
	u8 act_owned;	/* the hold set for act is this switch's: it goes with the switch */
};

static inline struct rtw_csa_hold_op rtw_csa_pend_event(struct rtw_csa_pend *p, enum rtw_csa_ev ev,
		u8 ch, u8 count, u8 mode, u8 plan_has, u32 now_ms, u16 bi_tu)
{
	struct rtw_csa_hold_op op = {0, 0, 0, 0};
	u8 held = p->held;
	u8 want;

	op.act = rtw_csa_pend_step(p, ev, ch, count, now_ms, bi_tu);
	if (ev == RTW_CSA_EV_ELEM && p->active && p->ch == ch && mode == 1 && plan_has)
		p->quiet = 1;
	want = (!op.act && p->active && p->quiet) ? p->ch : 0;

	if (op.act && held == op.act) {
		op.act_owned = held;
		held = 0;
	} else if (held && held != want) {
		op.release = held;
		held = 0;
	}
	if (want && want != held) {
		op.take = want;
		held = want;
	}
	p->held = held;
	return op;
}

/* the hold could not be set (another switch holds already): it is not this switch's */
static inline void rtw_csa_pend_take_failed(struct rtw_csa_pend *p, u8 ch)
{
	if (p->held == ch)
		p->held = 0;
}

/*
 * The pending switch ends without acting: a join, the link lost, the
 * interface down, or a protected announcement acting instead. Returns the
 * channel whose hold is this switch's (to let go of, or to hand to the
 * protected switch), 0 for none.
 */
static inline u8 rtw_csa_pend_reset(struct rtw_csa_pend *p)
{
	u8 held = p->held;

	p->active = 0;
	p->ch = 0;
	p->quiet = 0;
	p->held = 0;
	return held;
}

/*
 * A beacon of the link's AP on the link's own primary channel, with its
 * secondary channel on the other side from the one the link runs on (not
 * grouped: rtw_is_chbw_grouped()): the AP moved its secondary, or a sender
 * with no key says so. The link ends then, as it did at once before, but by
 * the confirm rule of a switch: only when such beacons span more than one
 * full beacon interval (rtw_csa_floor_ms()) with none on the link's setting
 * between them, so the real AP's
 * next beacon cancels a forged one. @changed: this beacon is such a beacon.
 * Returns 1 when the link is to end now (the state is then cleared), else 0.
 */
struct rtw_bcn_chbw_pend {
	u8 active;
	u32 first_ms;	/* first sight of the other side */
};

static inline u8 rtw_bcn_chbw_step(struct rtw_bcn_chbw_pend *p, u8 changed, u32 now_ms, u16 bi_tu)
{
	if (!changed) {
		p->active = 0;
		return 0;
	}
	if (!p->active) {
		p->active = 1;
		p->first_ms = now_ms;
		return 0;
	}
	if (now_ms - p->first_ms < rtw_csa_floor_ms(bi_tu))
		return 0;
	p->active = 0;
	return 1;
}

#endif /* __RTW_BCN_CONFIRM_H__ */
