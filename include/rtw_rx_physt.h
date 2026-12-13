/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Whether a received PPDU's PHY status is worked out.
 *
 * Working one out costs about half of what receiving a data frame costs,
 * and a station's busy link delivers hundreds of PPDUs a second, where the
 * signal statistics it feeds (RSSI, link quality, CFO) are averages that a
 * few dozen keep current. So past RTW_RX_PHYST_KEEP data PPDUs in a window
 * (a tenth of a second), three of four go without, as the later MPDUs of
 * every A-MPDU always did: the hardware gives those none, in every mode.
 *
 * Every PPDU keeps its PHY status where something takes it per frame:
 *   - an interface in monitor mode, whose radiotap header carries the
 *     signal of each frame, and MP mode;
 *   - a station while a monitor vif beside it takes a copy of each frame
 *     (rtw_mon_sniff.h). The vif's radiotap header of a frame without a PHY
 *     status goes without signal, per-chain signal and bandwidth, and a
 *     first MPDU without one gives the later MPDUs of its A-MPDU nothing to
 *     take under rtw_mon_ampdu_reuse (rtw_mon_ampdu.h). Once the vif closes
 *     it gets nothing (the drain after the close included), and the window
 *     applies again;
 *   - an AP, which keeps statistics per client, and every frame that is
 *     not a data frame.
 * A frame kept for the vif counts toward no window.
 *
 * The rule is in a header of its own so that the host test in
 * tools/rx-physt-test compiles what the module is built from.
 */
#ifndef __RTW_RX_PHYST_H__
#define __RTW_RX_PHYST_H__

#include "rtw_mon_sniff.h"

#define RTW_RX_PHYST_KEEP	16

/* one adapter's window (recv_priv): when it began, and the data PPDUs counted in it */
struct rtw_rx_physt_win {
	unsigned long start;
	unsigned int cnt;
};

/*
 * @data: the frame is a data frame. @sta, @monitor, @mp: the adapter it is
 * for is a station, in monitor mode, in MP mode. @sniff: what a monitor vif
 * beside the station does with the frame (rtw_mon_sniff_rx_mode()). @win:
 * the adapter's window, @now the time (jiffies) and @span the length of a
 * window in its units.
 */
static inline bool rtw_rx_physt_wanted(bool data, bool sta, bool monitor, bool mp,
				       enum rtw_mon_sniff_rx sniff, struct rtw_rx_physt_win *win,
				       unsigned long now, unsigned long span)
{
	if (!data || !sta || monitor || mp)
		return true;
	if (sniff == RTW_MON_SNIFF_RX_COPY)
		return true;

	/* unsigned: right across a wrap and on the first call (window 0) */
	if (now - win->start >= span) {
		win->start = now;
		win->cnt = 0;
	}
	win->cnt++;

	return win->cnt <= RTW_RX_PHYST_KEEP || (win->cnt & 3) == 0;
}

#endif /* __RTW_RX_PHYST_H__ */
