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

/*
 * How far a request may move the window: the reach.
 *
 * A forged request moves the start as far as it names, up to 2047 numbers,
 * and every real frame behind the new start is lost until the peer's
 * numbers catch up; protected management frames do not cover it. So a
 * request may move the start no further than the number after the highest
 * one a frame has entered the window with (the reach; the window's rules
 * decide which frames those are). The peer that gives frames up moves past
 * them with that frame's successors as well: what a real request names
 * beyond the reach are frames it gave up and that never reached the window,
 * and the frames that come after them wait one hole time instead.
 *
 * rtw_rx_bar_reach(): the reach after a frame has entered the window at seq
 * (win_start: the start after the window took it). 0xffff: no frame since the
 * session began, and a reach the start has passed is the start.
 */
static inline u16 rtw_rx_bar_reach(u16 win_start, u16 reach, u16 seq)
{
	u16 r = reach > 0xfff ? 0 : (u16)(reach - win_start) & 0xfff;
	u16 a = (u16)(seq + 1 - win_start) & 0xfff;

	if (r >= 0x800)
		r = 0;
	if (a > r && a < 0x800)
		r = a;
	return (u16)(win_start + r) & 0xfff;
}

/* the number a request may move the window to: its own while within the reach, else the reach */
static inline u16 rtw_rx_bar_ssn(u16 win_start, u16 reach, u16 ssn)
{
	u16 r, a;

	if (win_start > 0xfff)
		return ssn;
	r = reach > 0xfff ? 0 : (u16)(reach - win_start) & 0xfff;
	if (r >= 0x800)
		r = 0;
	a = (u16)(ssn - win_start) & 0xfff;
	return (a > r && a < 0x800) ? (u16)(win_start + r) & 0xfff : ssn;
}

#endif /* __RTW_RX_BAR_H__ */
