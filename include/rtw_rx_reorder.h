/* SPDX-License-Identifier: GPL-2.0 */
#ifndef __RTW_RX_REORDER_H__
#define __RTW_RX_REORDER_H__

/*
 * What a frame does at the reorder window of its TID's block ack session.
 *
 * The window is the numbers start .. start + size - 1 of the 12-bit sequence
 * number space; start is the next number the stack is owed. A start above
 * 0xfff (RTW_RX_WIN_UNPLACED) means that the session's first frame has not
 * come yet: that frame places the start at its own number.
 *
 * As IEEE 802.11 block ack receive buffer operation:
 *  - behind the start, by up to half the number space: old, dropped (a copy
 *    of a frame that was delivered, or a frame that comes after its hole was
 *    given up);
 *  - the start itself: the start moves one on, the frame is the next owed;
 *  - inside the window: it waits for the numbers before it;
 *  - beyond the end: the window moves so that the frame is its last number.
 *
 * And one rule of this driver in front of the last three. A frame whose
 * packet number is already behind on its TID (stale) is refused before it
 * can do any of them. The replay check at delivery would refuse it too, but
 * only after it had moved the window or taken the place of the frame that
 * owns its sequence number: one recorded frame of the peer, sent again when
 * its number is far enough ahead, put every real frame behind the window
 * until the peer's numbers caught up, and one sent again just ahead of the
 * start cost the real frame with that number. A real link never sends such
 * a frame: whatever is still to be delivered on a TID carries a larger
 * packet number than everything delivered, and what was delivered is behind
 * the start.
 */
#define RTW_RX_WIN_UNPLACED	0xffff

enum rtw_rx_win_act {
	RTW_RX_WIN_OLD,		/* behind the window: dropped */
	RTW_RX_WIN_STALE,	/* at or ahead of the start with a packet number that is behind: refused, the window is not touched */
	RTW_RX_WIN_IN,		/* queued; delivered when the numbers before it are */
	RTW_RX_WIN_SHIFT,	/* beyond the end: the window moved, the frame is queued */
};

static inline enum rtw_rx_win_act rtw_rx_win_frame(u16 *start, u16 size, int stale, u16 seq)
{
	u16 ahead;

	seq &= 0xfff;
	if (*start > 0xfff) {
		if (stale)
			return RTW_RX_WIN_STALE;
		*start = seq;
	}

	ahead = (u16)(seq - *start) & 0xfff;
	if (ahead >= 0x800)
		return RTW_RX_WIN_OLD;
	if (stale)
		return RTW_RX_WIN_STALE;
	if (ahead == 0) {
		*start = (u16)(*start + 1) & 0xfff;
		return RTW_RX_WIN_IN;
	}
	if (ahead >= size) {
		*start = (u16)(seq + 1 - size) & 0xfff;
		return RTW_RX_WIN_SHIFT;
	}
	return RTW_RX_WIN_IN;
}

#endif /* __RTW_RX_REORDER_H__ */
