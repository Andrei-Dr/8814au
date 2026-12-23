/* SPDX-License-Identifier: GPL-2.0 */
/*
 * A frame the walk of its USB transfer handed on for a monitor interface,
 * at an interface that is not one.
 *
 * The walk (rtl8814a_rxparse.h) reads the adapter's mode once per transfer.
 * For a monitor interface it hands on frames with an FCS or ICV error and
 * leaves the FCS at the end of each frame; for any other interface it drops
 * the former (counted as rx_skip_crc_err and rx_skip_icv_err) and takes the
 * FCS off. Such a frame can still reach an interface that is not a monitor:
 * the mode changed between the walk and the frame's hand-over to its
 * interface, or, in a build with CONFIG_CONCURRENT_MODE, the frame is
 * another interface's (pre_recv_entry() hands a unicast frame to the
 * interface of its receiver address and copies a group frame to every one).
 * recv_func() then gives it what the walk gives a frame for any other
 * interface, whatever the adapter's mode is by then. A frame for a monitor
 * interface is taken as it is.
 *
 * Like rtl8814a_rxparse.h it uses no driver or kernel API, so that
 * tools/rx-parser-test can compile and exercise it in user space.
 */
#ifndef __RTW_RX_MON_WALK_H__
#define __RTW_RX_MON_WALK_H__

#ifdef __KERNEL__
#include <linux/types.h>
#else
#include "rxparse_host.h"
#endif

enum rtw_rx_mon_walk_res {
	RTW_RX_MON_WALK_ASIS,		/* taken as it is */
	RTW_RX_MON_WALK_CRC_ERR,	/* dropped: an FCS error */
	RTW_RX_MON_WALK_ICV_ERR,	/* dropped: an ICV error */
	RTW_RX_MON_WALK_TRIM,		/* taken once its fcs_kept bytes are off its end */
};

/*
 * rx_monitor: the receiving interface is a monitor; for_monitor, crc_err,
 * icv_err, fcs_kept: the frame's, as the walk set them.
 */
static inline enum rtw_rx_mon_walk_res
rtw_rx_mon_walk_fix(u8 rx_monitor, u8 for_monitor, u8 crc_err, u8 icv_err, u8 fcs_kept)
{
	if (rx_monitor || !for_monitor)
		return RTW_RX_MON_WALK_ASIS;
	/* as the walk tells the two: an FCS error first */
	if (crc_err)
		return RTW_RX_MON_WALK_CRC_ERR;
	if (icv_err)
		return RTW_RX_MON_WALK_ICV_ERR;
	return fcs_kept ? RTW_RX_MON_WALK_TRIM : RTW_RX_MON_WALK_ASIS;
}

#endif /* __RTW_RX_MON_WALK_H__ */
