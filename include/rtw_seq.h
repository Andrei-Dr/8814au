/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Sequence numbers drawn from a counter that several senders share without
 * a lock of their own, decided without the driver around it:
 * tools/seq-draw-test runs this on the build host.
 *
 * A data frame gets its sequence number when it is copied into its xmit
 * buffer (rtw_make_wlanhdr()), and frames of one station and TID get there
 * from more than one context at a time: the stack's transmit entry, the
 * xmit tasklet, the forwarding of received frames in AP and mesh mode, a
 * work item that sends what a channel switch held back. No lock is common
 * to all of them at that point. With "counter++; counter &= 0xFFF; use
 * counter" two of them could read the same value, send two frames under
 * one number, and lose an increment.
 *
 * Needs ATOMIC_T, ATOMIC_INC_RETURN(), ATOMIC_READ(), ATOMIC_CMPXCHG() and
 * u16 from the includer.
 */
#ifndef __RTW_SEQ_H_
#define __RTW_SEQ_H_

/* a sequence number has 12 bits */
#define RTW_SEQ_MASK	0xFFF

/*
 * rtw_seq_next - draw the next sequence number of a counter
 *
 * One atomic step, so no two callers get the same draw and none is lost,
 * whatever context each is in. The counter runs over the whole range of
 * its type, which is a multiple of 4096 long: the numbers follow each
 * other without a gap where it wraps. A counter that starts at 0 gives 1
 * first, as the increment ahead of the use did.
 *
 * It does not order a draw against anything else the caller does for the
 * frame: two senders that draw their packet numbers under one lock and
 * their sequence numbers here can still get them in opposite order.
 */
static inline u16 rtw_seq_next(ATOMIC_T *ctr)
{
	return (u16)((unsigned int)ATOMIC_INC_RETURN(ctr) & RTW_SEQ_MASK);
}

/* the number the last draw gave, for a reader that only looks */
static inline u16 rtw_seq_last(ATOMIC_T *ctr)
{
	return (u16)((unsigned int)ATOMIC_READ(ctr) & RTW_SEQ_MASK);
}

/*
 * rtw_seq_peek - the number the next draw gives, if no other sender draws
 * first; it takes none
 *
 * For the starting sequence number of a block-ack request: after 4095
 * comes 0, never 4096, which has no place in the 12 bits the peer reads
 * and which the data path's window check would compare against.
 */
static inline u16 rtw_seq_peek(ATOMIC_T *ctr)
{
	return (u16)(((unsigned int)ATOMIC_READ(ctr) + 1u) & RTW_SEQ_MASK);
}

/*
 * A draw as the counter's value, of which the sequence number is the low
 * 12 bits (rtw_seq_of()): two draws compare without the wrap of the 12
 * bits, for as long as fewer than 2^31 draws lie between them.
 */
static inline unsigned int rtw_seq_draw(ATOMIC_T *ctr)
{
	return (unsigned int)ATOMIC_INC_RETURN(ctr);
}

static inline u16 rtw_seq_of(unsigned int draw)
{
	return (u16)(draw & RTW_SEQ_MASK);
}

/* the draw the next rtw_seq_draw() gives, if no other sender draws first; it takes none */
static inline unsigned int rtw_seq_mark(ATOMIC_T *ctr)
{
	return (unsigned int)ATOMIC_READ(ctr) + 1u;
}

/*
 * The start of a TX block-ack session, as a draw: a frame drawn before it
 * was drawn before the session and goes out outside an aggregate. The
 * block-ack request sets it to the next draw (rtw_seq_mark()) and names
 * that draw's number as its starting sequence number.
 *
 * The senders of a station and TID draw and test without a common lock
 * (rtw_make_wlanhdr()): sender A draws 10, sender B draws 11 and tests
 * first. A start that B moved to the number after its own (12, as this
 * was) turned A's frame, drawn after the request, into one "before the
 * session", and A could move it back to 11. And a start of 12 bits
 * compared by the half of the numbers behind it took a frame drawn 2048
 * draws before it for one after it.
 *
 * So the start and the frames compare as draws, 32 bits, and the start is
 * moved forward only, to RTW_BA_START_LAG draws behind the newest: as far
 * behind as can be while two draws still compare (2^31), so a frame stays
 * in the session unless its sender took a quarter of the counter's range
 * of draws to test it, and the start does not move past the request until
 * a draw is that far past it.
 */
#define RTW_BA_START_LAG	0x40000000u

/*
 * rtw_ba_start_admit - may the frame of this draw go out in an aggregate
 * of the session that starts at *start
 *
 * Decided from the draw against the start as it is read, which then moves
 * forward only: a compare-and-swap that finds the start already as far as
 * this frame would move it, or farther (another sender, a new request),
 * leaves it there. The start is an ATOMIC_T: the ARMv6 target has no
 * compare-and-swap of 16 bits, and a draw needs the 32.
 */
static inline int rtw_ba_start_admit(ATOMIC_T *start, unsigned int draw)
{
	int cur = ATOMIC_READ(start);
	unsigned int to = draw - RTW_BA_START_LAG;
	int prev;

	if ((int)(draw - (unsigned int)cur) < 0)
		return 0;
	while ((int)(to - (unsigned int)cur) > 0) {
		prev = ATOMIC_CMPXCHG(start, cur, (int)to);
		if (prev == cur)
			break;
		cur = prev;
	}
	return 1;
}

#endif /* __RTW_SEQ_H_ */
