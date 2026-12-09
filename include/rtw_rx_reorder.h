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
 *    after its hole was given up), unless its packet number shows that
 *    nothing that can still be delivered comes before it (RTW_RX_WIN_LATE);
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
 * the start. A copy of a frame that waits in the queue is not stale yet; it
 * is refused the same way (rtw_rx_copy_verdict()). Both come to the window
 * as RTW_RX_PN_BAD (enum rtw_rx_pn_verdict).
 */
#define RTW_RX_WIN_UNPLACED	0xffff

enum rtw_rx_win_act {
	RTW_RX_WIN_OLD,		/* behind the window: dropped */
	RTW_RX_WIN_BEFORE,	/* behind a window no frame has entered yet: delivered without it */
	RTW_RX_WIN_STALE,	/* at or ahead of the start with a packet number that is behind: refused, the window is not touched */
	RTW_RX_WIN_IN,		/* queued; delivered when the numbers before it are */
	RTW_RX_WIN_SHIFT,	/* beyond the end: the window moved, the frame is queued */
	RTW_RX_WIN_LATE,	/* behind the window, its packet number before every one that waits: delivered now */
};

/*
 * What a frame's packet number says at the window (rtw_rx_pn_judge()):
 *  - NONE: the frame has no key, so no packet number;
 *  - BAD: behind on its key (stale), or a copy of a frame that waits;
 *  - OK: neither, and a frame of its key with a number not above it waits;
 *  - FIRST: neither, and its numbers come before those of every frame of its
 *    key that waits;
 *  - NEXT: neither, its first number is the very one its key expects, and no
 *    frame waits at its sequence number.
 *
 * Behind a window that frames have gone through, a frame is old: its hole
 * was given up, or the window was moved past it. The frames that move a
 * window past real ones are the forged and copied ones the rules above let
 * through when nothing told them apart, a block ack request among them; and
 * what they cost is every real frame that comes behind the window until the
 * peer's numbers catch up with it. A FIRST frame there loses nothing by
 * being delivered at once, before the frames that wait: its numbers are not
 * behind on the key, and every frame that waits comes after it. So it is
 * (LATE), and the frames behind a moved window go up in the order of their
 * packet numbers.
 *
 * A NEXT frame inside the window waits for no hole in front of it: a real
 * frame that could fill one would carry a packet number below it, which
 * the key already refuses as stale. The start moves to it at once. A NEXT
 * frame behind the window is late, as a FIRST one is.
 */
enum rtw_rx_pn_verdict {
	RTW_RX_PN_NONE,
	RTW_RX_PN_BAD,
	RTW_RX_PN_OK,
	RTW_RX_PN_FIRST,
	RTW_RX_PN_NEXT,
};

/* a session begins: nothing has gone through its window yet */
static inline void rtw_rx_win_begin(u16 *start, u8 *started, u16 ssn)
{
	*start = ssn & 0xfff;
	*started = 0;
}

/*
 * Where a session's window begins: at the number the peer's request names
 * (ssn), unless the peer's frames of the TID went up without a session past
 * that number. The peer goes on sending between its request and the moment
 * the session begins here (the command thread's latency), and those frames
 * carry ssn and the numbers after it; a window placed at ssn would wait for
 * them a hole time, though they went up already. trusted: the number after
 * the last frame of the peer (rtw_rx_trust()) that went up on the TID
 * without a session, above 0xfff for none. Ahead of ssn by less than half
 * the number space, it is the start; behind it, or that far ahead, it is
 * not a frame of this request's stream, and ssn is.
 */
static inline u16 rtw_rx_win_place(u16 ssn, u16 trusted)
{
	u16 ahead;

	ssn &= 0xfff;
	if (trusted > 0xfff)
		return ssn;
	ahead = (u16)(trusted - ssn) & 0xfff;
	return ahead < 0x800 ? trusted : ssn;
}

static inline enum rtw_rx_win_act rtw_rx_win_frame(u16 *start, u8 *started, u16 size, enum rtw_rx_pn_verdict pnv, u16 seq)
{
	u16 ahead;

	seq &= 0xfff;
	if (*start > 0xfff) {
		if (pnv == RTW_RX_PN_BAD)
			return RTW_RX_WIN_STALE;
		*start = seq;
	}

	ahead = (u16)(seq - *start) & 0xfff;
	if (ahead >= 0x800) {
		if (!*started)
			return RTW_RX_WIN_BEFORE;
		return (pnv == RTW_RX_PN_FIRST || pnv == RTW_RX_PN_NEXT) ? RTW_RX_WIN_LATE : RTW_RX_WIN_OLD;
	}
	if (pnv == RTW_RX_PN_BAD)
		return RTW_RX_WIN_STALE;
	*started = 1;
	if (pnv == RTW_RX_PN_NEXT && ahead < size) {
		*start = seq;
		ahead = 0;
	}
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
 * A copy of a frame that waits in the queue.
 *
 * A frame that waits has not been delivered, so its packet number is not
 * behind on its key yet, and a copy of it decrypts like the original. The
 * copy's sender picks the sequence number (the integrity check leaves it
 * out): far ahead, the copy moved the window past every real frame; at the
 * start, it was delivered at once and made the frames that waited replays;
 * in an empty place, it took the number of the real frame. What the copy
 * cannot change is its packet number: a protected frame that shares a
 * packet number with a frame of its key that waits at another sequence
 * number (its twin) is one of two frames sent with that number, and only
 * one of them can be real.
 *
 * Which one is told by the order of the packet numbers. The peer numbers
 * the frames of a TID in the order of their sequence numbers (one counter,
 * and a retransmission keeps both), so a real frame's numbers lie above
 * those of the frames that wait before it and below those of the frames
 * that wait after it (rtw_rx_pn_fits()). The arriving frame is refused, as
 * a stale one is, unless it fits among the frames that wait without its
 * twin and the twin does not fit among them without itself: then the twin
 * is the copy, it is dropped from the queue (counted as a replay), and the
 * frame goes on to the window. A copy planted in an empty place before the
 * real frame came is told apart that way when the real frame comes. Where
 * the order cannot tell, the frame that waits stays.
 */

/* sequence number a comes before b (SN_LESS() of rtw_recv.h) */
static inline int rtw_rx_sn_before(u16 a, u16 b)
{
	return ((a - b) & 0x800) != 0;
}

/* packet numbers a .. a_end and b .. b_end have one in common */
static inline int rtw_rx_pn_overlap(u64 a, u64 a_end, u64 b, u64 b_end)
{
	return a <= b_end && b <= a_end;
}

/*
 * Whether packet numbers pn .. pn_end (an MSDU put together from fragments
 * has one per fragment) fit the place among the frames that wait:
 * below_end, the last packet number of the frame that waits just before
 * (has_below 0: none), above_pn, the first of the frame that waits just
 * after (has_above 0: none).
 */
static inline int rtw_rx_pn_fits(int has_below, u64 below_end, int has_above, u64 above_pn, u64 pn, u64 pn_end)
{
	if (has_below && pn <= below_end)
		return 0;
	if (has_above && pn_end >= above_pn)
		return 0;
	return 1;
}

/* the frames that wait just before and just after one sequence number */
struct rtw_rx_nb {
	u8 has_below, has_above;
	u16 below_seq, above_seq;
	u64 below_end, above_pn;
};

/* one frame that waits (qseq, packet numbers qpn .. qend), offered as a neighbor of seq */
static inline void rtw_rx_nb_add(struct rtw_rx_nb *nb, u16 seq, u16 qseq, u64 qpn, u64 qend)
{
	if (qseq == seq)
		return;
	if (rtw_rx_sn_before(qseq, seq)) {
		if (!nb->has_below || rtw_rx_sn_before(nb->below_seq, qseq)) {
			nb->has_below = 1;
			nb->below_seq = qseq;
			nb->below_end = qend;
		}
	} else if (!nb->has_above || rtw_rx_sn_before(qseq, nb->above_seq)) {
		nb->has_above = 1;
		nb->above_seq = qseq;
		nb->above_pn = qpn;
	}
}

static inline int rtw_rx_nb_fits(const struct rtw_rx_nb *nb, u64 pn, u64 pn_end)
{
	return rtw_rx_pn_fits(nb->has_below, nb->below_end, nb->has_above, nb->above_pn, pn, pn_end);
}

enum rtw_rx_copy {
	RTW_RX_COPY_NONE,	/* no twin waits */
	RTW_RX_COPY_REFUSE,	/* a copy: refused like a stale frame, the twin stays */
	RTW_RX_COPY_EVICT,	/* the twin is the copy: it leaves the queue, the frame goes on */
};

/*
 * The walk of the queue for one protected frame that is not stale, in two
 * passes over the frames that wait (in any order; same_key: protected with
 * the frame's key, the only ones compared). The first, rtw_rx_copy_scan(),
 * finds the twins and the lowest packet number of the others; the second,
 * rtw_rx_copy_place(), only when there is a twin, finds the neighbors of the
 * frame without the twin and those of the twin without itself. Under the
 * queue lock, before the window is asked.
 */
struct rtw_rx_copy_walk {
	u64 pn, pn_end;
	u16 seq;
	u8 twins;		/* 0, 1, or 2 for more than one */
	u8 taken;		/* a frame (of any key) waits at the frame's sequence number */
	u8 has_low;
	u64 low;		/* the lowest first packet number of the frames that are not twins */
	u16 twin_seq;
	u64 twin_pn, twin_end;
	struct rtw_rx_nb at, around;
};

static inline void rtw_rx_copy_begin(struct rtw_rx_copy_walk *w, u16 seq, u64 pn, u64 pn_end)
{
	w->pn = pn;
	w->pn_end = pn_end;
	w->seq = seq & 0xfff;
	w->twins = 0;
	w->taken = 0;
	w->has_low = 0;
	w->low = 0;
	w->twin_seq = 0;
	w->twin_pn = 0;
	w->twin_end = 0;
	w->at.has_below = 0;
	w->at.has_above = 0;
	w->around.has_below = 0;
	w->around.has_above = 0;
}

/* first pass: 1 when this frame that waits is a twin (the caller keeps it, for the eviction) */
static inline int rtw_rx_copy_scan(struct rtw_rx_copy_walk *w, u16 qseq, int same_key, u64 qpn, u64 qend)
{
	if (qseq == w->seq)
		w->taken = 1;
	if (!same_key)
		return 0;
	if (qseq == w->seq || !rtw_rx_pn_overlap(w->pn, w->pn_end, qpn, qend)) {
		if (!w->has_low || qpn < w->low) {
			w->has_low = 1;
			w->low = qpn;
		}
		return 0;
	}
	if (w->twins < 2)
		w->twins++;
	w->twin_seq = qseq;
	w->twin_pn = qpn;
	w->twin_end = qend;
	return 1;
}

/* second pass, after a twin was found */
static inline void rtw_rx_copy_place(struct rtw_rx_copy_walk *w, u16 qseq, int same_key, u64 qpn, u64 qend)
{
	if (!same_key || qseq == w->twin_seq)
		return;
	rtw_rx_nb_add(&w->at, w->seq, qseq, qpn, qend);
	rtw_rx_nb_add(&w->around, w->twin_seq, qseq, qpn, qend);
}

/*
 * The verdict. More than one twin: the frame's numbers reach into two
 * frames that wait, and no one eviction makes it fit; it is refused.
 */
static inline enum rtw_rx_copy rtw_rx_copy_verdict(const struct rtw_rx_copy_walk *w)
{
	if (!w->twins)
		return RTW_RX_COPY_NONE;
	if (w->twins == 1 && rtw_rx_nb_fits(&w->at, w->pn, w->pn_end)
	    && !rtw_rx_nb_fits(&w->around, w->twin_pn, w->twin_end))
		return RTW_RX_COPY_EVICT;
	return RTW_RX_COPY_REFUSE;
}

/*
 * What the packet number of a frame that is not stale says at the window,
 * after the walk (copy: rtw_rx_copy_verdict(), or RTW_RX_COPY_NONE when
 * the first pass found no twin; next: the number the frame's key expects
 * on its TID). An evicted twin no longer waits, and the lowest number the
 * walk kept is that of the frames that stay.
 */
static inline enum rtw_rx_pn_verdict rtw_rx_pn_judge(const struct rtw_rx_copy_walk *w, enum rtw_rx_copy copy, u64 next)
{
	if (copy == RTW_RX_COPY_REFUSE)
		return RTW_RX_PN_BAD;
	if (w->pn == next && !w->taken)
		return RTW_RX_PN_NEXT;
	if (w->has_low && w->low <= w->pn_end)
		return RTW_RX_PN_OK;
	return RTW_RX_PN_FIRST;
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
