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

#endif /* __RTW_MGNT_AGG_H_ */
