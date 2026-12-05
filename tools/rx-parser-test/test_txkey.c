// SPDX-License-Identifier: GPL-2.0
/*
 * The transmit side of a key hand-over (rtw_tx_key.h): the byte that holds
 * and counts, when a queued frame is stale, when a set-key command may give
 * the key to the MAC, the drain with its bound, and when the drain moves
 * the count. Then a model: frames bound, queued, serialized and in flight
 * across random hand-overs, clears and commands, with the invariant checked
 * at every frame the MAC sends; and, step by step, the window between a
 * look of the wait and the move of the count.
 */
#include <string.h>
#include "rtw_tx_key.h"
#include "t.h"

static void test_gen(void)
{
	unsigned int g, f;

	for (g = 0; g < 256; g++) {
		u8 gen = (u8)g;

		CHECK(rtw_tx_key_held(rtw_tx_key_hold(gen)), "hold of %u does not hold", g);
		CHECK(!rtw_tx_key_held(rtw_tx_key_release(gen)), "release of %u holds", g);
		CHECK(!rtw_tx_key_held(rtw_tx_key_switch(gen)), "switch of %u holds", g);
		CHECK(!!rtw_tx_key_held(rtw_tx_key_bump(gen)) == !!rtw_tx_key_held(gen), "bump of %u moves the hold", g);
		/* holding and releasing do not make a frame stale; a bump and a switch do */
		CHECK(!rtw_tx_key_frame_stale(rtw_tx_key_hold(gen), rtw_tx_key_release(gen), 1, 0),
		      "a frame of %u is stale during its own hold", g);
		CHECK(!rtw_tx_key_frame_stale(rtw_tx_key_release(rtw_tx_key_hold(gen)), rtw_tx_key_release(gen), 1, 0),
		      "a frame of %u is stale after a hold that switched nothing", g);
		CHECK(rtw_tx_key_frame_stale(rtw_tx_key_bump(gen), gen, 1, 0), "a frame of %u survives a bump", g);
		CHECK(rtw_tx_key_frame_stale(rtw_tx_key_switch(gen), gen, 1, 0), "a frame of %u survives a switch", g);
		CHECK(rtw_tx_key_frame_stale(rtw_tx_key_switch(rtw_tx_key_hold(gen)), gen, 1, 0),
		      "a frame of %u survives hold and switch", g);
		/* software-encrypted and unencrypted frames carry all they need */
		CHECK(!rtw_tx_key_frame_stale(rtw_tx_key_switch(gen), gen, 1, 1), "a software frame of %u is stale", g);
		CHECK(!rtw_tx_key_frame_stale(rtw_tx_key_switch(gen), gen, 0, 0), "a clear frame of %u is stale", g);
		/* a command of this count, and only of this count, and not during a hold */
		CHECK(rtw_tx_key_cmd_current(rtw_tx_key_release(gen), rtw_tx_key_release(gen)), "the command of %u is not current", g);
		CHECK(!rtw_tx_key_cmd_current(rtw_tx_key_hold(gen), rtw_tx_key_release(gen)), "a command is current during the hold of %u", g);
		CHECK(!rtw_tx_key_cmd_current(rtw_tx_key_hold(gen), rtw_tx_key_hold(gen)), "a command stamped in the hold of %u is current in it", g);
		CHECK(!rtw_tx_key_cmd_current(rtw_tx_key_switch(gen), rtw_tx_key_release(gen)), "a command of %u is current after a switch", g);
		CHECK(!rtw_tx_key_cmd_current(rtw_tx_key_bump(rtw_tx_key_release(gen)), rtw_tx_key_release(gen)),
		      "a command of %u is current after a clear", g);
		CHECK(rtw_tx_key_out_of_hw(gen, 1) == rtw_tx_key_bump(gen), "a key that leaves the CAM keeps the count %u", g);
		CHECK(rtw_tx_key_out_of_hw(gen, 0) == gen, "a key that was not in the CAM moves the count %u", g);
		for (f = 0; f < 256; f += 2)
			CHECK(rtw_tx_key_frame_stale(gen, (u8)f, 1, 0) == ((g & 0xfe) != f), "station %u, frame %u", g, f);
	}

	CHECK(rtw_tx_key_drain_wanted(RTW_KEY_REPLACE, 1), "no drain before a key in the CAM is replaced");
	CHECK(rtw_tx_key_drain_wanted(RTW_KEY_REMOVE, 1), "no drain before a key in the CAM is removed");
	CHECK(!rtw_tx_key_drain_wanted(RTW_KEY_FIRST, 1), "a first key drains");
	CHECK(!rtw_tx_key_drain_wanted(RTW_KEY_REINSTALL, 1), "a key handed over again drains");
	CHECK(!rtw_tx_key_drain_wanted(RTW_KEY_REPLACE, 0), "a key the MAC never had drains");
	CHECK(!rtw_tx_key_drain_wanted(RTW_KEY_REMOVE, 0), "a removed key the MAC never had drains");
}

static void test_drain(void)
{
	const unsigned int B = RTW_TX_KEY_DRAIN_MS;
	enum rtw_tx_drain p, q;
	unsigned int g;

	CHECK(rtw_tx_key_drain_start(RTW_KEY_REPLACE) == RTW_TX_DRAIN_QUEUES, "a replacement does not wait for its queues");
	CHECK(rtw_tx_key_drain_start(RTW_KEY_REMOVE) == RTW_TX_DRAIN_AIR, "a removal waits for its queues");

	/* queues first, then the transfers and the chip, each of the two */
	p = rtw_tx_key_drain_step(RTW_TX_DRAIN_QUEUES, 3, 0, 0, 0, 0);
	CHECK(p == RTW_TX_DRAIN_QUEUES, "frames queued, drain went on (%d)", p);
	p = rtw_tx_key_drain_step(RTW_TX_DRAIN_QUEUES, 0, 1, 0, 1, 0);
	CHECK(p == RTW_TX_DRAIN_AIR, "queues empty, a transfer out: %d", p);
	p = rtw_tx_key_drain_step(RTW_TX_DRAIN_AIR, 0, 1, 0, 2, 0);
	CHECK(p == RTW_TX_DRAIN_AIR, "a transfer out, drain done (%d)", p);
	p = rtw_tx_key_drain_step(RTW_TX_DRAIN_AIR, 0, 0, 1, 2, 0);
	CHECK(p == RTW_TX_DRAIN_AIR, "a frame in the chip, drain done (%d)", p);
	p = rtw_tx_key_drain_step(RTW_TX_DRAIN_AIR, 9, 0, 0, 2, 0);
	CHECK(p == RTW_TX_DRAIN_DONE, "all out, not done (%d)", p);
	p = rtw_tx_key_drain_step(RTW_TX_DRAIN_QUEUES, 0, 0, 0, 0, 0);
	CHECK(p == RTW_TX_DRAIN_DONE, "nothing anywhere, not done at once (%d)", p);
	/* the bound, in both phases; done wins at the bound */
	p = rtw_tx_key_drain_step(RTW_TX_DRAIN_QUEUES, 1, 0, 0, B - 1, 0);
	CHECK(p == RTW_TX_DRAIN_QUEUES, "timed out before the bound (%d)", p);
	p = rtw_tx_key_drain_step(RTW_TX_DRAIN_QUEUES, 1, 0, 0, B, 0);
	CHECK(p == RTW_TX_DRAIN_TIMEOUT, "queues full at the bound: %d", p);
	p = rtw_tx_key_drain_step(RTW_TX_DRAIN_AIR, 0, 0, 1, B - 1, 0);
	CHECK(p == RTW_TX_DRAIN_AIR, "timed out before the bound (%d)", p);
	p = rtw_tx_key_drain_step(RTW_TX_DRAIN_AIR, 0, 0, 1, B, 0);
	CHECK(p == RTW_TX_DRAIN_TIMEOUT, "chip busy at the bound: %d", p);
	p = rtw_tx_key_drain_step(RTW_TX_DRAIN_AIR, 0, 1, 0, B + 50, 0);
	CHECK(p == RTW_TX_DRAIN_TIMEOUT, "transfer out past the bound: %d", p);
	p = rtw_tx_key_drain_step(RTW_TX_DRAIN_AIR, 0, 0, 0, B, 0);
	CHECK(p == RTW_TX_DRAIN_DONE, "all out at the bound: %d", p);
	/* the device goes, the driver stops */
	p = rtw_tx_key_drain_step(RTW_TX_DRAIN_QUEUES, 5, 5, 5, 0, 1);
	CHECK(p == RTW_TX_DRAIN_STOP, "stopping, drain waits (%d)", p);
	p = rtw_tx_key_drain_step(RTW_TX_DRAIN_AIR, 0, 5, 5, 0, 1);
	CHECK(p == RTW_TX_DRAIN_STOP, "stopping, drain waits (%d)", p);
	/* an outcome stays */
	for (p = RTW_TX_DRAIN_DONE; p <= RTW_TX_DRAIN_STOP; p++) {
		CHECK(rtw_tx_key_drain_over(p), "outcome %d is not over", p);
		CHECK(rtw_tx_key_drain_step(p, 1, 1, 1, 0, 0) == p, "outcome %d moved", p);
		CHECK(rtw_tx_key_drain_step(p, 0, 0, 0, B, 1) == p, "outcome %d moved", p);
	}
	CHECK(!rtw_tx_key_drain_over(RTW_TX_DRAIN_QUEUES) && !rtw_tx_key_drain_over(RTW_TX_DRAIN_AIR), "a wait is over");

	/* the count moves when the wait leaves QUEUES, and only then; a DONE seen before the move is looked at again */
	for (p = RTW_TX_DRAIN_QUEUES; p <= RTW_TX_DRAIN_STOP; p++) {
		for (q = RTW_TX_DRAIN_QUEUES; q <= RTW_TX_DRAIN_STOP; q++)
			CHECK(rtw_tx_key_drain_moves_count(p, q) == (p == RTW_TX_DRAIN_QUEUES && q != RTW_TX_DRAIN_QUEUES),
			      "from %d to %d the count moves wrong", p, q);
		CHECK(rtw_tx_key_drain_after_move(p) == (p == RTW_TX_DRAIN_DONE ? RTW_TX_DRAIN_AIR : p),
		      "after a move %d becomes %d", p, rtw_tx_key_drain_after_move(p));
	}
	/* a wait that starts at AIR moves the count with its hold; one that starts at QUEUES does not */
	for (g = 0; g < 256; g++) {
		u8 gen = (u8)g;

		CHECK(rtw_tx_key_held(rtw_tx_key_hold_for(gen, RTW_TX_DRAIN_AIR)) &&
		      rtw_tx_key_held(rtw_tx_key_hold_for(gen, RTW_TX_DRAIN_QUEUES)), "the hold of %u does not hold", g);
		CHECK(rtw_tx_key_frame_stale(rtw_tx_key_hold_for(gen, RTW_TX_DRAIN_AIR), gen, 1, 0),
		      "a removal leaves the frames of %u current", g);
		CHECK(!rtw_tx_key_frame_stale(rtw_tx_key_hold_for(gen, RTW_TX_DRAIN_QUEUES), gen, 1, 0),
		      "a replacement makes the frames of %u stale before its queues are out", g);
	}
}

/*
 * The model. One station. Keys are numbered; key 0 is none. sw_key is the
 * key the software side holds, cam_key what the CAM holds (0: empty),
 * in_hw the owner flag. A frame is bound (as update_attrib_sec_info does)
 * and waits in the station's queues; one parked in an AP's power-save
 * queue is not waited for and is released later. A queued frame is
 * serialized in any order (the fail-safe is the only thing between it and
 * a transfer), then waits in a transfer or the chip, where nothing recalls
 * it, until the MAC sends it, oldest first. Checked at every frame that
 * leaves: a frame the MAC encrypts finds the key it was numbered for in the
 * CAM, and no (key, number) pair leaves twice. Exempt, and counted, are the
 * frames still in flight when a wait reached its bound or when the table
 * was wiped without one.
 *
 * A hand-over's wait is a sequence of looks. Between a look and what the
 * wait does with it, and between the end of the wait and the switch,
 * anything else may happen, as in the driver.
 */
#define MQ 64
#define MF 16
#define MC 8
#define ML 6	/* looks until the bound */
struct m_frame {
	u8 gen, hw, parked, residual;
	unsigned int key;
	u64 pn;
};

struct m_sta {
	u8 gen, in_hw;
	unsigned int sw_key, cam_key, next_key;
	u64 pn;
	struct m_frame q[MQ];
	unsigned int n;
	/* in a transfer or the chip, oldest first */
	struct m_frame fl[MF];
	unsigned int nfl;
	/* the hand-over: 1 waiting, 2 the wait is over and the switch is due */
	int handover, looked, blocked;
	enum rtw_key_handover kind;
	enum rtw_tx_drain phase, next;
	unsigned int looks;
	/* set-key commands on their way, oldest first; key 0 clears the entry */
	struct { unsigned int key; u8 gen; } cmd[MC];
	unsigned int ncmd;
	u64 sent[MQ * 4][2];
	unsigned int nsent;
};

struct m_count {
	unsigned long left, dropped, hw, switches, late, refused, waits, timeouts, residual;
};

/* the MAC sends the oldest frame in flight */
static void m_air(struct m_sta *s, struct m_count *c)
{
	struct m_frame f = s->fl[0];
	unsigned int j;

	memmove(&s->fl[0], &s->fl[1], sizeof(s->fl[0]) * --s->nfl);
	for (j = 0; j < s->nsent; j++)
		CHECK(s->sent[j][0] != f.key || s->sent[j][1] != f.pn, "key %u number %llu left twice", f.key,
		      (unsigned long long)f.pn);
	if (s->nsent == MQ * 4)
		s->nsent = 0;
	s->sent[s->nsent][0] = f.key;
	s->sent[s->nsent++][1] = f.pn;
	if (f.residual) {
		c->residual++;
		return;
	}
	if (f.hw)
		CHECK(s->cam_key == f.key, "a frame numbered for key %u meets key %u in the CAM", f.key, s->cam_key);
	c->left++;
}

/* a queued frame, any one not parked, is serialized: dropped when stale, else it is in flight */
static void m_serialize(struct m_sta *s, struct t_rng *r, struct m_count *c)
{
	unsigned int i, k, ready = 0;
	struct m_frame f;

	for (i = 0; i < s->n; i++)
		ready += !s->q[i].parked;
	if (s->blocked || !ready || s->nfl == MF)
		return;
	for (i = 0, k = t_below(r, ready);; i++)
		if (!s->q[i].parked && !k--)
			break;
	f = s->q[i];
	s->q[i] = s->q[--s->n];
	if (rtw_tx_key_frame_stale(s->gen, f.gen, 1, !f.hw)) {
		c->dropped++;
		return;
	}
	s->fl[s->nfl++] = f;
}

/* what is still in flight leaves under whatever the CAM holds then */
static void m_left_behind(struct m_sta *s)
{
	unsigned int i;

	for (i = 0; i < s->nfl; i++)
		s->fl[i].residual = 1;
}

/*
 * A clear. The key leaves the MAC for TX (owner flag and count in one
 * step); a clear that can wait lets what is in flight leave first while
 * the entry still holds the key, if the MAC had the key, until the bound;
 * then the entry goes. A wipe that cannot wait leaves it all behind.
 */
static void m_clear(struct m_sta *s, struct t_rng *r, struct m_count *c, int can_wait)
{
	int was_in_hw = s->in_hw;

	s->gen = rtw_tx_key_out_of_hw(s->gen, was_in_hw);
	s->in_hw = 0;
	if (!can_wait) {
		m_left_behind(s);
	} else if (rtw_tx_key_clear_drain_wanted(s->cam_key != 0, 1, was_in_hw)) {
		while (s->nfl && t_below(r, 8))
			m_air(s, c);
		if (s->nfl)
			c->timeouts++;
		m_left_behind(s);
	}
	s->cam_key = 0;
}

static void m_cmd(struct m_sta *s, unsigned int key)
{
	CHECK(s->ncmd < MC, "the model ran out of command slots");
	s->cmd[s->ncmd].key = key;
	s->cmd[s->ncmd++].gen = s->gen;
}

/* the key and the number are written (rtw_tx_key_handover_end()), the set-key command is queued */
static void m_switch(struct m_sta *s, struct m_count *c)
{
	s->in_hw = 0;
	s->gen = rtw_tx_key_switch(s->gen);
	s->sw_key = s->kind == RTW_KEY_REMOVE ? 0 : s->next_key++;
	s->pn = 0;
	m_cmd(s, s->sw_key);
	c->switches++;
}

/* the oldest command: a clear, or a write that may set the flag */
static void m_run_cmd(struct m_sta *s, struct t_rng *r, struct m_count *c)
{
	if (!s->ncmd)
		return;
	if (!s->cmd[0].key) {
		m_clear(s, r, c, 1);
	} else {
		s->cam_key = s->cmd[0].key;
		if (rtw_tx_key_cmd_current(s->gen, s->cmd[0].gen))
			s->in_hw = 1;
		else
			c->late++;
	}
	memmove(&s->cmd[0], &s->cmd[1], sizeof(s->cmd[0]) * --s->ncmd);
}

/* one step of the hand-over's wait: a look, or what the wait does with the last one, or the switch */
static void m_wait(struct m_sta *s, struct m_count *c)
{
	unsigned int queued = 0, i;
	int moved = 0;

	if (s->handover == 2) {
		m_switch(s, c);
		s->handover = 0;
		return;
	}
	if (!s->looked) {
		for (i = 0; i < s->n; i++)
			queued += !s->q[i].parked;
		s->next = rtw_tx_key_drain_step(s->phase, queued, s->nfl, 0, s->looks++ * (RTW_TX_KEY_DRAIN_MS / ML), 0);
		s->looked = 1;
		return;
	}
	s->looked = 0;
	if (rtw_tx_key_drain_moves_count(s->phase, s->next)) {
		s->gen = rtw_tx_key_bump(s->gen);
		s->next = rtw_tx_key_drain_after_move(s->next);
		moved = 1;
	}
	s->phase = s->next;
	if (!rtw_tx_key_drain_over(s->phase)) {
		/* after a move the driver looks again at once, without the block */
		if (s->phase == RTW_TX_DRAIN_AIR && !moved)
			s->blocked = 1;
		return;
	}
	if (s->phase == RTW_TX_DRAIN_TIMEOUT) {
		c->timeouts++;
		m_left_behind(s);
	}
	s->blocked = 0;
	s->handover = 2;
}

static void test_model(unsigned long iters, struct t_rng *r)
{
	struct m_sta s;
	struct m_count c;
	unsigned long it;

	memset(&s, 0, sizeof(s));
	memset(&c, 0, sizeof(c));
	s.next_key = 1;
	for (it = 0; it < iters; it++) {
		switch (t_below(r, 32)) {
		case 0: case 1: case 2: case 3: case 4: case 5: case 6: case 7: /* bind */
			if (!s.sw_key || s.n == MQ)
				break;
			if (rtw_tx_key_held(s.gen)) {
				CHECK(s.handover, "a hold outlives its hand-over");
				c.refused++;
				break;
			}
			s.q[s.n].gen = s.gen;
			s.q[s.n].hw = s.in_hw;
			s.q[s.n].parked = !t_below(r, 6);
			s.q[s.n].residual = 0;
			s.q[s.n].key = s.sw_key;
			s.q[s.n].pn = ++s.pn;
			c.hw += s.in_hw;
			s.n++;
			break;
		case 8: case 30: /* a power-save poll releases a parked frame */
			if (s.n)
				s.q[t_below(r, s.n)].parked = 0;
			break;
		case 9: case 10: case 11: case 12: case 13: case 14: /* serialize one, any one */
			m_serialize(&s, r, &c);
			break;
		case 15: case 16: case 17: case 18: case 19: case 20: /* the MAC sends one */
			if (s.nfl)
				m_air(&s, &c);
			break;
		case 21: /* a hand-over of another key (first or replacement), or a removal */
			if (s.handover || s.ncmd >= MC / 2 || t_below(r, 2))
				break;
			s.kind = !s.sw_key ? RTW_KEY_FIRST : t_below(r, 4) ? RTW_KEY_REPLACE : RTW_KEY_REMOVE;
			if (!rtw_tx_key_drain_wanted(s.kind, s.in_hw)) {
				m_switch(&s, &c);
				break;
			}
			s.phase = rtw_tx_key_drain_start(s.kind);
			s.gen = rtw_tx_key_hold_for(s.gen, s.phase);
			s.handover = 1;
			s.looked = 0;
			s.looks = 0;
			c.waits++;
			break;
		case 22: case 23: case 24: case 25:
			if (s.handover)
				m_wait(&s, &c);
			break;
		case 26: case 27: case 28:
			m_run_cmd(&s, r, &c);
			break;
		case 29: /* a wipe that does not wait (chip init, a mode change through WEXT), the key written back */
			if (t_below(r, 8) || s.ncmd >= MC / 2)
				break;
			m_clear(&s, r, &c, 0);
			if (s.sw_key)
				m_cmd(&s, s.sw_key);
			break;
		default:
			break;
		}
		CHECK(!s.in_hw || s.cam_key == s.sw_key, "the flag is set over key %u, the software key is %u", s.cam_key, s.sw_key);
	}
	CHECK(c.left > iters / 32 && c.dropped && c.hw > iters / 64 && c.switches > iters / 256 && c.late &&
	      c.refused && c.waits > iters / 512 && c.timeouts && c.residual && c.residual < c.left / 8,
	      "the model did not exercise its paths: %lu left, %lu dropped, %lu for the MAC, %lu switches, %lu late commands, "
	      "%lu refused, %lu waits, %lu timeouts, %lu left behind",
	      c.left, c.dropped, c.hw, c.switches, c.late, c.refused, c.waits, c.timeouts, c.residual);
}

/*
 * The window of a replacement's wait, step by step: the wait finds the
 * station's queues and the air empty; before it acts on that look, a
 * power-save poll releases a frame numbered for the old key and the frame
 * is serialized. The wait must not end on that look: the frame would still
 * be in flight when the new key is written.
 */
static void test_window(struct t_rng *r)
{
	struct m_sta s;
	struct m_count c;

	memset(&s, 0, sizeof(s));
	memset(&c, 0, sizeof(c));
	s.sw_key = s.cam_key = 1;
	s.next_key = 2;
	s.in_hw = 1;
	s.q[s.n].gen = s.gen;
	s.q[s.n].hw = 1;
	s.q[s.n].parked = 1;
	s.q[s.n].key = s.sw_key;
	s.q[s.n++].pn = ++s.pn;

	s.kind = RTW_KEY_REPLACE;
	s.phase = rtw_tx_key_drain_start(s.kind);
	s.gen = rtw_tx_key_hold_for(s.gen, s.phase);
	s.handover = 1;
	m_wait(&s, &c);			/* the look: nothing queued but the parked frame, nothing in flight */
	s.q[0].parked = 0;		/* released */
	m_serialize(&s, r, &c);
	CHECK(s.nfl == 1, "the released frame was not serialized (%u in flight)", s.nfl);
	m_wait(&s, &c);			/* the wait acts on its look */
	while (s.handover == 1) {
		m_wait(&s, &c);
		m_wait(&s, &c);
		if (s.nfl)
			m_air(&s, &c);
	}
	m_wait(&s, &c);			/* the switch */
	m_run_cmd(&s, r, &c);
	CHECK(s.cam_key == 2 && s.in_hw, "the new key is not in the MAC (CAM %u, flag %u)", s.cam_key, s.in_hw);
	while (s.nfl)
		m_air(&s, &c);
	CHECK(c.left == 1 && !c.residual && !c.dropped, "the released frame: %lu left, %lu left behind, %lu dropped",
	      c.left, c.residual, c.dropped);
}

/* the clear's drain gate and the AP block, every input */
static void test_clear(void)
{
	int e, f, w;

	for (e = 0; e < 2; e++)
		for (f = 0; f < 2; f++)
			for (w = 0; w < 2; w++)
				CHECK(rtw_tx_key_clear_drain_wanted(e, f, w) == (e && (!f || w)),
				      "clear drain: entry %d, station %d, in hw %d", e, f, w);
	CHECK(!rtw_tx_key_clear_drain_wanted(0, 0, 1), "a clear without an entry waits");
	CHECK(rtw_tx_key_clear_drain_wanted(1, 0, 0), "a clear for a station that is gone does not wait");
	CHECK(rtw_tx_key_clear_drain_wanted(1, 1, 1), "a clear of a key in the MAC does not wait");
	CHECK(!rtw_tx_key_clear_drain_wanted(1, 1, 0), "a clear after a hand-over waits again");

	CHECK(rtw_tx_key_ap_blocked(0, 1), "a station without a key gets data in an 802.1X BSS");
	CHECK(!rtw_tx_key_ap_blocked(1, 1), "a station with a key is refused data");
	CHECK(!rtw_tx_key_ap_blocked(0, 0), "a station of an open BSS is refused data");
	CHECK(!rtw_tx_key_ap_blocked(1, 0), "a station with a key in an open BSS is refused data");
}

void test_txkey(unsigned long iters, u64 seed)
{
	struct t_rng r = { seed ^ 0x74786b6579ULL };

	test_gen();
	test_drain();
	test_clear();
	test_window(&r);
	test_model(iters * 4 + 20000, &r);
}
