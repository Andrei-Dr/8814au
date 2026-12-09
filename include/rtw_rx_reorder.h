/* SPDX-License-Identifier: GPL-2.0 */
#ifndef __RTW_RX_REORDER_H__
#define __RTW_RX_REORDER_H__

/*
 * What a frame does at the reorder window of its TID's block ack session.
 *
 * The window is the numbers start .. start + size - 1 of the 12-bit sequence
 * number space; start is the next number the stack is owed. A session begins
 * with its start at the number the peer's request names (rtw_rx_win_begin()),
 * before the request is answered: the peer aggregates as soon as it has the
 * answer, and the first aggregate may lose its first frames. A window placed
 * later, or by the first frame that happens to arrive, has those frames
 * behind it when they come again. (A start above 0xfff, RTW_RX_WIN_UNPLACED,
 * is a window nobody gave a number: the first frame places it.)
 *
 * As IEEE 802.11 block ack receive buffer operation:
 *  - behind the start before any frame of the session has come: sent before
 *    the session, it goes straight up, past the window, as it would have
 *    without one;
 *  - behind the start after that, by up to half the number space: old,
 *    dropped (a copy of a frame that was delivered, or a frame that comes
 *    after its hole was given up);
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
	RTW_RX_WIN_BEFORE,	/* behind a window no frame has entered yet: delivered without it */
	RTW_RX_WIN_STALE,	/* at or ahead of the start with a packet number that is behind: refused, the window is not touched */
	RTW_RX_WIN_IN,		/* queued; delivered when the numbers before it are */
	RTW_RX_WIN_SHIFT,	/* beyond the end: the window moved, the frame is queued */
};

/* a session begins: nothing has gone through its window yet */
static inline void rtw_rx_win_begin(u16 *start, u8 *started, u16 ssn)
{
	*start = ssn & 0xfff;
	*started = 0;
}

static inline enum rtw_rx_win_act rtw_rx_win_frame(u16 *start, u8 *started, u16 size, int stale, u16 seq)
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
		return *started ? RTW_RX_WIN_OLD : RTW_RX_WIN_BEFORE;
	if (stale)
		return RTW_RX_WIN_STALE;
	*started = 1;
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

/*
 * How long the frames of a window still wait for the hole in front of them:
 * 0 means that it is given up now, the frames behind it are delivered and
 * the frame it was waited for, should it still come, is old.
 *
 * A hole is given up when a frame has waited longer than the time behind
 * it, and not before: the frame that fills it is a retransmission, which
 * comes a few milliseconds after the frames that followed it on the air. So
 * the time runs from the arrival of the oldest frame that waits (now and
 * oldest are readings of one clock that may wrap, timeout a span of it), not
 * from when the queue last was empty: on a link with loss the queue is
 * hardly ever empty, and a clock that runs from then gives up whatever hole
 * is in front when it expires, however young. Otherwise the answer is the
 * span after which this must be asked again; then it is 0 if nothing came.
 */
static inline unsigned long rtw_rx_hole_wait_left(unsigned long now, unsigned long oldest, unsigned long timeout)
{
	unsigned long waited = now - oldest;

	if (waited > timeout)
		return 0;
	return timeout + 1 - waited;
}

#endif /* __RTW_RX_REORDER_H__ */
