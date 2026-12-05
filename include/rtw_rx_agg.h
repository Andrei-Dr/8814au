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
 * watchdog calls.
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

/* counts of one watchdog call */
#define RTW_RX_AGG_QUIET_XFERS	200	/* fewer, of about a frame each: go idle */
#define RTW_RX_AGG_LONE_BYTES	2048	/* lone frames: transfers this long on average */
#define RTW_RX_AGG_BUSY_XFERS	600	/* this many while idle: aggregate */
#define RTW_RX_AGG_QUIET_PERIODS	2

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
 */
static inline u16 rtw_rx_agg_reg_fixed(int usb3, u32 bufsz)
{
	if (usb3)
		return 0x0a05; /* dmc agg th 20K */
	if (bufsz >= 12 * RTW_RX_AGG_PAGE + RTW_RX_AGG_PKT_ROOM)
		return 0x400c;
	if (bufsz >= 7 * RTW_RX_AGG_PAGE + RTW_RX_AGG_PKT_ROOM)
		return 0x2007;
	return 0x2005; /* dmc agg th 20K */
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
 * The controller's state. The watchdog and the burst work change it under
 * struct rtw_rx_agg's mutex; the completion handler reads idle and full_len
 * and counts the burst.
 */
struct rtw_rx_agg_ctl {
	u8 state;		/* enum rtw_rx_agg_state */
	u8 quiet;		/* watchdog calls in a row with few transfers of about a frame each */
	u8 idle;		/* every frame is its own transfer: a burst asks for aggregation at once */
	u8 dirty;		/* a register write failed: the chip has the state's value or the one refused */
	u16 burst_xfers;
	unsigned long burst_start;
	u32 full_len;		/* rtw_rx_agg_full_len() of the value the chip has */
	u32 switches;		/* register writes at run time */
};

/* before the register write: the completion handler stops looking for a burst before the chip aggregates again */
static inline void rtw_rx_agg_leave(struct rtw_rx_agg_ctl *c)
{
	c->idle = 0;
}

/* the chip has the value @reg of @state; @written: by a register write just now */
static inline void rtw_rx_agg_entered(struct rtw_rx_agg_ctl *c, u8 state, u16 reg,
	int written, unsigned long now)
{
	if (written)
		c->switches++;
	c->full_len = rtw_rx_agg_full_len(reg);
	c->state = state;
	c->quiet = 0;
	c->dirty = 0;
	if (state == RTW_RX_AGG_IDLE) {
		c->burst_start = now;
		c->burst_xfers = 0;
		c->idle = 1;
	}
}

/*
 * The register write failed. A control transfer that timed out may have
 * reached the chip or not, so the state stays what it was and the next
 * watchdog call writes its value again. An idle state goes on looking for a
 * burst meanwhile: the aggregation is still off, or the chip took the write
 * and the burst work finds that out by writing once more.
 */
static inline void rtw_rx_agg_write_failed(struct rtw_rx_agg_ctl *c, unsigned long now)
{
	c->dirty = 1;
	if (c->state == RTW_RX_AGG_IDLE) {
		c->burst_start = now;
		c->burst_xfers = 0;
		c->idle = 1;
	}
}

/*
 * One more bulk-in transfer with data, at @now, in the completion handler.
 * True when it is the RTW_RX_AGG_BURST_XFERS-th of a window of @window
 * while idle, once per window: time to turn the aggregation on.
 */
static inline int rtw_rx_agg_burst(struct rtw_rx_agg_ctl *c, unsigned long now,
	unsigned long window)
{
	if (!c->idle)
		return 0;
	/* now is after burst_start + window, whatever the counter's wrap */
	if ((long)(now - c->burst_start - window) > 0) {
		c->burst_start = now;
		c->burst_xfers = 0;
	}
	return ++c->burst_xfers == RTW_RX_AGG_BURST_XFERS;
}

/*
 * The state the counts of one watchdog call ask for: @xfers transfers that
 * carried @bytes bytes since the call before.
 */
static inline u8 rtw_rx_agg_decide(struct rtw_rx_agg_ctl *c, u32 xfers, u32 bytes)
{
	if (c->state == RTW_RX_AGG_IDLE) {
		/* steady traffic that never made a burst */
		return xfers >= RTW_RX_AGG_BUSY_XFERS ? RTW_RX_AGG_ACTIVE : RTW_RX_AGG_IDLE;
	}
	/*
	 * Few transfers is not enough to call it quiet: bursts of frames
	 * come as few transfers because they are aggregated, and would
	 * bring the fixed setting straight back.
	 */
	if (xfers < RTW_RX_AGG_QUIET_XFERS && bytes <= xfers * RTW_RX_AGG_LONE_BYTES) {
		if (++c->quiet >= RTW_RX_AGG_QUIET_PERIODS)
			return RTW_RX_AGG_IDLE;
	} else {
		c->quiet = 0;
	}
	return RTW_RX_AGG_ACTIVE;
}

/*
 * One watchdog call. Returns the state whose value is to be written to the
 * chip now, or -1 for none. Without @adapt the fixed setting is put back
 * and kept. After a failed write the call only writes the state's value
 * again and leaves the counts aside: what they show came from a chip whose
 * setting is not known.
 */
static inline int rtw_rx_agg_watchdog(struct rtw_rx_agg_ctl *c, int adapt, u32 xfers, u32 bytes)
{
	u8 state;

	if (!adapt)
		state = RTW_RX_AGG_ACTIVE;
	else if (c->dirty)
		state = c->state;
	else
		state = rtw_rx_agg_decide(c, xfers, bytes);

	return (state != c->state || c->dirty) ? state : -1;
}

#endif /* __RTW_RX_AGG_H__ */
