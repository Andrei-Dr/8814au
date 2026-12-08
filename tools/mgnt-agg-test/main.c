// SPDX-License-Identifier: GPL-2.0
/*
 * Shared-transfer tests: usage mgnt_agg_test [iterations [seed]]
 * Runs the fixed cases of the layout, of the backlog bound and of the hold,
 * then that many random transfers, each checked against the list of
 * descriptor offsets it produced, and a twentieth as many runs of a model of
 * the driver around the header's decisions (test_machine()).
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;

#include "rtw_mgnt_agg.h"

/*
 * The 8814AU values (TXDESC_SIZE, TXDESC_OFFSET, MAX_TX_AGG_PACKET_NUMBER,
 * WLAN_HDR_A3_LEN): descriptor, descriptor plus packet offset, frames per
 * transfer, and the room rtl8814au_mgnt_agg_reserve() asks for at least. The
 * driver's headers do not compile here, so they are repeated.
 */
#define DESC		40
#define FIRST_OFF	48
#define MAX_FRAMES	255
#define HDR_ROOM	24

/* as rtl8814au_mgnt_agg_reserve(): a short frame still needs room for a header */
static bool fits(const struct rtw_mgnt_agg_layout *l, u32 len, u32 size)
{
	return rtw_mgnt_agg_layout_fits(l, DESC, len < HDR_ROOM ? HDR_ROOM : len, size);
}

static unsigned long t_checks, t_failures;

#define CHECK(cond) \
	do { \
		t_checks++; \
		if (!(cond)) { \
			t_failures++; \
			fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond); \
		} \
	} while (0)

static u64 rnd_state;

static u32 rnd(void)
{
	rnd_state = rnd_state * 6364136223846793005ULL + 1442695040888963407ULL;
	return (u32)(rnd_state >> 33);
}

/* descriptors, the first one excepted, that start in the bus packet of offset at */
static u32 starts_in_packet(const u32 *off, u32 n, u32 at, u32 bulk)
{
	u32 i, cnt = 0;

	for (i = 1; i < n; i++)
		if (off[i] / bulk == at / bulk)
			cnt++;
	return cnt;
}

/*
 * Fill a transfer with frames of one length until it is full or the next
 * frame does not fit; returns the number of frames and the bytes used.
 */
static u32 fill(u32 len, u32 size, u32 bulk, u32 dpp, u32 *used)
{
	struct rtw_mgnt_agg_layout l;
	u32 frames = 1;

	rtw_mgnt_agg_layout_open(&l, FIRST_OFF, len, bulk);
	while (fits(&l, len, size)) {
		frames++;
		if (rtw_mgnt_agg_layout_add(&l, DESC, len, bulk, dpp, frames, MAX_FRAMES))
			break;
	}
	*used = l.tail;
	return frames;
}

static void test_fixed(void)
{
	struct rtw_mgnt_agg_layout l;
	u32 used;

	/* five 1480-byte frames in 7680 bytes: 48 + 1480, then four of 40 + 1480 */
	CHECK(fill(1480, 7680, 512, 3, &used) == 5);
	CHECK(used == 7608);
	/* four of 1500 */
	CHECK(fill(1500, 7680, 512, 3, &used) == 4);
	CHECK(used == 6180);
	/* the longest frame the entry takes still gets company */
	CHECK(fill(2000, 7680, 512, 3, &used) == 3);
	/* in 2048 bytes a 1480-byte frame is alone and is not kept at all */
	CHECK(fill(1480, 2048, 512, 3, &used) == 1);
	CHECK(!rtw_mgnt_agg_can_share(FIRST_OFF, DESC, 1480, 2048));
	CHECK(rtw_mgnt_agg_can_share(FIRST_OFF, DESC, 1480, 7680));
	/* the largest pair that fits in 2048: 48 + len rounded, 40 + len */
	CHECK(rtw_mgnt_agg_can_share(FIRST_OFF, DESC, 976, 2048));
	CHECK(!rtw_mgnt_agg_can_share(FIRST_OFF, DESC, 984, 2048));

	/*
	 * 100-byte frames, three descriptors a packet: the first packet takes
	 * the first descriptor and three more (0, 152, 296, 440), the second
	 * 584, 728 and 872, and a fourth one there (1016) is not allowed.
	 */
	CHECK(fill(100, 7680, 512, 3, &used) == 7);
	CHECK(used == 1012);

	/* the frame count limit ends a transfer of frames that each fill a packet */
	rtw_mgnt_agg_layout_open(&l, FIRST_OFF, 472, 512);
	CHECK(rtw_mgnt_agg_layout_next(&l) == 520);
	CHECK(!rtw_mgnt_agg_layout_add(&l, DESC, 472, 512, 3, 2, 3));
	CHECK(rtw_mgnt_agg_layout_add(&l, DESC, 472, 512, 3, 3, 3));

	/* a first frame that ends on the packet boundary: the next packet counts from zero */
	rtw_mgnt_agg_layout_open(&l, FIRST_OFF, 464, 512);
	CHECK(rtw_mgnt_agg_layout_next(&l) == 512);
	CHECK(l.bulk_end == 1024);
	CHECK(!rtw_mgnt_agg_layout_add(&l, DESC, 60, 512, 3, 2, MAX_FRAMES));
	CHECK(!rtw_mgnt_agg_layout_add(&l, DESC, 60, 512, 3, 3, MAX_FRAMES));
	CHECK(rtw_mgnt_agg_layout_add(&l, DESC, 60, 512, 3, 4, MAX_FRAMES));

	/*
	 * a first frame that ends less than 8 bytes short of the boundary: the
	 * next descriptor starts in the next packet all the same, and that
	 * packet takes three (512, 616, 720), not a fourth at 824
	 */
	rtw_mgnt_agg_layout_open(&l, FIRST_OFF, 460, 512);
	CHECK(l.tail == 508);
	CHECK(rtw_mgnt_agg_layout_next(&l) == 512);
	CHECK(l.bulk_end == 1024);
	CHECK(!rtw_mgnt_agg_layout_add(&l, DESC, 60, 512, 3, 2, MAX_FRAMES));
	CHECK(!rtw_mgnt_agg_layout_add(&l, DESC, 60, 512, 3, 3, MAX_FRAMES));
	CHECK(rtw_mgnt_agg_layout_add(&l, DESC, 60, 512, 3, 4, MAX_FRAMES));
}

/*
 * The bound on the backlog, with the driver's values: 32 buffers, 2048 bytes
 * of room for one frame, a stopped queue wakes with 8 buffers' room.
 */
static void test_backlog(void)
{
	u32 free, used;

	CHECK(rtw_mgnt_agg_over(100, 2048) == 0);
	CHECK(rtw_mgnt_agg_over(2048, 2048) == 0);
	CHECK(rtw_mgnt_agg_over(2049, 2048) == 1);
	CHECK(rtw_mgnt_agg_over(7608, 2048) == 5560);

	/* nothing shared: the empty pool stops, 8 free buffers wake, as before */
	for (free = 0; free <= 32; free++) {
		CHECK(rtw_mgnt_agg_backlog_full(free, 0, 2048) == (free == 0));
		CHECK(rtw_mgnt_agg_backlog_room(free, 0, 2048, 8) == (free >= 8));
	}

	/*
	 * A stopped queue takes frames again with room, as before; with no
	 * transfer on the bus it does not wait for room that nothing will
	 * bring, and takes them unless the backlog is full.
	 */
	CHECK(rtw_mgnt_agg_backlog_take(true, false, 5));
	CHECK(rtw_mgnt_agg_backlog_take(true, false, 0));
	CHECK(!rtw_mgnt_agg_backlog_take(false, false, 1));
	CHECK(rtw_mgnt_agg_backlog_take(false, false, 0));
	CHECK(!rtw_mgnt_agg_backlog_take(false, true, 0));
	CHECK(!rtw_mgnt_agg_backlog_take(false, true, 3));

	/* a frame waits in the driver behind the ones that wait, and when the backlog is full */
	CHECK(!rtw_mgnt_agg_pend(false, false));
	CHECK(rtw_mgnt_agg_pend(true, false));
	CHECK(rtw_mgnt_agg_pend(false, true));
	/* the tasklet takes them when a stopped queue would take frames, or drops them with transmission off */
	CHECK(!rtw_mgnt_agg_pend_kick(false, false, true, true));
	CHECK(!rtw_mgnt_agg_pend_kick(false, false, false, false));
	CHECK(rtw_mgnt_agg_pend_kick(true, false, true, true));
	CHECK(!rtw_mgnt_agg_pend_kick(true, false, false, true));
	CHECK(rtw_mgnt_agg_pend_kick(true, false, false, false));
	/* and is not started for them while it is at them */
	CHECK(!rtw_mgnt_agg_pend_kick(true, true, true, true));
	CHECK(!rtw_mgnt_agg_pend_kick(true, true, false, false));
	/* their bounds, and where a netdev queue that stopped at one runs again */
	CHECK(!rtw_mgnt_agg_pend_over(2047, 2048, 0, 768, 1 << 20));
	CHECK(rtw_mgnt_agg_pend_over(2048, 2048, 0, 768, 1 << 20));
	CHECK(!rtw_mgnt_agg_pend_over(400, 2048, (1 << 20) - 2304, 2304, 1 << 20));
	CHECK(rtw_mgnt_agg_pend_over(400, 2048, (1 << 20) - 2303, 2304, 1 << 20));
	/* a frame that is alone waits, whatever it holds */
	CHECK(!rtw_mgnt_agg_pend_over(0, 2048, 0, (1 << 20) + 1, 1 << 20));
	CHECK(rtw_mgnt_agg_pend_over(1, 2048, 1, 1 << 20, 1 << 20));
	CHECK(rtw_mgnt_agg_pend_wake(1024, 2048, 1 << 19, 1 << 20));
	CHECK(!rtw_mgnt_agg_pend_wake(1025, 2048, 1 << 19, 1 << 20));
	CHECK(!rtw_mgnt_agg_pend_wake(1024, 2048, (1 << 19) + 1, 1 << 20));
	CHECK(rtw_mgnt_agg_pend_wake(0, 2048, 0, 1 << 20));

	/* one buffer's room is used up by exactly that many bytes beyond another's */
	CHECK(!rtw_mgnt_agg_backlog_full(1, 2047, 2048));
	CHECK(rtw_mgnt_agg_backlog_full(1, 2048, 2048));
	CHECK(rtw_mgnt_agg_backlog_room(9, 2048, 2048, 8));
	CHECK(!rtw_mgnt_agg_backlog_room(9, 2049, 2048, 8));
	CHECK(!rtw_mgnt_agg_backlog_room(8, 1, 2048, 8));
	CHECK(!rtw_mgnt_agg_backlog_room(7, 0, 2048, 8));

	/*
	 * Transfers of five 1480-byte frames (7608 bytes): eight of them out
	 * leave room, the ninth stops the queue, where 32 single frames did.
	 * It wakes when three have come back.
	 */
	CHECK(fill(1480, 7680, 512, 3, &used) == 5 && used == 7608);
	CHECK(!rtw_mgnt_agg_backlog_full(32 - 8, 8 * rtw_mgnt_agg_over(used, 2048), 2048));
	CHECK(rtw_mgnt_agg_backlog_full(32 - 9, 9 * rtw_mgnt_agg_over(used, 2048), 2048));
	CHECK(!rtw_mgnt_agg_backlog_room(32 - 7, 7 * rtw_mgnt_agg_over(used, 2048), 2048, 8));
	CHECK(rtw_mgnt_agg_backlog_room(32 - 6, 6 * rtw_mgnt_agg_over(used, 2048), 2048, 8));

	/* whatever is shared, a full backlog is never more than the old pool's bytes plus one transfer */
	for (free = 0; free <= 32; free++) {
		u32 over;

		for (over = 0; over <= 32 * 5632; over += 8) {
			u32 held = (32 - free) * 2048 + over;

			if (!rtw_mgnt_agg_backlog_full(free, over, 2048))
				CHECK(held < 32 * 2048);
			else
				CHECK(held >= 32 * 2048);
			/* a queue that may wake is not full */
			if (rtw_mgnt_agg_backlog_room(free, over, 2048, 8))
				CHECK(held <= (32 - 8) * 2048);
			else
				CHECK(held > (32 - 8) * 2048);
		}
	}
}

/* keeping a frame that would go out alone */
static void test_hold(void)
{
	/* off */
	CHECK(!rtw_mgnt_agg_hold(0, 0));
	CHECK(!rtw_mgnt_agg_hold(100, 0));
	/* the frame before came within the hold: the next one can be expected within it */
	CHECK(rtw_mgnt_agg_hold(0, 300000));
	CHECK(rtw_mgnt_agg_hold(299999, 300000));
	/* paced at the hold or slower, and the first frame of a burst: never kept */
	CHECK(!rtw_mgnt_agg_hold(300000, 300000));
	CHECK(!rtw_mgnt_agg_hold(1000000000ULL, 300000));
	/* a gap that reads negative (two senders raced on the arrival time) keeps nothing */
	CHECK(!rtw_mgnt_agg_hold((u64)-5LL, 300000));
	/* a gap past 32 bits is not cut down to a short one */
	CHECK(!rtw_mgnt_agg_hold(0x100000000ULL + 10, 300000));
}

/* one random transfer, checked against the offsets it produced */
static void test_random(void)
{
	static const u32 sizes[] = { 2048, 4096, 7680, 20480 };
	static const u32 bulks[] = { 64, 512, 1024 };
	struct rtw_mgnt_agg_layout l;
	u32 off[MAX_FRAMES + 1], end[MAX_FRAMES + 1];
	u32 size = sizes[rnd() % 4], bulk = bulks[rnd() % 3];
	u32 dpp = 2 + rnd() % 14, max_frames = 2 + rnd() % (MAX_FRAMES - 1);
	u32 maxlen = (rnd() & 1) ? 120 : 2000;
	u32 len = 10 + rnd() % (maxlen - 9), n = 1, i;
	bool full = false;

	/* such a frame is not kept as the first of a transfer */
	if (!rtw_mgnt_agg_can_share(FIRST_OFF, DESC, len, size))
		return;

	rtw_mgnt_agg_layout_open(&l, FIRST_OFF, len, bulk);
	off[0] = 0;
	end[0] = l.tail;
	CHECK(l.tail == FIRST_OFF + len);

	while (!full) {
		u32 at;

		len = 10 + rnd() % (maxlen - 9);
		if (!fits(&l, len, size))
			break;
		at = rtw_mgnt_agg_layout_next(&l);
		/* a descriptor may start here: the packet is not full of them */
		CHECK(starts_in_packet(off, n, at, bulk) < dpp);
		off[n] = at;
		end[n] = at + DESC + len;
		n++;
		full = rtw_mgnt_agg_layout_add(&l, DESC, len, bulk, dpp, n, max_frames);
		CHECK(l.tail == end[n - 1]);
		if (full)
			/* for one of the two reasons, and no other */
			CHECK(n == max_frames ||
			      starts_in_packet(off, n, rtw_mgnt_agg_layout_next(&l), bulk) == dpp);
		else
			CHECK(n < max_frames &&
			      starts_in_packet(off, n, rtw_mgnt_agg_layout_next(&l), bulk) < dpp);
	}

	CHECK(n <= max_frames);
	CHECK(l.tail <= size);
	for (i = 0; i < n; i++) {
		CHECK(off[i] % 8 == 0);
		CHECK(end[i] <= size);
		if (i) {
			/* behind the frame before it, with less than 8 bytes between */
			CHECK(off[i] >= end[i - 1]);
			CHECK(off[i] - end[i - 1] < 8);
			/* the room that was cleared for a short frame's header is inside the buffer */
			CHECK(off[i] + DESC + HDR_ROOM <= size);
			CHECK(starts_in_packet(off, n, off[i], bulk) <= dpp);
		}
	}
}

/* which transfer a frame in a buffer of its own opens, and what ends one */
static void test_kinds(void)
{
	/* behind transfers in flight from the third buffer out on, asked to hold or not */
	CHECK(rtw_mgnt_agg_first_kind(RTW_MON_AGG_CLOSED, 2, 2, false) == RTW_MON_AGG_CLOSED);
	CHECK(rtw_mgnt_agg_first_kind(RTW_MON_AGG_CLOSED, 3, 2, false) == RTW_MON_AGG_INFLIGHT);
	CHECK(rtw_mgnt_agg_first_kind(RTW_MON_AGG_CLOSED, 3, 2, true) == RTW_MON_AGG_INFLIGHT);
	/* with fewer out, only for company */
	CHECK(rtw_mgnt_agg_first_kind(RTW_MON_AGG_CLOSED, 1, 2, true) == RTW_MON_AGG_HELD);
	CHECK(rtw_mgnt_agg_first_kind(RTW_MON_AGG_CLOSED, 2, 2, true) == RTW_MON_AGG_HELD);
	CHECK(rtw_mgnt_agg_first_kind(RTW_MON_AGG_CLOSED, 1, 2, false) == RTW_MON_AGG_CLOSED);
	/* never a second one */
	CHECK(rtw_mgnt_agg_first_kind(RTW_MON_AGG_INFLIGHT, 9, 2, true) == RTW_MON_AGG_CLOSED);
	CHECK(rtw_mgnt_agg_first_kind(RTW_MON_AGG_HELD, 1, 2, true) == RTW_MON_AGG_CLOSED);

	/* no transfer is on the bus: none will come back and send it */
	CHECK(rtw_mgnt_agg_stranded(RTW_MON_AGG_INFLIGHT, 0));
	CHECK(!rtw_mgnt_agg_stranded(RTW_MON_AGG_INFLIGHT, 1));
	CHECK(!rtw_mgnt_agg_stranded(RTW_MON_AGG_HELD, 0));
	CHECK(!rtw_mgnt_agg_stranded(RTW_MON_AGG_CLOSED, 0));

	CHECK(rtw_mgnt_agg_return_sends(RTW_MON_AGG_INFLIGHT));
	CHECK(!rtw_mgnt_agg_return_sends(RTW_MON_AGG_HELD));
	CHECK(!rtw_mgnt_agg_return_sends(RTW_MON_AGG_CLOSED));

	CHECK(rtw_mgnt_agg_timeout(RTW_MON_AGG_HELD, true) == RTW_MGNT_AGG_TIMEOUT_SEND);
	CHECK(rtw_mgnt_agg_timeout(RTW_MON_AGG_HELD, false) == RTW_MGNT_AGG_TIMEOUT_DROP);
	CHECK(rtw_mgnt_agg_timeout(RTW_MON_AGG_INFLIGHT, true) == RTW_MGNT_AGG_TIMEOUT_NONE);
	CHECK(rtw_mgnt_agg_timeout(RTW_MON_AGG_CLOSED, false) == RTW_MGNT_AGG_TIMEOUT_NONE);
}

/*
 * A model of the driver around the header's decisions: the pool of management
 * buffers, the transfer that is collecting, the transfers in flight, the
 * xmit tasklet, the hold timer and the netdev queue, driven by random events.
 * It does what rtw_monitor_xmit_entry(), rtw_mon_pend_drain(),
 * rtw_free_xmitbuf_ext(), rtw_mon_agg_hold_timeout() and the 8814AU
 * mgnt_agg_* functions do with the answers of the header, and checks what
 * must hold whatever the order of events: frames reach the bus in the order
 * they were taken, also the ones that waited in the driver; a transfer that
 * collects and a frame that waits always have something left to send them;
 * the backlog keeps its bound; the frames that wait keep theirs, and a
 * netdev queue that stopped at it is woken; no frame waits for a netdev that
 * closed; and every buffer comes back.
 *
 * The xmit tasklet runs beside everything else, on another CPU: its run is a
 * series of steps here (a frame is taken off the ones that wait; the frame is
 * placed or put back), and any other event may come between two of them.
 */
#define M_NR		32	/* NR_XMIT_EXTBUFF */
#define M_ONE		2048	/* XMIT_EXTBUF_ALLOC_SZ */
#define M_SHARE		7680	/* XMIT_EXTBUF_SHARE_SZ */
#define M_WAKE		8	/* RTW_MON_TXQ_WAKE_FREE */
#define M_INFLIGHT	2	/* RTL8814AU_MGNT_AGG_INFLIGHT */
#define M_PEND		24	/* RTW_MON_PEND_MAX, small enough to be reached */
/* RTW_MON_PEND_MAX_BYTES: the bound that large frames reach first (9 of 1480 bytes), where small ones reach M_PEND */
#define M_PEND_BYTES	16384
#define M_TRUESIZE(len)	(256 + (len))	/* what a frame of len bytes holds */
#define M_TRUESIZE_MAX	M_TRUESIZE(2000)
#define M_BUDGET	8	/* RTW_MON_PEND_BUDGET */
#define M_BULK		512
#define M_DPP		3

/* why a collecting transfer left */
enum { M_FULL, M_NOROOM, M_RETURN, M_TIMER, M_STRANDED, M_ORDER };

struct m_buf {
	bool out;
	bool held;	/* out, kept by another user of the pool */
	u32 over;	/* xmit_buf.share_over */
	u32 n;		/* frames it carries */
	u32 bytes;	/* and bytes */
	u32 seq;	/* number of the first one */
	u32 last;	/* and of the last: a frame dropped on its way leaves a gap */
};

/* the netdevs that inject: the primary one has a qdisc to hand a frame back to, the monitor vif has none */
enum { M_PRIMARY, M_VIF, M_DEVS };

/* an injected frame that waits */
struct m_frame {
	u32 seq, len;
	u32 dev;
};

static struct {
	struct m_buf buf[M_NR];
	u32 free, over;			/* free_xmit_extbuf_cnt, mon_agg_over */
	u32 open;			/* mon_agg_open */
	int first;			/* buffer of mon_agg_first */
	struct rtw_mgnt_agg_layout l;
	u32 frames;
	u64 opened;			/* when the first frame of the transfer arrived */
	int flight[M_NR];		/* transfers on the bus, oldest first */
	u32 fl_head, fl_n;
	u32 held;			/* buffers out that are neither collecting nor on the bus */
	bool holders;			/* this run has such users of the pool */
	/* xmit_priv.mon_pend, oldest first; one more than the bound: the tasklet puts a frame back */
	struct m_frame pend[M_PEND + 1];
	u32 pend_head, pend_n;
	u32 pend_bytes;			/* mon_pend_bytes */
	bool active;			/* mon_pend_active */
	bool draining;			/* the tasklet is in rtw_mon_pend_drain() */
	bool took;			/* and holds a frame it took off the queue */
	bool ending;			/* or is through its loop, on its way out */
	bool placing;			/* the event under way is the tasklet placing that frame */
	bool self;			/* a free made while placing started the tasklet for the frames that wait */
	struct m_frame took_f;
	u32 budget;
	bool closed[M_DEVS];		/* the netdev is closing or closed (not netif_running()) */
	bool late;			/* the stack lets a transmit overlap the close (older kernels, on unregister) */
	u64 refused;			/* frames the monitor vif dropped at the bound, the sender told */
	bool tasklet, timer, stopped, up;
	u64 expiry, now, last;
	u32 hold_ns;
	u32 seq, bus_seq;		/* next frame taken, next frame the bus may see */
	u64 accepted, sent, dropped;
} m;

static bool m_room(void)
{
	return rtw_mgnt_agg_backlog_room(m.free, m.over, M_ONE, M_WAKE);
}

static bool m_full(void)
{
	return rtw_mgnt_agg_backlog_full(m.free, m.over, M_ONE);
}

/* rtw_mon_txq_take(): the transfers on the bus are the ones that will bring a buffer back */
static bool m_take(void)
{
	return rtw_mgnt_agg_backlog_take(m_room(), m_full(), m.fl_n);
}

/* rtw_mon_pend_kick() */
static void m_kick(void)
{
	if (!rtw_mgnt_agg_pend_kick(m.active, m.draining, m_take(), m.up))
		return;
	m.tasklet = true;
	if (m.placing)
		m.self = true;
}

/* rtw_free_xmitbuf_ext() */
static void m_free(int i)
{
	CHECK(m.buf[i].out);
	CHECK(m.over >= m.buf[i].over);
	m.over -= m.buf[i].over;
	m.buf[i].over = 0;
	m.buf[i].out = false;
	m.free++;
	m_kick();
	if (rtw_mgnt_agg_return_sends(m.open))
		m.tasklet = true;
}

/* a buffer is handed to the bus; with transmission off its frames are lost there */
static void m_submit(int i)
{
	CHECK(m.buf[i].seq >= m.bus_seq);
	m.bus_seq = m.buf[i].last + 1;
	if (!m.up) {
		m.dropped += m.buf[i].n;
		m_free(i);
		return;
	}
	m.sent += m.buf[i].n;
	CHECK(m.fl_n < M_NR);
	m.flight[(m.fl_head + m.fl_n++) % M_NR] = i;
	/* the xmit frame of the buffer's first frame is given back at once: rtw_free_xmitframe() */
	m_kick();
}

/* rtl8814au_mgnt_agg_xmit() */
static void m_xmit(int why)
{
	int i = m.first;

	CHECK(m.open != RTW_MON_AGG_CLOSED);
	if (m.open == RTW_MON_AGG_CLOSED)
		return;
	CHECK(m.buf[i].n == m.frames);
	CHECK(m.l.tail <= M_SHARE);
	if (m.open == RTW_MON_AGG_HELD) {
		/* only its timer, a full buffer or a frame that must not overtake sends it */
		CHECK(why == M_FULL || why == M_NOROOM || why == M_TIMER || why == M_ORDER);
		CHECK(m.now - m.opened <= m.hold_ns);
		/* and the timer only while transmission is on */
		CHECK(why != M_TIMER || m.up);
	} else {
		CHECK(why != M_TIMER);
	}
	m.open = RTW_MON_AGG_CLOSED;
	m.first = -1;
	m_submit(i);
}

/* the bus is done with its oldest transfer */
static void m_complete(void)
{
	int i;

	if (!m.fl_n)
		return;
	i = m.flight[m.fl_head];
	m.fl_head = (m.fl_head + 1) % M_NR;
	m.fl_n--;
	m_free(i);
}

/* the xmit tasklet starts: rtl8814au_mgnt_agg_flush(), then rtw_mon_pend_drain() as far as its loop */
static void m_tasklet(void)
{
	CHECK(!m.draining);
	m.tasklet = false;
	if (rtw_mgnt_agg_return_sends(m.open))
		m_xmit(M_RETURN);
	if (!m.active)
		return;
	m.draining = true;
	m.budget = M_BUDGET;
}

/* rtw_mon_agg_hold_timeout() */
static void m_timeout(void)
{
	int i = m.first;

	m.timer = false;
	switch (rtw_mgnt_agg_timeout(m.open, m.up)) {
	case RTW_MGNT_AGG_TIMEOUT_SEND:
		m_xmit(M_TIMER);
		break;
	case RTW_MGNT_AGG_TIMEOUT_DROP:
		CHECK(!m.up);
		CHECK(m.open == RTW_MON_AGG_HELD);
		m.dropped += m.frames;
		m.open = RTW_MON_AGG_CLOSED;
		m.first = -1;
		m_free(i);
		break;
	default:
		break;
	}
}

/*
 * Another user of the pool (a management frame of the driver's own) takes a
 * buffer and keeps it for a while before it frees it or hands it to the bus.
 * The driver has no such user that keeps one for long; the rules must not
 * depend on that.
 */
static void m_hold(void)
{
	int i;

	if (!m.free)
		return;
	for (i = 0; m.buf[i].out; i++)
		;
	m.buf[i].out = true;
	m.buf[i].held = true;
	m.buf[i].n = 0;
	m.buf[i].bytes = M_ONE;
	m.free--;
	m.held++;
}

static void m_unhold(bool to_bus)
{
	int i;

	if (!m.held)
		return;
	for (i = 0; !m.buf[i].held; i++)
		;
	m.buf[i].held = false;
	m.held--;
	if (to_bus && m.up) {
		CHECK(m.fl_n < M_NR);
		m.flight[(m.fl_head + m.fl_n++) % M_NR] = i;
	} else {
		m_free(i);
	}
}

/*
 * rtw_monitor_xmit_one(): place frame @seq in a transfer. False when no
 * buffer is free: the frame is not taken. race: buffers come back while the
 * first frame's transfer is opened.
 */
static bool m_one(u32 seq, u32 len, bool race)
{
	bool hold = false, inflight;
	u32 kind, over;
	int i;

	if (!m.up) {
		/* RTW_CANNOT_TX: counted as dropped */
		m.dropped++;
		return true;
	}

	if (m.hold_ns) {
		hold = rtw_mgnt_agg_hold(m.now - m.last, m.hold_ns);
		m.last = m.now;
	}

	/* rtw_mon_agg_append() */
	if (m.open != RTW_MON_AGG_CLOSED) {
		if (fits(&m.l, len, M_SHARE)) {
			struct m_buf *b = &m.buf[m.first];
			bool full;

			CHECK(seq > b->last);
			b->last = seq;
			b->n++;
			m.frames++;
			full = rtw_mgnt_agg_layout_add(&m.l, DESC, len, M_BULK, M_DPP, m.frames,
						       MAX_FRAMES);
			over = rtw_mgnt_agg_over(m.l.tail, M_ONE);
			m.over += over - b->over;
			b->over = over;
			b->bytes = m.l.tail;
			if (full)
				m_xmit(M_FULL);
			return true;
		}
		m_xmit(M_NOROOM);
	}

	if (!m.free)
		return false;
	for (i = 0; m.buf[i].out; i++)
		;
	m.buf[i].out = true;
	m.buf[i].n = 1;
	m.buf[i].bytes = FIRST_OFF + len;
	m.buf[i].seq = m.buf[i].last = seq;
	m.free--;

	inflight = M_NR - m.free > M_INFLIGHT || m.open != RTW_MON_AGG_CLOSED;
	if (inflight || hold) {
		/* rtw_mon_agg_first(), rtl8814au_mgnt_agg_open() */
		kind = rtw_mgnt_agg_first_kind(m.open, M_NR - m.free, M_INFLIGHT, hold);
		if (kind != RTW_MON_AGG_CLOSED &&
		    rtw_mgnt_agg_can_share(FIRST_OFF, DESC, len, M_SHARE)) {
			CHECK(m.open == RTW_MON_AGG_CLOSED);
			/* never kept for company unasked, or after a pause */
			CHECK(kind != RTW_MON_AGG_HELD || hold);
			rtw_mgnt_agg_layout_open(&m.l, FIRST_OFF, len, M_BULK);
			m.first = i;
			m.frames = 1;
			m.opened = m.now;
			/* these saw nothing collecting when they came back */
			while (race && m.fl_n && (rnd() & 3))
				m_complete();
			m.open = kind;
			if (rtw_mgnt_agg_stranded(kind, m.fl_n))
				m_xmit(M_STRANDED);
			if (m.open == RTW_MON_AGG_HELD) {
				m.timer = true;
				m.expiry = m.now + m.hold_ns;
			}
			return true;
		}
		if (m.open != RTW_MON_AGG_CLOSED)
			m_xmit(M_ORDER);
	}
	m_submit(i);
	return true;
}

#define M_PEND_SLOTS	(M_PEND + 1)

/* rtw_mon_pend_low() */
static bool m_pend_low(void)
{
	return rtw_mgnt_agg_pend_wake(m.pend_n, M_PEND, m.pend_bytes, M_PEND_BYTES);
}

/* rtw_mon_pend_add(): false when the frame is not taken */
static bool m_pend_add(u32 seq, u32 len, u32 dev)
{
	struct m_frame *f;

	if (!rtw_mgnt_agg_pend_wait(!m.closed[dev])) {
		/* dropped and counted: the frame was taken, and is gone */
		m.dropped++;
		return true;
	}
	if (rtw_mgnt_agg_pend_over(m.pend_n, M_PEND, m.pend_bytes, M_TRUESIZE(len), M_PEND_BYTES)) {
		if (dev == M_VIF) {
			/* NET_XMIT_DROP: the sender is told */
			m.refused++;
			return false;
		}
		/* NETDEV_TX_BUSY: the frame stays with the stack, the queue stops */
		m.stopped = true;
		if (m_pend_low())
			m.stopped = false;
		return false;
	}
	f = &m.pend[(m.pend_head + m.pend_n) % M_PEND_SLOTS];
	f->seq = seq;
	f->len = len;
	f->dev = dev;
	m.pend_n++;
	m.pend_bytes += M_TRUESIZE(len);
	m.active = true;
	m_kick();
	return true;
}

/* rtw_monitor_xmit_entry() */
static void m_arrive(u32 dev, u32 len, bool race)
{
	/* the stack calls neither a queue that is stopped nor, as a rule, a netdev that is closing */
	if (dev == M_PRIMARY && m.stopped)
		return;
	if (m.closed[dev] && !m.late)
		return;
	if (rtw_mgnt_agg_pend(m.active, m_full()) || !m_one(m.seq, len, race)) {
		if (!m_pend_add(m.seq, len, dev))
			return;
	}
	m.seq++;
	m.accepted++;
}

/* rtw_mon_pend_drain() returns: its last look, for what the flag kept from starting the tasklet */
static void m_drain_end(void)
{
	m.ending = false;
	m.draining = false;
#ifndef M_MUTANT_NO_LAST_LOOK
	m_kick();
#endif
	/* rtw_mon_txq_wake() */
	if (m.stopped && m_pend_low())
		m.stopped = false;
}

/* rtw_mon_pend_drain(), from the top of its loop to the frame in the tasklet's hands */
static void m_drain_take(void)
{
	if (m.up && m.pend_n) {
		if (m_full()) {
			m.ending = true;
			return;
		}
		if (!m.budget--) {
			m.tasklet = true;
			m.ending = true;
			return;
		}
	}
	if (!m.pend_n) {
		m.active = false;
		m.ending = true;
		return;
	}
	m.took_f = m.pend[m.pend_head];
	m.pend_head = (m.pend_head + 1) % M_PEND_SLOTS;
	m.pend_n--;
	m.pend_bytes -= M_TRUESIZE(m.took_f.len);
	m.took = true;
}

/* and from there to the end of the loop: the frame is dropped, placed, or put back */
static void m_drain_place(void)
{
	bool placed;

	m.took = false;
	if (!m.up) {
		/* transmission is off: nothing waits for it to come back */
		m.dropped++;
		return;
	}
	m.placing = true;
	placed = m_one(m.took_f.seq, m.took_f.len, false);
	m.placing = false;
	if (placed)
		return;
	/* the pool emptied under the test: the frame stays the oldest */
	m.pend_head = (m.pend_head + M_PEND_SLOTS - 1) % M_PEND_SLOTS;
	m.pend[m.pend_head] = m.took_f;
	m.pend_n++;
	m.pend_bytes += M_TRUESIZE(m.took_f.len);
	m.ending = true;
}

/* the tasklet gets on by one step; between two of them anything else may happen */
static void m_drain_step(void)
{
	if (m.ending)
		m_drain_end();
	else if (m.took)
		m_drain_place();
	else
		m_drain_take();
}

/*
 * rtw_mon_pend_purge(): netdev @dev closes and its frames are dropped; all
 * of them with M_DEVS (the bus side stops). netif_running() is false before
 * the netdev's stop function is called.
 */
static void m_purge(u32 dev)
{
	u32 i, n;

	if (dev < M_DEVS)
		m.closed[dev] = true;
#ifndef M_MUTANT_PURGE_NOWAIT
	/* tasklet_disable(): a run of the tasklet that is under way is waited for */
	while (m.draining)
		m_drain_step();
#endif
	n = m.pend_n;
	m.pend_n = 0;
	for (i = 0; i < n; i++) {
		struct m_frame f = m.pend[(m.pend_head + i) % M_PEND_SLOTS];

		if (dev < M_DEVS && f.dev != dev) {
			m.pend[(m.pend_head + m.pend_n++) % M_PEND_SLOTS] = f;
		} else {
			m.pend_bytes -= M_TRUESIZE(f.len);
			m.dropped++;
		}
	}
	/* the tasklet holds none: with none on the queue, none waits */
	if (!m.pend_n)
		m.active = false;
	/* rtw_mon_txq_wake() */
	if (m.stopped && m_pend_low())
		m.stopped = false;
}

static void m_advance(u64 dt)
{
	if (m.timer && m.now + dt >= m.expiry) {
		m.now = m.expiry;
		m_timeout();
		return;
	}
	m.now += dt;
}

static void m_check(void)
{
	u32 i, out = 0, over = 0, bytes = 0, wait = 0;

	for (i = 0; i < M_NR; i++) {
		out += m.buf[i].out;
		over += m.buf[i].over;
		if (m.buf[i].out)
			bytes += m.buf[i].bytes;
		CHECK(m.buf[i].out || !m.buf[i].over);
	}
	CHECK(out == M_NR - m.free);
	CHECK(over == m.over);
	CHECK((m.open == RTW_MON_AGG_CLOSED) == (m.first < 0));
	CHECK(m.accepted == m.sent + m.dropped + (m.open != RTW_MON_AGG_CLOSED ? m.frames : 0) + m.pend_n +
			    m.took);

	/* a transfer that collects has something left to send it */
	if (m.open == RTW_MON_AGG_HELD)
		CHECK(m.timer && m.expiry == m.opened + m.hold_ns);
	if (m.open == RTW_MON_AGG_INFLIGHT)
		CHECK(m.fl_n || m.tasklet);
	if (!m.hold_ns)
		CHECK(m.open != RTW_MON_AGG_HELD && !m.timer);

	CHECK(m_room() || m.fl_n || m.open != RTW_MON_AGG_CLOSED || m.held);

	/*
	 * The frames that wait in the driver. Each has something left to take
	 * it: the tasklet, or a transfer on the bus whose return starts it;
	 * with neither, the backlog is full of buffers somebody keeps, and
	 * the one that comes back starts it.
	 */
	CHECK((!m.pend_n && !m.took) || m.active);
	CHECK(!m.took || m.draining);
	CHECK(!m.ending || (m.draining && !m.took));
	/* the tasklet does not start itself for the frames that wait by placing one of them */
	CHECK(!m.self);
	CHECK(!m.pend_n || m.tasklet || m.draining || m.fl_n || m_full());
	/* their bounds, and the one the tasklet may put back on top of them */
	CHECK(m.pend_n + m.took <= M_PEND + 1);
	for (i = 0; i < m.pend_n; i++)
		wait += M_TRUESIZE(m.pend[(m.pend_head + i) % M_PEND_SLOTS].len);
	CHECK(wait == m.pend_bytes);
	CHECK(wait + (m.took ? M_TRUESIZE(m.took_f.len) : 0) <= M_PEND_BYTES + M_TRUESIZE_MAX);
	/* a netdev queue stops only at one of them */
	CHECK(!m.stopped || m.draining || m.pend_n > M_PEND / 2 || m.pend_bytes > M_PEND_BYTES / 2);
	/*
	 * None waits for a netdev that closed, on the queue or in the
	 * tasklet's hands: such a netdev may be freed, and the frame points
	 * to it.
	 */
	for (i = 0; i < m.pend_n; i++)
		CHECK(!m.closed[m.pend[(m.pend_head + i) % M_PEND_SLOTS].dev]);
	CHECK(!m.took || !m.closed[m.took_f.dev]);
	/* what the driver holds: never more than the pool held before transfers were shared, plus one frame */
	CHECK(bytes < (M_NR + 1) * M_ONE || m.holders);
}

/* one run: a sender, a bus and an interface of random tempers */
static void test_machine(void)
{
	u32 steps = 200 + rnd() % 2000, arrive = 1 + rnd() % 8, complete = 1 + rnd() % 8;
	u32 lens = rnd() % 3, step = 100 + rnd() % 400, guard = 0;
	/* which netdevs inject, and whether they close and open under the load */
	u32 devs = rnd() % 3, dev;
	bool flap = !(rnd() % 4), race = rnd() & 1, closes = !(rnd() % 3);

	memset(&m, 0, sizeof(m));
	m.free = M_NR;
	m.first = -1;
	m.up = true;
	m.holders = !(rnd() % 3);
	m.late = rnd() & 1;
	m.hold_ns = (rnd() & 1) ? 0 : 100000 + rnd() % 400000;
	m.now = 1000000000;

	while (steps--) {
		u32 e = rnd() % (arrive + complete + 6);

		dev = devs < M_DEVS ? devs : rnd() % M_DEVS;
		if (e < arrive)
			m_arrive(dev, lens == 0 ? 100 : lens == 1 ? 1480 : 10 + rnd() % 1991, race);
		else if (e < arrive + complete)
			m_complete();
		else if (e < arrive + complete + 2)
			m_advance(rnd() % (step * 1000));
		else if (e < arrive + complete + 5 && m.draining)
			m_drain_step();
		else if (e == arrive + complete + 2 && m.tasklet)
			m_tasklet();
		else if (flap && !(rnd() % 16))
			m.up = !m.up;
		else if (m.holders && !(rnd() % 3))
			(rnd() % 3) ? m_hold() : m_unhold(rnd() & 1);
		else if (closes && !(rnd() % 8)) {
			if (m.closed[dev])
				m.closed[dev] = false;
			else
				m_purge(rnd() % 8 ? dev : M_DEVS);
		}
		m_check();
	}
	while (m.held)
		m_unhold(false);

	/* the sender stops: everything drains */
	while ((m.fl_n || m.tasklet || m.draining || m.timer || m.open != RTW_MON_AGG_CLOSED || m.pend_n) &&
	       guard++ < 16 * (M_NR + M_PEND)) {
		if (m.draining)
			m_drain_step();
		else if (m.fl_n)
			m_complete();
		else if (m.tasklet)
			m_tasklet();
		else
			m_advance(1000000000);
		m_check();
	}
	CHECK(m.free == M_NR && !m.over);
	CHECK(m.open == RTW_MON_AGG_CLOSED && !m.timer && !m.tasklet && !m.draining && !m.stopped);
	CHECK(!m.pend_n && !m.pend_bytes && !m.took && !m.active);
	CHECK(m.accepted == m.sent + m.dropped);
	CHECK(m.bus_seq <= m.seq);
}

int main(int argc, char **argv)
{
	unsigned long iters = argc > 1 ? strtoul(argv[1], NULL, 0) : 20000;
	unsigned long i;

	rnd_state = argc > 2 ? strtoull(argv[2], NULL, 0) : 0;

	test_fixed();
	test_backlog();
	test_hold();
	test_kinds();
	for (i = 0; i < iters; i++)
		test_random();
	/* a run of the model is some thousand events: a twentieth as many of them */
	for (i = 0; i < iters / 20 + 1; i++)
		test_machine();

	printf("mgnt-agg-test: %lu checks, %lu failures (%lu random transfers, %lu runs of the model)\n",
	       t_checks, t_failures, iters, iters / 20 + 1);
	return t_failures ? 1 : 0;
}
