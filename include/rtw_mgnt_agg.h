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
 * Needs u32, u64 and bool from the includer.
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
 * The backlog of a sender that offers more than the air takes: what the
 * management buffers out of the pool hold. Frames are placed in them only
 * below a bound; the ones that arrive beyond it wait in the driver, each
 * still its sender's (xmit_priv.mon_pend, below). A buffer used to hold one
 * frame's room at most (@one bytes), so the pool of @nr buffers was the
 * bound: nr * one bytes. A shared transfer can hold several times that. The
 * bound stays where it was, in bytes: every buffer out of the pool counts as
 * @one, and a shared transfer adds what it holds beyond that
 * (rtw_mgnt_agg_over()).
 */

/* bytes a transfer of @tail bytes holds beyond one frame's room */
static inline u32 rtw_mgnt_agg_over(u32 tail, u32 one)
{
	return tail > one ? tail - one : 0;
}

/*
 * rtw_mgnt_agg_backlog_full - place no more frames?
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
 * rtw_mgnt_agg_backlog_room - place frames again?
 * @wake: free buffers the frames that wait are held back for
 *
 * True when the backlog is @wake buffers' room below the bound. With
 * nothing shared this is @wake free buffers.
 */
static inline bool rtw_mgnt_agg_backlog_room(u32 free, u32 over, u32 one, u32 wake)
{
	return free >= wake && over <= (free - wake) * one;
}

/*
 * rtw_mgnt_agg_backlog_take - are the frames that wait placed again?
 * @room: rtw_mgnt_agg_backlog_room(), and as many free frames
 * @full: rtw_mgnt_agg_backlog_full(), or no free frame
 * @inflight: management transfers on the bus
 *
 * With room, and that is what they wait for while transfers are on the
 * bus: each brings a buffer back, and the frames are taken once for a batch
 * of buffers instead of once for each. With none on the bus nothing is on
 * its way: the buffers out of the pool are kept by somebody, for as long as
 * they like. Then whatever room there is is used, and only a backlog that
 * is full waits, for the buffer whose return ends that.
 */
static inline bool rtw_mgnt_agg_backlog_take(bool room, bool full, u32 inflight)
{
	return room || (!inflight && !full);
}

/*
 * Injected frames that wait in the driver (xmit_priv.mon_pend).
 *
 * A sender that offers more than the air takes has to be held back. The
 * driver used to stop the netdev queue and leave the frames to the qdisc,
 * and the default qdisc of most hosts (fq_codel) drops what waits in it for
 * more than a few milliseconds, without telling the sender. So the netdev
 * queue is not stopped any more: a frame the pool has no room for is kept
 * here, as mac80211 keeps the frames of a queue the driver stopped. It stays
 * charged to its socket until it is copied into a management buffer, and
 * that charge is the backpressure: a sender whose send buffer is used up
 * blocks, or gets EAGAIN from a non-blocking socket, whatever qdisc the
 * netdev has, and with none (the monitor vif).
 *
 * The xmit tasklet takes the frames when the pool has room for a batch of
 * them (rtw_mgnt_agg_backlog_take()). Frames reach the bus in the order
 * they were taken: while frames wait, or the tasklet holds one it took off
 * the queue, a frame that arrives waits behind them.
 */

/*
 * rtw_mgnt_agg_pend - does an injected frame that arrives wait in the driver?
 * @active: frames wait, or the tasklet is placing one that did
 * @full: rtw_mgnt_agg_backlog_full(), or no free frame
 */
static inline bool rtw_mgnt_agg_pend(bool active, bool full)
{
	return active || full;
}

/*
 * rtw_mgnt_agg_pend_wait - may an injected frame wait in the driver at all?
 * @running: its netdev is running (netif_running())
 *
 * A netdev that closes drops the frames that wait for it and may then be
 * freed (a monitor vif that is deleted). A frame of its that waited from
 * then on would point to it for as long as it waits. The stack clears
 * "running" before it calls the netdev's stop function, so a frame that is
 * tested under the lock of the queue is either seen there by the stop
 * function or sees that the netdev is closing.
 */
static inline bool rtw_mgnt_agg_pend_wait(bool running)
{
	return running;
}

/*
 * rtw_mgnt_agg_pend_kick - start the tasklet for the frames that wait?
 * @draining: the tasklet is at them now
 * @take: rtw_mgnt_agg_backlog_take()
 * @can_tx: transmission is on
 *
 * With transmission off it drops them: a frame that waited for a device that
 * stopped would keep its sender blocked.
 *
 * Not while the tasklet is at them. Every frame it places frees something
 * (the frame's xmit frame at once, a buffer when the device refuses the
 * transfer), and a start from there is a run that finds what the run under
 * way has just left. The tasklet asks once more when it is through, with
 * @draining false, for what came back or arrived on other CPUs meanwhile.
 */
static inline bool rtw_mgnt_agg_pend_kick(bool active, bool draining, bool take, bool can_tx)
{
	return active && !draining && (take || !can_tx);
}

/*
 * The bounds on the frames that wait, for senders whose send buffers
 * together allow more (one socket's default allows a few hundred small
 * frames): @max frames, and @max_bytes of memory, which is what the frames
 * pin for as long as the bus takes nothing. The number alone lets large
 * frames pin several times what small ones do. Beyond either, a netdev with
 * a qdisc is stopped and hands the frame back to it; one without drops the
 * frame and returns NET_XMIT_DROP, which the sender sees as ENOBUFS. A
 * stopped queue runs again when the frames are down to half of both.
 */

/*
 * rtw_mgnt_agg_pend_over - is the frame that arrives one too many?
 * @len: frames that wait
 * @bytes: memory they hold
 * @add: memory the frame holds
 *
 * A frame that arrives alone waits whatever its size: a bound it could not
 * get under would stop its netdev's queue with nothing left to start it.
 */
static inline bool rtw_mgnt_agg_pend_over(u32 len, u32 max, u32 bytes, u32 add, u32 max_bytes)
{
	return len >= max || (len && bytes + add > max_bytes);
}

static inline bool rtw_mgnt_agg_pend_wake(u32 len, u32 max, u32 bytes, u32 max_bytes)
{
	return len <= max / 2 && bytes <= max_bytes / 2;
}

/*
 * What sends the transfer that is collecting injected frames
 * (xmit_priv.mon_agg_open).
 */
#define RTW_MON_AGG_CLOSED	0	/* none is collecting */
#define RTW_MON_AGG_INFLIGHT	1	/* the next management buffer that comes back */
#define RTW_MON_AGG_HELD	2	/* the hold timer; a buffer that comes back does not */

/*
 * rtw_mgnt_agg_hold - keep a frame that would go out alone, for company?
 * @gap_ns: time since the injected frame before it arrived
 * @hold_ns: the longest a frame may be kept; 0: never
 *
 * A sender that is the limit itself (the CPU, not the air) never has a
 * transfer in flight to collect behind: each one completes before the next
 * frame arrives. Its frames share a transfer only if the first is kept for a
 * moment. That is worth the delay only when the next frame can be expected
 * within it: when the one before came less than hold_ns ago. The first frame
 * of a burst and frames paced slower than that are never kept.
 */
static inline bool rtw_mgnt_agg_hold(u64 gap_ns, u32 hold_ns)
{
	return hold_ns && gap_ns < hold_ns;
}

/*
 * rtw_mgnt_agg_first_kind - the transfer a frame in a buffer of its own opens
 * @open: the kind that is collecting now
 * @out: management buffers out of the pool, the frame's own included
 * @inflight: frames collect behind transfers in flight when more than this
 *	many buffers are out
 * @hold: the frame may be kept for company (rtw_mgnt_agg_hold())
 *
 * RTW_MON_AGG_CLOSED: none, the frame goes out alone. Transfers in flight
 * come first: one of them sends the frames sooner than the timer would.
 */
static inline u32 rtw_mgnt_agg_first_kind(u32 open, u32 out, u32 inflight, bool hold)
{
	if (open != RTW_MON_AGG_CLOSED)
		return RTW_MON_AGG_CLOSED;
	if (out > inflight)
		return RTW_MON_AGG_INFLIGHT;
	return hold ? RTW_MON_AGG_HELD : RTW_MON_AGG_CLOSED;
}

/*
 * rtw_mgnt_agg_stranded - nothing is left to send a transfer just opened?
 * @inflight: management transfers on the bus, read after the kind was
 *	published
 *
 * The transfers that were on the bus when this one was opened behind them
 * may all have completed before they could see it. A buffer that is out of
 * the pool without being on the bus is not counted on: it comes back when
 * its keeper pleases. One that is kept has its timer.
 */
static inline bool rtw_mgnt_agg_stranded(u32 open, u32 inflight)
{
	return open == RTW_MON_AGG_INFLIGHT && !inflight;
}

/*
 * A management buffer came back: does that send the collecting transfer?
 * Not one that is kept for company: transfers in flight come back at times
 * that have nothing to do with the hold and would end it early.
 */
static inline bool rtw_mgnt_agg_return_sends(u32 open)
{
	return open == RTW_MON_AGG_INFLIGHT;
}

/* what the hold timer does when it fires */
#define RTW_MGNT_AGG_TIMEOUT_NONE	0	/* nothing is kept: it left full, or was never this timer's */
#define RTW_MGNT_AGG_TIMEOUT_SEND	1
#define RTW_MGNT_AGG_TIMEOUT_DROP	2	/* transmission ended during the hold */

static inline u32 rtw_mgnt_agg_timeout(u32 open, bool can_tx)
{
	if (open != RTW_MON_AGG_HELD)
		return RTW_MGNT_AGG_TIMEOUT_NONE;
	return can_tx ? RTW_MGNT_AGG_TIMEOUT_SEND : RTW_MGNT_AGG_TIMEOUT_DROP;
}

#endif /* __RTW_MGNT_AGG_H_ */
