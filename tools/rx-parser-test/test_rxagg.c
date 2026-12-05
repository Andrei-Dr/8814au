// SPDX-License-Identifier: GPL-2.0
/*
 * The adaptive USB RX aggregation (include/rtw_rx_agg.h): the register
 * value per bus speed and buffer size, the rules of the watchdog and the
 * burst detector of the completion handler.
 *
 * The driver's own part is the register write between rtw_rx_agg_leave()
 * and rtw_rx_agg_entered() (rx_agg_enter() in usb_halinit.c); sim_enter()
 * stands in for it with a chip register that can refuse a write.
 */
#include "t.h"
#include "rtw_rx_agg.h"

#define WINDOW	5ul	/* jiffies: RTW_RX_AGG_BURST_JIFFIES at HZ 100 */
#define PERIOD	200ul	/* jiffies: RTW_RX_AGG_PERIOD_JIFFIES at HZ 100 */
#define BUFSZ	61440u	/* the default MAX_RECVBUF_SZ */

struct sim {
	struct rtw_rx_agg_ctl c;
	struct rtw_rx_agg_burst b;	/* the completion handler's */
	u16 fixed;
	u16 chip;		/* what the register holds */
	unsigned long now;
	unsigned int writes;
	int fail;		/* the next writes are reported as failed */
	int applied;		/* and reach the chip all the same */
	/* since the last watchdog call that took the counts */
	u32 xfers, bytes;
	unsigned long elapsed;
};

static void sim_enter(struct sim *s, u8 state, int write)
{
	u16 reg = rtw_rx_agg_reg_of(state, s->fixed);

	rtw_rx_agg_leave(&s->c);
	if (write) {
		s->writes++;
		if (!s->fail || s->applied)
			s->chip = reg;
		if (s->fail) {
			rtw_rx_agg_write_failed(&s->c);
			return;
		}
	}
	rtw_rx_agg_entered(&s->c, state, reg, write);
}

/* the hardware was just initialized with the fixed setting */
static void sim_init(struct sim *s, unsigned long now)
{
	memset(s, 0, sizeof(*s));
	s->fixed = rtw_rx_agg_reg_fixed(0, BUFSZ);
	s->chip = s->fixed;
	s->now = now;
	sim_enter(s, RTW_RX_AGG_ACTIVE, 0);
}

/*
 * One watchdog call, @elapsed after the one before, with the transfers that
 * came in between. Like rtl8814au_rx_agg_watchdog(), it keeps the counts and
 * the time of a call that came too early for the next one. Returns what the
 * rules returned.
 */
static int sim_watchdog_after(struct sim *s, int adapt, unsigned long elapsed, u32 xfers, u32 bytes)
{
	int state;

	s->xfers += xfers;
	s->bytes += bytes;
	s->elapsed += elapsed;
	state = rtw_rx_agg_watchdog(&s->c, adapt, s->xfers, s->bytes, s->elapsed, PERIOD);
	if (state != RTW_RX_AGG_WD_EARLY) {
		s->xfers = 0;
		s->bytes = 0;
		s->elapsed = 0;
	}
	if (state >= 0)
		sim_enter(s, (u8)state, 1);
	return state;
}

/* one watchdog call a period after the last, with the counts of that period */
static void sim_watchdog_adapt(struct sim *s, int adapt, u32 xfers, u32 bytes)
{
	sim_watchdog_after(s, adapt, PERIOD, xfers, bytes);
}

static void sim_watchdog(struct sim *s, u32 xfers, u32 bytes)
{
	sim_watchdog_adapt(s, 1, xfers, bytes);
}

/* @n transfers at the present time; returns how often the burst work was queued */
static unsigned int sim_xfers(struct sim *s, unsigned int n)
{
	unsigned int fired = 0;

	while (n--)
		fired += rtw_rx_agg_burst(&s->c, &s->b, s->now, WINDOW) ? 1 : 0;
	return fired;
}

/* the burst work */
static void sim_burst_work(struct sim *s)
{
	if (s->c.state == RTW_RX_AGG_IDLE)
		sim_enter(s, RTW_RX_AGG_ACTIVE, 1);
}

static void sim_go_idle(struct sim *s)
{
	int i;

	for (i = 0; i < RTW_RX_AGG_QUIET_PERIODS; i++) {
		s->now += PERIOD;
		sim_watchdog(s, 10, 1000);
	}
}

static void test_reg(void)
{
	/* the tiers of the default and of smaller buffers */
	CHECK(rtw_rx_agg_reg_fixed(0, 61440) == 0x400c, "60K buffers: %#x", rtw_rx_agg_reg_fixed(0, 61440));
	CHECK(rtw_rx_agg_reg_fixed(0, 60766) == 0x400c, "48K threshold at its least buffer");
	CHECK(rtw_rx_agg_reg_fixed(0, 60765) == 0x2007, "one byte short of the 48K tier");
	CHECK(rtw_rx_agg_reg_fixed(0, 40960) == 0x2007, "40K buffers");
	CHECK(rtw_rx_agg_reg_fixed(0, 40286) == 0x2007, "28K threshold at its least buffer");
	CHECK(rtw_rx_agg_reg_fixed(0, 40285) == 0x2005, "one byte short of the 28K tier");
	CHECK(rtw_rx_agg_reg_fixed(1, 61440) == 0x0a05, "USB 3 keeps the vendor's setting");
	CHECK(rtw_rx_agg_reg_fixed(0, 32768) == 0x2005, "the vendor's 32K buffers keep the vendor's 20K");
	CHECK(rtw_rx_agg_reg_fixed(0, 32094) == 0x2005, "20K threshold at its least buffer");

	/* a buffer too small for the tier: the pages it has room for, or none */
	CHECK(rtw_rx_agg_reg_fixed(0, 32093) == 0x2004, "one byte short of 20K: %#x", rtw_rx_agg_reg_fixed(0, 32093));
	CHECK(rtw_rx_agg_reg_fixed(1, 32093) == 0x0a04, "USB 3, one byte short of 20K: %#x", rtw_rx_agg_reg_fixed(1, 32093));
	CHECK(rtw_rx_agg_reg_fixed(0, 15710) == 0x2001, "room for one page");
	CHECK(rtw_rx_agg_reg_fixed(0, 15709) == RTW_RX_AGG_REG_OFF, "room for no page");
	CHECK(rtw_rx_agg_reg_fixed(0, 8192) == RTW_RX_AGG_REG_OFF, "8K buffers: %#x", rtw_rx_agg_reg_fixed(0, 8192));
	CHECK(rtw_rx_agg_reg_fixed(1, 8192) == RTW_RX_AGG_REG_OFF, "8K buffers on USB 3: %#x", rtw_rx_agg_reg_fixed(1, 8192));
	CHECK(rtw_rx_agg_reg_fixed(0, 0) == RTW_RX_AGG_REG_OFF, "no buffer");
	{
		u32 bufsz, pages, prev[2] = { 0, 0 };
		int usb3;
		u16 reg;

		for (bufsz = 0; bufsz <= 131072; bufsz++) {
			for (usb3 = 0; usb3 <= 1; usb3++) {
				reg = rtw_rx_agg_reg_fixed(usb3, bufsz);
				pages = reg & 0xff;
				/* the threshold plus one more packet fits */
				if (pages && pages * RTW_RX_AGG_PAGE + RTW_RX_AGG_PKT_ROOM > bufsz) {
					CHECK(0, "usb3 %d bufsz %u: %#x does not fit", usb3, bufsz, reg);
					return;
				}
				/* a timeout whenever there is a size, and never a smaller threshold for a larger buffer */
				if ((pages && !(reg >> 8)) || pages < prev[usb3] || pages > (usb3 ? 5u : 12u)) {
					CHECK(0, "usb3 %d bufsz %u: %#x after %u pages", usb3, bufsz, reg, prev[usb3]);
					return;
				}
				prev[usb3] = pages;
			}
		}
		CHECK(prev[0] == 12 && prev[1] == 5, "largest thresholds %u and %u pages", prev[0], prev[1]);
	}

	/* the bus that adapts: high speed, told by its bulk packet size */
	CHECK(rtw_rx_agg_can_adapt(0, 512, 0x400c), "a high-speed bus does not adapt");
	CHECK(!rtw_rx_agg_can_adapt(0, 64, 0x400c), "a full-speed bus adapts");
	CHECK(!rtw_rx_agg_can_adapt(1, 1024, 0x0a05), "USB 3 adapts");
	CHECK(!rtw_rx_agg_can_adapt(1, 512, 0x0a05), "USB 3 with a high-speed packet size adapts");
	/* and only a setting that aggregates: 8K buffers have room for no page */
	CHECK(rtw_rx_agg_can_adapt(0, 512, rtw_rx_agg_reg_fixed(0, 15710)), "the smallest threshold does not adapt");
	CHECK(!rtw_rx_agg_can_adapt(0, 512, rtw_rx_agg_reg_fixed(0, 8192)), "8K buffers adapt between two equal values");
	CHECK(!rtw_rx_agg_can_adapt(0, 512, rtw_rx_agg_reg_fixed(0, 4000)), "4000-byte buffers adapt between two equal values");

	CHECK(rtw_rx_agg_reg_of(RTW_RX_AGG_ACTIVE, 0x400c) == 0x400c, "active is the fixed setting");
	CHECK((rtw_rx_agg_reg_of(RTW_RX_AGG_IDLE, 0x400c) & 0xff) == 0, "idle has no size threshold");

	CHECK(rtw_rx_agg_full_len(0x400c) == 49152, "48K threshold");
	CHECK(rtw_rx_agg_full_len(0x0a05) == 20480, "20K threshold");
	CHECK(rtw_rx_agg_full_len(RTW_RX_AGG_REG_OFF) > 0x7fffffffu, "no threshold: no transfer is full");
}

static void test_rules(void)
{
	struct sim s;

	sim_init(&s, 1000);
	CHECK(s.c.state == RTW_RX_AGG_ACTIVE && !s.c.arm && s.writes == 0 && s.c.switches == 0,
		"after init: the fixed setting, nothing written");
	CHECK(s.c.full_len == 49152, "full_len %u after init", s.c.full_len);

	/* one quiet call is not enough */
	sim_watchdog(&s, 10, 1000);
	CHECK(s.c.state == RTW_RX_AGG_ACTIVE && s.writes == 0, "idle after one quiet call");
	/* a busy call in between starts the count again */
	sim_watchdog(&s, 5000, 5000 * 1500);
	sim_watchdog(&s, 10, 1000);
	CHECK(s.c.state == RTW_RX_AGG_ACTIVE, "idle after quiet, busy, quiet");
	sim_watchdog(&s, 10, 1000);
	CHECK(s.c.state == RTW_RX_AGG_IDLE && s.chip == RTW_RX_AGG_REG_OFF && s.c.switches == 1,
		"two quiet calls: state %u chip %#x", s.c.state, s.chip);
	CHECK(s.c.arm && s.c.full_len > 0x7fffffffu, "idle: burst detector on, nothing counted as full");

	/* slow traffic stays idle, steady traffic that never made a burst leaves */
	sim_watchdog(&s, RTW_RX_AGG_BUSY_XFERS - 1, 599 * 100);
	CHECK(s.c.state == RTW_RX_AGG_IDLE, "599 transfers left idle");
	sim_watchdog(&s, RTW_RX_AGG_BUSY_XFERS, 600 * 100);
	CHECK(s.c.state == RTW_RX_AGG_ACTIVE && s.chip == s.fixed && !s.c.arm && s.c.switches == 2,
		"600 transfers: state %u chip %#x", s.c.state, s.chip);

	/* few transfers that are aggregates are a burst of frames, not quiet */
	sim_watchdog(&s, 100, 100 * 30000);
	sim_watchdog(&s, 100, 100 * 30000);
	sim_watchdog(&s, 100, 100 * 30000);
	CHECK(s.c.state == RTW_RX_AGG_ACTIVE, "aggregated bursts went idle");
	/* at the bounds of the quiet test */
	sim_watchdog(&s, RTW_RX_AGG_QUIET_XFERS, 200 * 100);
	sim_watchdog(&s, RTW_RX_AGG_QUIET_XFERS, 200 * 100);
	CHECK(s.c.state == RTW_RX_AGG_ACTIVE, "200 transfers per call are not few");
	sim_watchdog(&s, 199, 199 * RTW_RX_AGG_LONE_BYTES + 1);
	sim_watchdog(&s, 199, 199 * RTW_RX_AGG_LONE_BYTES + 1);
	CHECK(s.c.state == RTW_RX_AGG_ACTIVE, "transfers above the lone-frame average went idle");
	sim_watchdog(&s, 199, 199 * RTW_RX_AGG_LONE_BYTES);
	sim_watchdog(&s, 199, 199 * RTW_RX_AGG_LONE_BYTES);
	CHECK(s.c.state == RTW_RX_AGG_IDLE, "199 lone-frame transfers twice stayed active");
	/* no traffic at all */
	sim_init(&s, 0);
	sim_watchdog(&s, 0, 0);
	sim_watchdog(&s, 0, 0);
	CHECK(s.c.state == RTW_RX_AGG_IDLE, "silence stayed active");
}

/* watchdog calls that do not come a period apart */
static void test_period(void)
{
	struct sim s;
	int r;

	/*
	 * Too early to be a period: nothing is decided and the counts stay.
	 * Two calls of no traffic at all, a tick apart, are not two quiet
	 * periods.
	 */
	sim_init(&s, 0);
	sim_watchdog(&s, 10, 1000);
	CHECK(s.c.quiet == 1, "quiet %u after one quiet period", s.c.quiet);
	r = sim_watchdog_after(&s, 1, 1, 0, 0);
	CHECK(r == RTW_RX_AGG_WD_EARLY && s.c.state == RTW_RX_AGG_ACTIVE && s.c.quiet == 1 && s.writes == 0,
		"a call one tick after the last: %d, state %u quiet %u", r, s.c.state, s.c.quiet);
	r = sim_watchdog_after(&s, 1, PERIOD / 2 - 2, 0, 0);
	CHECK(r == RTW_RX_AGG_WD_EARLY && s.c.state == RTW_RX_AGG_ACTIVE && s.c.quiet == 1,
		"a call one tick short of half a period: %d, state %u quiet %u", r, s.c.state, s.c.quiet);
	/* half a period is one: the three calls' counts and time together */
	r = sim_watchdog_after(&s, 1, 1, 0, 0);
	CHECK(r == RTW_RX_AGG_IDLE && s.c.state == RTW_RX_AGG_IDLE, "a call half a period after the last: %d", r);

	/* the counts of early calls are not lost: a download that began in them is seen */
	sim_init(&s, 0);
	sim_watchdog(&s, 10, 1000);
	r = sim_watchdog_after(&s, 1, PERIOD / 2 - 1, 5000, 5000 * 1500);
	CHECK(r == RTW_RX_AGG_WD_EARLY && s.c.quiet == 1, "early call: %d quiet %u", r, s.c.quiet);
	r = sim_watchdog_after(&s, 1, PERIOD / 2 + 1, 0, 0);
	CHECK(r == RTW_RX_AGG_WD_NONE && s.c.quiet == 0, "the early call's download was not counted: %d quiet %u", r, s.c.quiet);

	/* an early call does nothing else either: no switch-off, no rewrite after a failed write */
	sim_init(&s, 0);
	sim_go_idle(&s);
	r = sim_watchdog_after(&s, 0, PERIOD / 2 - 1, 0, 0);
	CHECK(r == RTW_RX_AGG_WD_EARLY && s.c.state == RTW_RX_AGG_IDLE, "early call switched the adaptation off: %d", r);
	r = sim_watchdog_after(&s, 0, 1, 0, 0);
	CHECK(r == RTW_RX_AGG_ACTIVE && s.c.state == RTW_RX_AGG_ACTIVE && s.chip == s.fixed, "switched off: %d", r);
	sim_init(&s, 0);
	sim_go_idle(&s);
	s.fail = 1;
	sim_watchdog(&s, RTW_RX_AGG_BUSY_XFERS, 60000);
	CHECK(s.c.dirty && s.writes == 2, "failed write: dirty %u writes %u", s.c.dirty, s.writes);
	s.fail = 0;
	r = sim_watchdog_after(&s, 1, PERIOD / 2 - 1, 0, 0);
	CHECK(r == RTW_RX_AGG_WD_EARLY && s.c.dirty && s.writes == 2, "early call rewrote: %d writes %u", r, s.writes);

	/*
	 * A late call has the counts of more than a period. Idle, behind a
	 * command thread held for 5 s: 240 transfers a period are not the
	 * 600 that end idle, though 600 came in all.
	 */
	sim_init(&s, 0);
	sim_go_idle(&s);
	r = sim_watchdog_after(&s, 1, 5 * PERIOD / 2, RTW_RX_AGG_BUSY_XFERS, 60000);
	CHECK(r == RTW_RX_AGG_WD_NONE && s.c.state == RTW_RX_AGG_IDLE, "600 transfers in 5 s ended idle: %d", r);
	/* at the bound: 600 a period for two and a half periods */
	r = sim_watchdog_after(&s, 1, 5 * PERIOD / 2, 5 * RTW_RX_AGG_BUSY_XFERS / 2 - 1, 60000);
	CHECK(r == RTW_RX_AGG_WD_NONE && s.c.state == RTW_RX_AGG_IDLE, "1499 transfers in 5 s ended idle: %d", r);
	r = sim_watchdog_after(&s, 1, 5 * PERIOD / 2, 5 * RTW_RX_AGG_BUSY_XFERS / 2, 60000);
	CHECK(r == RTW_RX_AGG_ACTIVE && s.c.state == RTW_RX_AGG_ACTIVE, "1500 transfers in 5 s left idle: %d", r);
	/* active: 300 lone frames in 3 s are fewer than 200 a period, 299 in 1.5 periods; 300 are not */
	sim_watchdog_after(&s, 1, 3 * PERIOD / 2, 3 * RTW_RX_AGG_QUIET_XFERS / 2, 300 * 100);
	CHECK(s.c.quiet == 0, "300 transfers in a period and a half counted as quiet");
	sim_watchdog_after(&s, 1, 3 * PERIOD / 2, 3 * RTW_RX_AGG_QUIET_XFERS / 2 - 1, 299 * 100);
	CHECK(s.c.quiet == 1, "299 transfers in a period and a half not counted as quiet");

	/*
	 * A call between half a period and a whole one: 150 transfers in
	 * half a period are 300 a period, not few. 99 are.
	 */
	sim_init(&s, 0);
	sim_watchdog_after(&s, 1, PERIOD / 2, 150, 150 * 100);
	CHECK(s.c.quiet == 0, "150 transfers in half a period counted as quiet");
	sim_watchdog_after(&s, 1, PERIOD / 2, RTW_RX_AGG_QUIET_XFERS / 2, 100 * 100);
	CHECK(s.c.quiet == 0, "100 transfers in half a period counted as quiet");
	sim_watchdog_after(&s, 1, PERIOD / 2, RTW_RX_AGG_QUIET_XFERS / 2 - 1, 99 * 100);
	CHECK(s.c.quiet == 1, "99 transfers in half a period not counted as quiet");
	/* idle: 300 in half a period are the 600 a period that end it */
	sim_init(&s, 0);
	sim_go_idle(&s);
	sim_watchdog_after(&s, 1, PERIOD / 2, RTW_RX_AGG_BUSY_XFERS / 2 - 1, 30000);
	CHECK(s.c.state == RTW_RX_AGG_IDLE, "299 transfers in half a period ended idle");
	sim_watchdog_after(&s, 1, PERIOD / 2, RTW_RX_AGG_BUSY_XFERS / 2, 30000);
	CHECK(s.c.state == RTW_RX_AGG_ACTIVE, "300 transfers in half a period left idle");

	/* counts and times as large as they get do not overflow the comparison */
	sim_init(&s, 0);
	sim_go_idle(&s);
	r = sim_watchdog_after(&s, 1, ~0ul, ~(u32)0, 0);
	CHECK(r == RTW_RX_AGG_WD_NONE, "all the transfers a counter holds in the longest time ended idle: %d", r);
	/* where the time counter is wider than 32 bits, a time one tick past them is long, not one tick */
	if (sizeof(unsigned long) > 4) {
		r = sim_watchdog_after(&s, 1, (unsigned long)~(u32)0 + 2, 0, 0);
		CHECK(r == RTW_RX_AGG_WD_NONE, "a call 32 bits and a tick after the last: %d", r);
	}
	/* 21474837 * 200 is 104 more than 32 bits hold */
	r = sim_watchdog_after(&s, 1, PERIOD, 21474837, 0);
	CHECK(r == RTW_RX_AGG_ACTIVE, "21474837 transfers in a period left idle: %d", r);
	sim_init(&s, 0);
	sim_watchdog_after(&s, 1, PERIOD, RTW_RX_AGG_QUIET_XFERS - 1, 0);
	r = sim_watchdog_after(&s, 1, ~0ul, 3000000, ~(u32)0);
	CHECK(r == RTW_RX_AGG_IDLE, "3000000 lone transfers in the longest time: %d", r);
}

static void test_burst(void)
{
	static const unsigned long starts[] = { 0, 1000, ~0ul - 2, ~0ul, (~0ul >> 1) - 1 };
	struct sim s;
	unsigned int i;

	/* not idle: nothing is counted */
	sim_init(&s, 1000);
	CHECK(sim_xfers(&s, 1000) == 0, "burst while aggregating");

	for (i = 0; i < ARRAY_SIZE(starts); i++) {
		sim_init(&s, starts[i]);
		sim_go_idle(&s);
		CHECK(s.c.state == RTW_RX_AGG_IDLE, "start %lu: not idle", starts[i]);

		/* 31 per window, window after window: never a burst */
		s.now += 1;
		CHECK(sim_xfers(&s, RTW_RX_AGG_BURST_XFERS - 1) == 0, "31 transfers made a burst");
		s.now += WINDOW + 1;
		CHECK(sim_xfers(&s, RTW_RX_AGG_BURST_XFERS - 1) == 0, "31 in the next window made a burst");
		/* the window is the time of its first transfer up to WINDOW later, inclusive */
		s.now += WINDOW + 1;
		CHECK(sim_xfers(&s, 1) == 0, "one transfer");
		s.now += WINDOW;
		CHECK(sim_xfers(&s, RTW_RX_AGG_BURST_XFERS - 2) == 0, "31 so far");
		CHECK(sim_xfers(&s, 1) == 1, "the 32nd within the window did not make a burst");
		/* once per window */
		CHECK(sim_xfers(&s, 500) == 0, "a second burst in the same window");

		sim_burst_work(&s);
		CHECK(s.c.state == RTW_RX_AGG_ACTIVE && s.chip == s.fixed && !s.c.arm,
			"burst work: state %u chip %#x", s.c.state, s.chip);
		CHECK(sim_xfers(&s, 500) == 0, "burst after the aggregation is back");
		/* a burst work that comes late does nothing */
		sim_burst_work(&s);
		CHECK(s.writes == 2, "%u writes", s.writes);
	}

	/*
	 * A window that begins before the wrap of the time counter and ends
	 * after it: its end as a plain sum is a small number, and the time of
	 * every transfer before the wrap is a large one.
	 */
	sim_init(&s, ~0ul - 2 * PERIOD - 2);
	sim_go_idle(&s);
	CHECK(s.now == ~0ul - 2 && s.c.state == RTW_RX_AGG_IDLE, "now %lu state %u", s.now, s.c.state);
	CHECK(sim_xfers(&s, RTW_RX_AGG_BURST_XFERS) == 1, "32 transfers three ticks before the wrap made no burst");
	sim_init(&s, ~0ul - 2 * PERIOD - 2);
	sim_go_idle(&s);
	CHECK(sim_xfers(&s, RTW_RX_AGG_BURST_XFERS - 2) == 0, "30 transfers before the wrap");
	s.now += WINDOW;	/* past the wrap, the window's last tick */
	CHECK(s.now == 2, "now %lu", s.now);
	CHECK(sim_xfers(&s, 1) == 0, "31 so far");
	CHECK(sim_xfers(&s, 1) == 1, "the 32nd, after the wrap and within the window, made no burst");
	sim_init(&s, ~0ul - 2 * PERIOD - 2);
	sim_go_idle(&s);
	CHECK(sim_xfers(&s, RTW_RX_AGG_BURST_XFERS - 1) == 0, "31 transfers before the wrap");
	s.now += WINDOW + 1;	/* past the wrap and past the window */
	CHECK(sim_xfers(&s, 1) == 0, "a transfer after the window's end counted into it across the wrap");

	/* a count left from an idle spell does not shorten the next one's burst */
	sim_init(&s, 50);
	sim_go_idle(&s);
	CHECK(sim_xfers(&s, 20) == 0, "20 transfers");
	sim_watchdog(&s, RTW_RX_AGG_BUSY_XFERS, 60000);
	CHECK(s.c.state == RTW_RX_AGG_ACTIVE, "not active");
	sim_watchdog(&s, 1, 100);
	sim_watchdog(&s, 1, 100);
	CHECK(s.c.state == RTW_RX_AGG_IDLE, "not idle again");
	CHECK(sim_xfers(&s, RTW_RX_AGG_BURST_XFERS - 1) == 0, "an old count made a burst of 31");
	CHECK(sim_xfers(&s, 1) == 1, "32 did not make a burst");

	/*
	 * The controller writes none of the count, so a count the handler
	 * holds from an earlier idle spell, of whatever age and at whatever
	 * time, is told apart by the arm value alone.
	 */
	{
		static const unsigned long ages[] = { 0, 1, WINDOW, WINDOW + 1, ~0ul >> 1, (~0ul >> 1) + 2, ~0ul };
		u32 arm_before;
		unsigned int k;

		for (k = 0; k < ARRAY_SIZE(ages); k++) {
			sim_init(&s, 4000);
			sim_go_idle(&s);
			arm_before = s.c.arm;
			CHECK(sim_xfers(&s, RTW_RX_AGG_BURST_XFERS - 2) == 0, "30 transfers");
			sim_watchdog(&s, RTW_RX_AGG_BUSY_XFERS, 60000);
			s.now += ages[k];
			sim_watchdog(&s, 1, 100);
			sim_watchdog(&s, 1, 100);
			CHECK(s.c.state == RTW_RX_AGG_IDLE && s.c.arm && s.c.arm != arm_before,
				"armed with %u after %u", s.c.arm, arm_before);
			CHECK(sim_xfers(&s, RTW_RX_AGG_BURST_XFERS - 1) == 0,
				"age %lu: 30 old transfers and 31 new ones made a burst", ages[k]);
			CHECK(sim_xfers(&s, 1) == 1, "age %lu: 32 new transfers did not", ages[k]);
		}
	}

	/* the arm value is never 0 while armed, across its wrap too */
	sim_init(&s, 0);
	s.c.arm_last = ~(u32)0 - 1;
	sim_go_idle(&s);
	CHECK(s.c.arm == ~(u32)0, "arm %u", s.c.arm);
	sim_watchdog(&s, RTW_RX_AGG_BUSY_XFERS, 60000);
	CHECK(s.c.arm == 0, "armed while aggregating");
	sim_go_idle(&s);
	CHECK(s.c.state == RTW_RX_AGG_IDLE && s.c.arm == 1, "arm %u after the wrap", s.c.arm);
}

/* the adaptation switched off (the module parameter, USB 3): the fixed setting, kept */
static void test_fixed(void)
{
	struct sim s;

	sim_init(&s, 0);
	sim_watchdog_adapt(&s, 0, 0, 0);
	sim_watchdog_adapt(&s, 0, 0, 0);
	sim_watchdog_adapt(&s, 0, 0, 0);
	CHECK(s.c.state == RTW_RX_AGG_ACTIVE && s.writes == 0, "switched off: state %u, %u writes", s.c.state, s.writes);

	sim_go_idle(&s);
	CHECK(s.c.state == RTW_RX_AGG_IDLE, "not idle");
	sim_watchdog_adapt(&s, 0, 0, 0);
	CHECK(s.c.state == RTW_RX_AGG_ACTIVE && s.chip == s.fixed && !s.c.arm && s.writes == 2,
		"switched off while idle: state %u chip %#x", s.c.state, s.chip);
}

/* a register write that fails, with and without reaching the chip */
static void test_write_failed(void)
{
	struct sim s;
	int applied;

	for (applied = 0; applied <= 1; applied++) {
		/* out of idle, from the burst work */
		sim_init(&s, 77);
		sim_go_idle(&s);
		s.now += 3;
		CHECK(sim_xfers(&s, RTW_RX_AGG_BURST_XFERS) == 1, "no burst");
		s.fail = 1;
		s.applied = applied;
		sim_burst_work(&s);
		CHECK(s.c.state == RTW_RX_AGG_IDLE, "applied %d: a failed write changed the state to %u", applied, s.c.state);
		CHECK(s.c.arm, "applied %d: a failed write out of idle turned the burst detector off", applied);
		/* the next burst tries again, in the same window too */
		CHECK(sim_xfers(&s, RTW_RX_AGG_BURST_XFERS - 1) == 0, "31 transfers made a burst");
		CHECK(sim_xfers(&s, 1) == 1, "applied %d: no second burst after the failed write", applied);
		s.fail = 0;
		sim_burst_work(&s);
		CHECK(s.c.state == RTW_RX_AGG_ACTIVE && s.chip == s.fixed && !s.c.arm && !s.c.dirty,
			"applied %d: state %u chip %#x after the write went through", applied, s.c.state, s.chip);

		/*
		 * Writes that keep failing while a download runs: the burst
		 * work tries once more, then waits for the watchdog. Each
		 * watchdog call writes once and allows the burst work one
		 * write, however many bursts there are.
		 */
		sim_init(&s, 77);
		sim_go_idle(&s);
		CHECK(sim_xfers(&s, RTW_RX_AGG_BURST_XFERS) == 1, "no burst");
		s.fail = 1;
		s.applied = applied;
		sim_burst_work(&s);
		/* a watchdog call too early to be one does not count as the watchdog's turn */
		CHECK(sim_watchdog_after(&s, 1, 1, 0, 0) == RTW_RX_AGG_WD_EARLY, "not early");
		CHECK(sim_xfers(&s, RTW_RX_AGG_BURST_XFERS) == 1, "no second burst");
		sim_burst_work(&s);
		CHECK(s.c.state == RTW_RX_AGG_IDLE && s.c.dirty && !s.c.arm && s.writes == 3,
			"second failed write: state %u arm %u, %u writes", s.c.state, s.c.arm, s.writes);
		{
			unsigned int n, k;

			for (n = 0; n < 3; n++) {
				for (k = 0; k < 40; k++) {
					s.now += WINDOW + 1;
					if (sim_xfers(&s, 500))
						sim_burst_work(&s);
				}
				CHECK(s.writes == 3 + 2 * n, "applied %d: %u writes before watchdog call %u", applied, s.writes, n);
				/* an early call does not hand out another try */
				CHECK(sim_watchdog_after(&s, 1, 1, 0, 0) == RTW_RX_AGG_WD_EARLY && !s.c.arm, "early call armed");
				s.now += PERIOD;
				sim_watchdog(&s, 40 * 500, 40 * 500 * 1500);
				CHECK(s.c.state == RTW_RX_AGG_IDLE && s.c.dirty && s.c.arm && s.writes == 4 + 2 * n,
					"watchdog call %u: arm %u, %u writes", n, s.c.arm, s.writes);
			}
		}
		/* the writes work again: the watchdog puts idle's value back, the next burst ends idle */
		s.fail = 0;
		sim_watchdog(&s, 5000, 5000 * 1500);
		CHECK(s.c.state == RTW_RX_AGG_IDLE && s.chip == RTW_RX_AGG_REG_OFF && !s.c.dirty && s.c.arm,
			"applied %d: state %u chip %#x after the rewrite", applied, s.c.state, s.chip);
		s.now += WINDOW + 1;
		CHECK(sim_xfers(&s, RTW_RX_AGG_BURST_XFERS) == 1, "no burst after the rewrite");
		sim_burst_work(&s);
		CHECK(s.c.state == RTW_RX_AGG_ACTIVE && s.chip == s.fixed && !s.c.dirty, "state %u chip %#x", s.c.state, s.chip);
		/* and a failure after that is a new one, with its own second try */
		sim_go_idle(&s);
		s.fail = 1;
		CHECK(sim_xfers(&s, RTW_RX_AGG_BURST_XFERS) == 1, "no burst");
		sim_burst_work(&s);
		CHECK(s.c.arm, "applied %d: a later failed write did not arm the detector again", applied);
		s.fail = 0;

		/* out of idle, no burst follows: the watchdog writes idle's value again */
		sim_init(&s, 77);
		sim_go_idle(&s);
		s.fail = 1;
		s.applied = applied;
		sim_watchdog(&s, RTW_RX_AGG_BUSY_XFERS, 60000);
		CHECK(s.c.state == RTW_RX_AGG_IDLE && s.c.arm && s.c.dirty, "failed write from the watchdog");
		CHECK(s.chip == (applied ? s.fixed : RTW_RX_AGG_REG_OFF), "chip %#x", s.chip);
		/* while the writes fail nothing is decided */
		sim_watchdog(&s, 5000, 5000 * 1500);
		CHECK(s.c.state == RTW_RX_AGG_IDLE && s.c.dirty, "state %u while the writes fail", s.c.state);
		s.fail = 0;
		sim_watchdog(&s, 0, 0);
		CHECK(s.c.state == RTW_RX_AGG_IDLE && s.chip == RTW_RX_AGG_REG_OFF && !s.c.dirty && s.c.arm,
			"applied %d: state %u chip %#x after the rewrite", applied, s.c.state, s.chip);

		/* into idle, and a download starts before the next call */
		sim_init(&s, 77);
		sim_watchdog(&s, 1, 100);
		s.fail = 1;
		s.applied = applied;
		sim_watchdog(&s, 1, 100);
		CHECK(s.c.state == RTW_RX_AGG_ACTIVE && !s.c.arm && s.c.dirty,
			"failed write into idle: state %u idle %u", s.c.state, s.c.arm);
		s.fail = 0;
		sim_watchdog(&s, 5000, 5000 * 1500);
		CHECK(s.c.state == RTW_RX_AGG_ACTIVE && s.chip == s.fixed && !s.c.dirty,
			"applied %d: a download runs with chip %#x after a failed write into idle", applied, s.chip);
		/* and the quiet count starts again from a known setting */
		sim_watchdog(&s, 1, 100);
		CHECK(s.c.state == RTW_RX_AGG_ACTIVE, "idle after one quiet call");
		sim_watchdog(&s, 1, 100);
		CHECK(s.c.state == RTW_RX_AGG_IDLE && s.chip == RTW_RX_AGG_REG_OFF, "not idle after two");

		/*
		 * Into idle, and it stays quiet: the call after the failed
		 * write puts the state's value back and decides nothing on
		 * counts that came from a setting nobody knows. Idle takes
		 * two quiet periods from there, like any other time.
		 */
		sim_init(&s, 77);
		sim_watchdog(&s, 1, 100);
		s.fail = 1;
		s.applied = applied;
		sim_watchdog(&s, 1, 100);
		s.fail = 0;
		sim_watchdog(&s, 1, 100);
		CHECK(s.c.state == RTW_RX_AGG_ACTIVE && s.chip == s.fixed && !s.c.dirty,
			"applied %d: state %u chip %#x in the call after a failed write", applied, s.c.state, s.chip);
		sim_watchdog(&s, 1, 100);
		CHECK(s.c.state == RTW_RX_AGG_ACTIVE, "idle one quiet period after the rewrite");
		sim_watchdog(&s, 1, 100);
		CHECK(s.c.state == RTW_RX_AGG_IDLE && s.chip == RTW_RX_AGG_REG_OFF, "not idle two quiet periods after the rewrite");

		/* switched off while a failed write is open: the fixed value is written even in the active state */
		sim_init(&s, 77);
		sim_watchdog(&s, 1, 100);
		s.fail = 1;
		s.applied = applied;
		sim_watchdog(&s, 1, 100);
		s.fail = 0;
		sim_watchdog_adapt(&s, 0, 0, 0);
		CHECK(s.c.state == RTW_RX_AGG_ACTIVE && s.chip == s.fixed && !s.c.dirty,
			"applied %d: switched off with chip %#x", applied, s.chip);
	}
}

void test_rxagg(void)
{
	test_reg();
	test_rules();
	test_period();
	test_burst();
	test_fixed();
	test_write_failed();
}
