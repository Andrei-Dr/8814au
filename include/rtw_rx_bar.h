/* SPDX-License-Identifier: GPL-2.0 */
#ifndef __RTW_RX_BAR_H__
#define __RTW_RX_BAR_H__

/*
 * Whether a Block Ack Request moves the start of a TID's reorder window to
 * its starting sequence number.
 *
 * A Block Ack Request is a control frame: it carries no protection, so
 * anyone can send one in a known station's name. It gets to move the window
 * only the way a real one does:
 *  - not while the TID has no block ack session (reordering is off: frames
 *    bypass the window, and a start left behind would be met by the first
 *    frame of the next session);
 *  - not before the session's first frame has placed the window (the start
 *    is 0xffff until then; that frame places it);
 *  - only forward, by less than half the sequence number space. A number
 *    behind the start, or the start itself, changes nothing (IEEE 802.11
 *    block ack receive buffer operation: WinStart moves when it is below
 *    the request's number and within 2^11 of it).
 * Sequence numbers are 12 bits.
 */
static inline int rtw_rx_bar_moves_window(int enabled, u16 win_start, u16 ssn)
{
	u16 ahead;

	if (!enabled || win_start > 0xfff)
		return 0;
	ahead = (u16)(ssn - win_start) & 0xfff;
	return ahead != 0 && ahead < 0x800;
}

#endif /* __RTW_RX_BAR_H__ */
