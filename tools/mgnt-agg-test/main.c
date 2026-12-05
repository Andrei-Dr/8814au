// SPDX-License-Identifier: GPL-2.0
/*
 * Shared-transfer layout tests: usage mgnt_agg_test [iterations [seed]]
 * Runs the fixed cases, then that many random transfers, each checked against
 * the list of descriptor offsets it produced.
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

int main(int argc, char **argv)
{
	unsigned long iters = argc > 1 ? strtoul(argv[1], NULL, 0) : 20000;
	unsigned long i;

	rnd_state = argc > 2 ? strtoull(argv[2], NULL, 0) : 0;

	test_fixed();
	test_backlog();
	for (i = 0; i < iters; i++)
		test_random();

	printf("mgnt-agg-test: %lu checks, %lu failures (%lu random transfers)\n",
	       t_checks, t_failures, iters);
	return t_failures ? 1 : 0;
}
