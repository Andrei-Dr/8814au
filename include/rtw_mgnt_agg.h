/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Injected management frames that share a bus transfer: where each frame
 * goes in the buffer and when the transfer has to leave, without the driver
 * around it, so that tools/mgnt-agg-test can run it on the build host.
 *
 * The layout is the one the USB data path builds for its aggregates
 * (rtl8814au_xmitframe_complete()):
 *
 *   first frame: descriptor, packet offset, frame   (first_off + len bytes)
 *   later ones:  descriptor, frame, each on an 8-byte boundary
 *
 * and it keeps that path's limit on the descriptors that start in one bus
 * packet. As there, the count starts after the first frame: the packet the
 * first descriptor is in takes desc_per_pkt more, every later packet takes
 * desc_per_pkt.
 *
 * Needs u32 and bool from the includer.
 */
#ifndef __RTW_MGNT_AGG_H_
#define __RTW_MGNT_AGG_H_

struct rtw_mgnt_agg_layout {
	u32	tail;		/* bytes used in the buffer */
	u32	bulk_end;	/* end of the bus packet the next descriptor starts in */
	u32	desc_cnt;	/* descriptors counted in that bus packet */
};

static inline u32 rtw_mgnt_agg_rnd8(u32 v)
{
	return (v + 7) & ~(u32)7;
}

/*
 * rtw_mgnt_agg_can_share - could a second frame of the same length follow?
 * @first_off: bytes ahead of the first frame (descriptor and packet offset)
 * @desc: size of a descriptor
 * @len: length of the frame
 * @size: size of the buffer
 *
 * A frame that one of its own size cannot join gains nothing from waiting
 * for company.
 */
static inline bool rtw_mgnt_agg_can_share(u32 first_off, u32 desc, u32 len, u32 size)
{
	return rtw_mgnt_agg_rnd8(rtw_mgnt_agg_rnd8(first_off + len) + desc + len) <= size;
}

/*
 * rtw_mgnt_agg_layout_open - a transfer that holds its first frame
 * @bulk: size of a bus packet
 */
static inline void rtw_mgnt_agg_layout_open(struct rtw_mgnt_agg_layout *l, u32 first_off,
					    u32 len, u32 bulk)
{
	l->tail = first_off + len;
	l->desc_cnt = 0;
	l->bulk_end = (rtw_mgnt_agg_rnd8(l->tail) / bulk + 1) * bulk;
}

/* offset of the next frame's descriptor */
static inline u32 rtw_mgnt_agg_layout_next(const struct rtw_mgnt_agg_layout *l)
{
	return rtw_mgnt_agg_rnd8(l->tail);
}

/* does a further frame of len bytes fit behind the others? */
static inline bool rtw_mgnt_agg_layout_fits(const struct rtw_mgnt_agg_layout *l, u32 desc,
					    u32 len, u32 size)
{
	return rtw_mgnt_agg_rnd8(rtw_mgnt_agg_layout_next(l) + desc + len) <= size;
}

/*
 * rtw_mgnt_agg_layout_add - the frame that fits was put at layout_next()
 * @frames: frames in the transfer, this one included
 * @max_frames: most frames a transfer may carry
 * @desc_per_pkt: most descriptors that may start in one bus packet
 *
 * Returns true when the transfer has to leave before another frame is added.
 */
static inline bool rtw_mgnt_agg_layout_add(struct rtw_mgnt_agg_layout *l, u32 desc, u32 len,
					   u32 bulk, u32 desc_per_pkt, u32 frames,
					   u32 max_frames)
{
	u32 next;

	l->tail = rtw_mgnt_agg_layout_next(l) + desc + len;
	next = rtw_mgnt_agg_layout_next(l);

	if (frames >= max_frames)
		return true;
	if (next < l->bulk_end) {
		if (++l->desc_cnt == desc_per_pkt)
			return true;
	} else {
		l->desc_cnt = 0;
		l->bulk_end = (next / bulk + 1) * bulk;
	}

	return false;
}

/*
 * The backlog of a sender that offers more than the air takes. The driver
 * has no queue of its own for injected frames: what it holds is what the
 * management buffers out of the pool hold, and the netdev queue stops when
 * they hold enough. A buffer used to hold one frame's room at most (@one
 * bytes), so the pool of @nr buffers was the bound: nr * one bytes. A shared
 * transfer can hold several times that. The bound stays where it was, in
 * bytes: every buffer out of the pool counts as @one, and a shared transfer
 * adds what it holds beyond that (rtw_mgnt_agg_over()).
 */

/* bytes a transfer of @tail bytes holds beyond one frame's room */
static inline u32 rtw_mgnt_agg_over(u32 tail, u32 one)
{
	return tail > one ? tail - one : 0;
}

/*
 * rtw_mgnt_agg_backlog_full - stop taking frames?
 * @free: buffers in the pool
 * @over: sum of rtw_mgnt_agg_over() of the buffers out of the pool
 *
 * True when the room the free buffers stand for is used up by what the
 * shared transfers hold beyond theirs; always with an empty pool. With
 * nothing shared this is the empty pool alone.
 */
static inline bool rtw_mgnt_agg_backlog_full(u32 free, u32 over, u32 one)
{
	return over >= free * one;
}

/*
 * rtw_mgnt_agg_backlog_room - take frames again?
 * @wake: free buffers a stopped queue waits for
 *
 * True when the backlog is @wake buffers' room below the bound. With
 * nothing shared this is @wake free buffers.
 */
static inline bool rtw_mgnt_agg_backlog_room(u32 free, u32 over, u32 one, u32 wake)
{
	return free >= wake && over <= (free - wake) * one;
}

#endif /* __RTW_MGNT_AGG_H_ */
