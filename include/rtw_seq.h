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
 * Needs ATOMIC_T, ATOMIC_INC_RETURN(), ATOMIC_READ() and u16 from the
 * includer.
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

#endif /* __RTW_SEQ_H_ */
