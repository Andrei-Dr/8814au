/* SPDX-License-Identifier: GPL-2.0 */
/*
 * RTL8814AU adaptive USB RX aggregation: the register values and the rules.
 *
 * REG_RXDMA_AGG_PG_TH: the RX DMA aggregation size threshold in 4K pages
 * (low byte) and its timeout in 32 us units (high byte). The chip ends a
 * bulk-in transfer when either is reached: a frame that arrives alone waits
 * out the timeout (measured, linear from 1 to 255). A size of 0 turns the
 * aggregation off whatever the timeout says.
 *
 * The controller (rtl8814au_rx_agg_watchdog()) has two states:
 *
 *   idle    few transfers of about one frame each: no aggregation, a frame
 *           goes out as it arrives.
 *           A burst of transfers puts the fixed setting back within
 *           RTW_RX_AGG_BURST_JIFFIES, from a work item, since the register
 *           write sleeps.
 *   active  the fixed setting.
 *
 * Going up is immediate, coming down takes RTW_RX_AGG_QUIET_PERIODS quiet
 * watchdog periods.
 *
 * This file holds what can be decided without the driver: it uses no driver
 * or kernel API on purpose, so tools/rx-parser-test runs the same code in
 * user space. The locking, the work item and the register write are in
 * hal/rtl8814a/usb/usb_halinit.c, the transfer counts come from the bulk-in
 * completion handler (os_dep/linux/usb_ops_linux.c).
 */
#ifndef __RTW_RX_AGG_H__
#define __RTW_RX_AGG_H__

#include "rtl8814a_rxparse.h"

enum rtw_rx_agg_state {
	RTW_RX_AGG_ACTIVE,	/* the fixed setting */
	RTW_RX_AGG_IDLE,	/* no aggregation: a lone frame does not wait for the timeout */
};

#define RTW_RX_AGG_PAGE		4096
/* one more maximum-size MPDU with its RX descriptor, driver info and padding */
#define RTW_RX_AGG_PKT_ROOM	(RTL8814A_RX_MAX_PKT_LEN + 160)

/* aggregation off (size 0); the timeout is then unused */
#define RTW_RX_AGG_REG_OFF	0x0100

/*
 * Counts of one watchdog period, which is 2 s. A call takes the counts
 * since the last call that took them and the time that passed since, and
 * the rules compare the two as a rate: a call that comes late (its commands
 * queue up behind a busy command thread) has the counts of more than a
 * period, and is not taken for a busy one. A call that comes less than half
 * a period after the last (the watchdog timer is restarted at a disconnect)
 * has too few to judge: it leaves the counts for the next call.
 */
#define RTW_RX_AGG_QUIET_XFERS	200	/* fewer, of about a frame each: go idle */
#define RTW_RX_AGG_LONE_BYTES	2048	/* lone frames: transfers this long on average */
#define RTW_RX_AGG_BUSY_XFERS	600	/* this many while idle: aggregate */
#define RTW_RX_AGG_QUIET_PERIODS	2

/* what rtw_rx_agg_watchdog() returns when no state is to be written */
#define RTW_RX_AGG_WD_NONE	(-1)	/* the counts were taken, nothing to write */
#define RTW_RX_AGG_WD_EARLY	(-2)	/* too soon after the last call: the counts stay for the next */

/* this many transfers within one window while idle: a burst */
#define RTW_RX_AGG_BURST_XFERS	32

/*
 * The fixed setting for RX buffers of @bufsz bytes. Every bulk-in transfer
 * costs the host a fixed amount of work whatever it carries, so on USB 2 the
 * transfers are made as large as the buffer allows with room left for one
 * more maximum-size MPDU, up to a 48K threshold; buffers too small for more
 * keep the vendor's 20K. The vendor's 1 ms timeout ends the transfers of a
 * saturated 80 MHz download at about 35K, 2 ms lets them fill to about 44K.
 * USB 3 keeps the vendor's setting.
 *
 * Whatever the tier, the threshold leaves that room in the buffer: the chip
 * closes a transfer once it has reached the threshold, so the packet that
 * takes it there comes on top. A transfer longer than the buffer is not an
 * error to the host. The buffer fills, the rest arrives as the next
 * transfer, which starts in the middle of a packet and is dropped whole
 * (rtl8814a_rx_xfer_goes_on()). So a buffer too small for the tier's
 * threshold gets the pages it has room for, and one with room for none gets
 * no aggregation.
 */
static inline u16 rtw_rx_agg_reg_fixed(int usb3, u32 bufsz)
{
	u32 pages = bufsz > RTW_RX_AGG_PKT_ROOM ? (bufsz - RTW_RX_AGG_PKT_ROOM) / RTW_RX_AGG_PAGE : 0;

	if (pages == 0)
		return RTW_RX_AGG_REG_OFF;
	if (usb3)
		return 0x0a00 | (pages < 5 ? pages : 5); /* dmc agg th 20K */
	if (pages >= 12)
		return 0x400c;
	if (pages >= 7)
		return 0x2007;
	return 0x2000 | (pages < 5 ? pages : 5); /* dmc agg th 20K */
}

/* the packet size of a bulk endpoint on a high-speed bus */
#define RTW_RX_AGG_HS_BULK_SIZE	512

/*
 * Whether the setting follows the traffic on this bus. Only a high-speed
 * bus adapts: the idle value (size 0) is measured there alone, so USB 3 and
 * full speed (@bulk_size 64) keep the fixed setting. So does a build whose
 * @fixed setting has no size threshold: idle's value is the same one, and
 * the two states would only write it over itself.
 */
static inline int rtw_rx_agg_can_adapt(int usb3, u32 bulk_size, u16 fixed)
{
	return !usb3 && bulk_size == RTW_RX_AGG_HS_BULK_SIZE && (fixed & 0x00ff) != 0;
}

/* the register value of @state, given the fixed setting */
static inline u16 rtw_rx_agg_reg_of(u8 state, u16 fixed)
{
	return state == RTW_RX_AGG_IDLE ? RTW_RX_AGG_REG_OFF : fixed;
}

/* a transfer of this length or more was closed by the size threshold of @reg */
static inline u32 rtw_rx_agg_full_len(u16 reg)
{
	/* without a size threshold no transfer is closed by its size */
	return (reg & 0x00ff) ? (u32)(reg & 0x00ff) * RTW_RX_AGG_PAGE : ~(u32)0;
}

/*
 * The controller's state. The watchdog and the burst work are its only
 * writers, under struct rtw_rx_agg's mutex. The completion handler cannot
 * take the mutex: it reads arm and full_len, one word each, and nothing
 * else.
 */
struct rtw_rx_agg_ctl {
	u8 state;		/* enum rtw_rx_agg_state */
	u8 quiet;		/* watchdog periods in a row with few transfers of about a frame each */
	u8 dirty;		/* a register write failed: the chip has the state's value or the one refused */
	u8 rearmed;		/* a failed write armed the burst detector again since the last watchdog call */
	/*
	 * Not 0 while every frame is its own transfer and a burst asks for
	 * aggregation at once; a value not used before each time that begins.
	 */
	u32 arm;
	u32 arm_last;
	u32 full_len;		/* rtw_rx_agg_full_len() of the value the chip has */
	u32 switches;		/* register writes at run time */
};

/* the burst count: the completion handler's own, nobody else reads or writes it */
struct rtw_rx_agg_burst {
	u32 arm;		/* the value of rtw_rx_agg_ctl.arm this count belongs to */
	u16 xfers;
	unsigned long start;
};

/* the completion handler looks for a burst from here on, with a count of its own */
static inline void rtw_rx_agg_arm(struct rtw_rx_agg_ctl *c)
{
	if (++c->arm_last == 0)
		c->arm_last = 1;
	WRITE_ONCE(c->arm, c->arm_last);
}

/* before the register write: the completion handler stops looking for a burst before the chip aggregates again */
static inline void rtw_rx_agg_leave(struct rtw_rx_agg_ctl *c)
{
	WRITE_ONCE(c->arm, 0);
}

/* the chip has the value @reg of @state; @written: by a register write just now */
static inline void rtw_rx_agg_entered(struct rtw_rx_agg_ctl *c, u8 state, u16 reg, int written)
{
	if (written)
		c->switches++;
	WRITE_ONCE(c->full_len, rtw_rx_agg_full_len(reg));
	c->state = state;
	c->quiet = 0;
	c->dirty = 0;
	if (state == RTW_RX_AGG_IDLE)
		rtw_rx_agg_arm(c);
}

/*
 * The register write failed. A control transfer that timed out may have
 * reached the chip or not, so the state stays what it was and the next
 * watchdog call writes its value again. An idle state goes on looking for a
 * burst meanwhile: the aggregation is still off, or the chip took the write
 * and the burst work finds that out by writing once more.
 *
 * Once per watchdog call, though. A write that fails takes seconds of
 * retries with the controller's lock held, and while a download runs every
 * window brings a burst: armed again each time, the burst work would do
 * nothing but fail writes, and the watchdog would wait for the lock behind
 * each. After the second failure the detector stays off until the watchdog
 * has had its turn.
 */
static inline void rtw_rx_agg_write_failed(struct rtw_rx_agg_ctl *c)
{
	c->dirty = 1;
	if (c->state == RTW_RX_AGG_IDLE && !c->rearmed) {
		c->rearmed = 1;
		rtw_rx_agg_arm(c);
	}
}

/*
 * One more bulk-in transfer with data, at @now, in the completion handler.
 * True when it is the RTW_RX_AGG_BURST_XFERS-th of a window of @window
 * while idle, once per window: time to turn the aggregation on.
 *
 * The count starts over when the controller armed the detector anew, so
 * nothing counted before (an earlier idle spell, the transfers ahead of a
 * failed write) is taken for part of this burst, and the controller never
 * has to touch the count. A value of arm read just before the controller
 * cleared it costs one burst work that finds the state no longer idle.
 */
static inline int rtw_rx_agg_burst(const struct rtw_rx_agg_ctl *c, struct rtw_rx_agg_burst *b,
	unsigned long now, unsigned long window)
{
	u32 arm = READ_ONCE(c->arm);

	if (!arm)
		return 0;
	/* now is after start + window, whatever the counter's wrap */
	if (arm != b->arm || (long)(now - b->start - window) > 0) {
		b->arm = arm;
		b->start = now;
		b->xfers = 0;
	}
	return ++b->xfers == RTW_RX_AGG_BURST_XFERS;
}

/*
 * @xfers transfers in @elapsed are fewer than @limit per @period. Products
 * in 64 bits, no division: the module is built for 32-bit targets too.
 */
static inline int rtw_rx_agg_rate_below(u32 xfers, u32 limit, u32 elapsed, u32 period)
{
	return (u64)xfers * period < (u64)limit * elapsed;
}

/*
 * The state the counts of one watchdog call ask for: @xfers transfers that
 * carried @bytes bytes in the @elapsed time since the call before, where the
 * rules count per @period.
 */
static inline u8 rtw_rx_agg_decide(struct rtw_rx_agg_ctl *c, u32 xfers, u32 bytes, u32 elapsed, u32 period)
{
	if (c->state == RTW_RX_AGG_IDLE) {
		/* steady traffic that never made a burst */
		return rtw_rx_agg_rate_below(xfers, RTW_RX_AGG_BUSY_XFERS, elapsed, period) ?
			RTW_RX_AGG_IDLE : RTW_RX_AGG_ACTIVE;
	}
	/*
	 * Few transfers is not enough to call it quiet: bursts of frames
	 * come as few transfers because they are aggregated, and would
	 * bring the fixed setting straight back.
	 */
	if (rtw_rx_agg_rate_below(xfers, RTW_RX_AGG_QUIET_XFERS, elapsed, period) &&
	    bytes <= (u64)xfers * RTW_RX_AGG_LONE_BYTES) {
		if (++c->quiet >= RTW_RX_AGG_QUIET_PERIODS)
			return RTW_RX_AGG_IDLE;
	} else {
		c->quiet = 0;
	}
	return RTW_RX_AGG_ACTIVE;
}

/*
 * One watchdog call, @elapsed after the last one that took the counts, of a
 * watchdog that calls every @period (in the same unit). Returns the
 * state whose value is to be written to the chip now, RTW_RX_AGG_WD_NONE
 * when there is nothing to write, or RTW_RX_AGG_WD_EARLY when the call came
 * too soon to be a period: the caller then keeps the counts and the time
 * for the next call, and nothing else has happened.
 *
 * Without @adapt the fixed setting is put back and kept. After a failed
 * write the call only writes the state's value again and leaves the counts
 * aside: what they show came from a chip whose setting is not known.
 */
static inline int rtw_rx_agg_watchdog(struct rtw_rx_agg_ctl *c, int adapt, u32 xfers, u32 bytes,
	unsigned long elapsed, u32 period)
{
	u32 span = (u32)elapsed;
	u8 state;

	/* longer than 32 bits hold: as long as they hold */
	if (span != elapsed)
		span = ~(u32)0;
	if (span < period / 2)
		return RTW_RX_AGG_WD_EARLY;
	c->rearmed = 0;

	if (!adapt)
		state = RTW_RX_AGG_ACTIVE;
	else if (c->dirty)
		state = c->state;
	else
		state = rtw_rx_agg_decide(c, xfers, bytes, span, period);

	return (state != c->state || c->dirty) ? state : RTW_RX_AGG_WD_NONE;
}

#endif /* __RTW_RX_AGG_H__ */
