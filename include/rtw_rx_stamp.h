/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Monitor mode: the host time of a received frame, taken when its USB
 * transfer completes, and how far that can be from the air.
 *
 * The chip dates no frame (the RX descriptor's time field holds one value
 * for every frame in monitor mode, rtw_mon_ampdu.h), so a capture's clock is
 * the host's. By default the stack reads it when a frame reaches the socket:
 * behind the completion of the frame's bulk-in transfer, the wait for the
 * tasklet or the NAPI poll that walks the transfer, and the walk of every
 * frame ahead of it, a delay that grows with the load. Where the user asks
 * (the module parameter rtw_mon_rx_stamp, off by default) the clock is read
 * once per transfer in the completion handler, and every monitor frame of
 * the transfer is dated with that one reading.
 *
 * What the stamp of a frame then says: the frame was on the air before this
 * instant, and after the instant of the transfer before it or within the
 * aggregation window ahead of that one. It does not order the frames of one
 * transfer in time (they share it; their order in the capture is the order
 * the chip put them into the transfer), and it does not say when within the
 * window a frame came. The gap between the completions of two transfers in
 * a row bounds the error from above, and the driver keeps the largest and
 * the mean of those gaps for the user to state it (ethtool -S
 * rx_urb_gap_ns_max, rx_urb_gap_ns_mean).
 *
 * Like the RX parser headers this one uses no driver state: the completion
 * handler keeps one struct rtw_rx_stamp_gap for the bulk-in pipe and calls
 * in here, and tools/rx-stamp-test runs the same code on the build host.
 */
#ifndef __RTW_RX_STAMP_H__
#define __RTW_RX_STAMP_H__

#ifdef __KERNEL__
#include <linux/types.h>
#include <linux/math64.h>
#define rtw_rx_stamp_div(sum, n)	div_u64(sum, n)
#else
#include <stdbool.h>
#include "rxparse_host.h"
#define rtw_rx_stamp_div(sum, n)	((sum) / (n))
#endif

/* the gaps between the stamped transfers of a pipe, since the last write of the control */
struct rtw_rx_stamp_gap {
	u64 last;	/* the stamp of the transfer before, ns; 0: the next transfer starts a chain */
	u64 max;	/* the largest gap, ns */
	u64 sum;	/* of n gaps, ns */
	u32 n;
	u32 gen;	/* the write of the control these numbers are of */
};

/*
 * Is a transfer that completes now dated? Only where the user asked (@on)
 * and an interface takes monitor frames: the adapter's own in monitor mode,
 * or a monitor vif that is up beside it.
 */
static inline bool rtw_rx_stamp_wanted(bool on, bool monitor, bool vif)
{
	return on && (monitor || vif);
}

/*
 * A transfer completed without a stamp while the control is on (no interface
 * takes monitor frames): the next stamped one starts a chain, so the time
 * without stamps is no gap.
 */
static inline void rtw_rx_stamp_gap_break(struct rtw_rx_stamp_gap *g)
{
	g->last = 0;
}

/*
 * A transfer was stamped @now (ns, never 0), under the write @gen of the
 * control. A write since the stamp before starts the numbers afresh: a user
 * who writes the control and then captures reads the gaps of that capture.
 * A clock that did not move forward (it was set back) counts no gap.
 */
static inline void rtw_rx_stamp_gap_note(struct rtw_rx_stamp_gap *g, u32 gen, u64 now)
{
	u64 gap;

	if (g->gen != gen) {
		g->gen = gen;
		g->last = 0;
		g->max = 0;
		g->sum = 0;
		g->n = 0;
	}
	if (g->last && now > g->last) {
		gap = now - g->last;
		if (gap > g->max)
			g->max = gap;
		/* the count is full: halve both, the mean stays */
		if (g->n == 0xffffffffu) {
			g->sum >>= 1;
			g->n >>= 1;
		}
		g->sum += gap;
		g->n++;
	}
	g->last = now;
}

/* the mean gap, ns; 0 while there is none */
static inline u64 rtw_rx_stamp_gap_mean(const struct rtw_rx_stamp_gap *g)
{
	return g->n ? rtw_rx_stamp_div(g->sum, g->n) : 0;
}

#endif /* __RTW_RX_STAMP_H__ */
