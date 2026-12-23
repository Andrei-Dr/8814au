// SPDX-License-Identifier: GPL-2.0
/*
 * Replay protection state (include/rtw_rx_pn.h): where the packet number
 * sits in a CCMP and a TKIP header, which numbers a key still accepts, and
 * what a key installation leaves behind. The driver's RX path asks these
 * functions and nothing else whether a protected frame is a replay.
 */
#include "t.h"
#include "rtw_rx_pn.h"

#define PN_MAX	0xffffffffffffULL

static void put_ccmp(u8 *h, u64 pn, u8 keyid, u8 rsvd)
{
	h[0] = (u8)pn;
	h[1] = (u8)(pn >> 8);
	h[2] = rsvd;
	h[3] = (u8)(0x20 | (keyid << 6));
	h[4] = (u8)(pn >> 16);
	h[5] = (u8)(pn >> 24);
	h[6] = (u8)(pn >> 32);
	h[7] = (u8)(pn >> 40);
}

static void put_tkip(u8 *h, u64 tsc, u8 keyid, u8 seed)
{
	h[0] = (u8)(tsc >> 8);	/* TSC1 */
	h[1] = seed;		/* WEP seed */
	h[2] = (u8)tsc;		/* TSC0 */
	h[3] = (u8)(0x20 | (keyid << 6));
	h[4] = (u8)(tsc >> 16);
	h[5] = (u8)(tsc >> 24);
	h[6] = (u8)(tsc >> 32);
	h[7] = (u8)(tsc >> 40);
}

static void test_parse(struct t_rng *r)
{
	static const u8 ccmp_vec[8] = { 0x01, 0x02, 0x00, 0x20, 0x03, 0x04, 0x05, 0x06 };
	static const u8 tkip_vec[8] = { 0x02, 0x7f, 0x01, 0x60, 0x03, 0x04, 0x05, 0x06 };
	unsigned int i;
	u8 *h;
	u8 b[8];

	/* fixed vectors, written out byte by byte and not through put_*() */
	CHECK(rtw_rx_pn_ccmp(ccmp_vec) == 0x060504030201ULL, "CCMP header read as %llx",
	      (unsigned long long)rtw_rx_pn_ccmp(ccmp_vec));
	CHECK(rtw_rx_pn_tkip(tkip_vec) == 0x060504030201ULL, "TKIP header read as %llx",
	      (unsigned long long)rtw_rx_pn_tkip(tkip_vec));

	for (i = 0; i < 2000; i++) {
		u64 pn = t_rand(r) & PN_MAX;

		/* exactly 8 bytes: a read past the header trips the sanitizer */
		put_ccmp(b, pn, (u8)t_below(r, 4), (u8)t_rand(r));
		h = t_exact(b, 8);
		CHECK(rtw_rx_pn_ccmp(h) == pn, "CCMP packet number %llx read back wrong", (unsigned long long)pn);
		t_exact_free(h, 8);

		put_tkip(b, pn, (u8)t_below(r, 4), (u8)t_rand(r));
		h = t_exact(b, 8);
		CHECK(rtw_rx_pn_tkip(h) == pn, "TKIP sequence counter %llx read back wrong", (unsigned long long)pn);
		t_exact_free(h, 8);
	}
}

static void test_put(struct t_rng *r)
{
	static const u8 vec[8] = { 0x01, 0x02, 0x00, 0xa0, 0x03, 0x04, 0x05, 0x06 };
	unsigned int i;
	u8 b[8];

	rtw_rx_pn_put_ccmp(b, 0x060504030201ULL, 2);
	CHECK(!memcmp(b, vec, 8), "CCMP header written as %02x %02x %02x %02x ...", b[0], b[1], b[2], b[3]);
	for (i = 0; i < 500; i++) {
		u64 pn = t_rand(r) & PN_MAX;
		u8 keyid = (u8)t_below(r, 4);
		u8 *h = t_exact(b, 8);

		rtw_rx_pn_put_ccmp(h, pn, keyid);
		CHECK(rtw_rx_pn_ccmp(h) == pn && (h[3] >> 6) == keyid && (h[3] & 0x20) && h[2] == 0,
		      "CCMP header for %llx key %u does not read back", (unsigned long long)pn, keyid);
		t_exact_free(h, 8);
	}
}

static void test_highest(void)
{
	struct rtw_rx_pn st;

	rtw_rx_pn_reset(&st, 0, 0);
	CHECK(rtw_rx_pn_highest(&st) == 0, "a new key reports a packet number");
	rtw_rx_pn_reset(&st, 1, 0);
	CHECK(rtw_rx_pn_highest(&st) == 0, "a new TKIP key reports a sequence counter");
	rtw_rx_pn_reset(&st, 0, 77);
	CHECK(rtw_rx_pn_highest(&st) == 77, "the key's sequence counter is not its highest number");
	rtw_rx_pn_commit(&st, 4, 900);
	rtw_rx_pn_commit(&st, RTW_RX_PN_SLOT_MGMT, 1200);
	rtw_rx_pn_commit(&st, 9, 1000);
	CHECK(rtw_rx_pn_highest(&st) == 1200, "highest number %llu, not 1200",
	      (unsigned long long)rtw_rx_pn_highest(&st));
}

static void test_slots(void)
{
	unsigned int tid;

	for (tid = 0; tid < 16; tid++)
		CHECK(rtw_rx_pn_slot(1, tid) == tid, "QoS TID %u in slot %u", tid, rtw_rx_pn_slot(1, tid));
	/* a TID is 4 bits: nothing wider may index the state */
	CHECK(rtw_rx_pn_slot(1, 0x1f) == 15, "TID not masked to 4 bits");
	CHECK(rtw_rx_pn_slot(0, 5) == RTW_RX_PN_SLOT_NONQOS, "non-QoS data not in its own slot");
	CHECK(RTW_RX_PN_SLOT_NONQOS < RTW_RX_PN_SLOTS && RTW_RX_PN_SLOT_MGMT < RTW_RX_PN_SLOTS
	      && RTW_RX_PN_SLOT_NONQOS != RTW_RX_PN_SLOT_MGMT && RTW_RX_PN_SLOT_NONQOS >= 16
	      && RTW_RX_PN_SLOT_MGMT >= 16, "slots overlap");
}

static void test_strict(void)
{
	struct rtw_rx_pn st;
	unsigned int s;

	/* a new CCMP key without a receive sequence counter: 0 is never valid, 1 is the first */
	memset(&st, 0xa5, sizeof(st));
	rtw_rx_pn_reset(&st, 0, 0);
	for (s = 0; s < RTW_RX_PN_SLOTS; s++) {
		CHECK(!rtw_rx_pn_fresh(&st, s, 0), "slot %u: packet number 0 accepted on a new CCMP key", s);
		CHECK(rtw_rx_pn_fresh(&st, s, 1), "slot %u: packet number 1 refused on a new CCMP key", s);
		CHECK(rtw_rx_pn_fresh(&st, s, PN_MAX), "slot %u: the largest packet number refused", s);
	}

	/* strictly greater than the last one accepted */
	rtw_rx_pn_commit(&st, 3, 100);
	CHECK(!rtw_rx_pn_fresh(&st, 3, 100), "the same packet number accepted twice");
	CHECK(!rtw_rx_pn_fresh(&st, 3, 99), "a smaller packet number accepted");
	CHECK(!rtw_rx_pn_fresh(&st, 3, 0), "packet number 0 accepted after 100");
	CHECK(rtw_rx_pn_fresh(&st, 3, 101), "the next packet number refused");
	CHECK(rtw_rx_pn_fresh(&st, 3, 100000), "a gap refused");

	/* slots do not see each other */
	for (s = 0; s < RTW_RX_PN_SLOTS; s++)
		if (s != 3)
			CHECK(rtw_rx_pn_fresh(&st, s, 1), "slot %u moved by a commit to slot 3", s);

	/* the receive sequence counter the key came with: the first valid number is the one after it */
	rtw_rx_pn_reset(&st, 0, 500);
	for (s = 0; s < RTW_RX_PN_SLOTS; s++) {
		CHECK(!rtw_rx_pn_fresh(&st, s, 500), "slot %u: the key's own sequence counter accepted", s);
		CHECK(!rtw_rx_pn_fresh(&st, s, 499), "slot %u: a number below the key's sequence counter accepted", s);
		CHECK(rtw_rx_pn_fresh(&st, s, 501), "slot %u: the number after the key's sequence counter refused", s);
	}

	/* a new key forgets the old one's numbers */
	rtw_rx_pn_commit(&st, 0, 1000000);
	rtw_rx_pn_reset(&st, 0, 0);
	CHECK(rtw_rx_pn_fresh(&st, 0, 1), "a new key still refuses what the old key had seen");

	/* an exhausted packet number space accepts nothing more */
	rtw_rx_pn_commit(&st, 7, PN_MAX);
	CHECK(!rtw_rx_pn_fresh(&st, 7, PN_MAX), "the last packet number accepted twice");
	CHECK(!rtw_rx_pn_fresh(&st, 7, 0), "packet number 0 accepted after the last one (wrapped)");
	CHECK(!rtw_rx_pn_fresh(&st, 7, 1), "packet number 1 accepted after the last one (wrapped)");
}

static void test_tkip(void)
{
	struct rtw_rx_pn st;

	/*
	 * TKIP: a transmitter may start a new key at sequence counter 0, so
	 * a key installed without a receive sequence counter takes 0, once.
	 */
	rtw_rx_pn_reset(&st, 1, 0);
	CHECK(rtw_rx_pn_fresh(&st, 0, 0), "sequence counter 0 refused on a new TKIP key");
	CHECK(rtw_rx_pn_fresh(&st, 0, 1), "sequence counter 1 refused on a new TKIP key");
	rtw_rx_pn_commit(&st, 0, 0);
	CHECK(!rtw_rx_pn_fresh(&st, 0, 0), "sequence counter 0 accepted twice");
	CHECK(rtw_rx_pn_fresh(&st, 0, 1), "sequence counter 1 refused after 0");

	/* with a receive sequence counter there is no such exception */
	rtw_rx_pn_reset(&st, 1, 9);
	CHECK(!rtw_rx_pn_fresh(&st, 0, 9), "the TKIP key's own sequence counter accepted");
	CHECK(!rtw_rx_pn_fresh(&st, 0, 0), "sequence counter 0 accepted below the key's own");
	CHECK(rtw_rx_pn_fresh(&st, 0, 10), "the sequence counter after the key's own refused");
}

static void test_frag(void)
{
	/* CCMP: the fragments of one MSDU carry consecutive packet numbers */
	CHECK(rtw_rx_pn_frag_follows(1, 41, 42), "consecutive CCMP fragment refused");
	CHECK(!rtw_rx_pn_frag_follows(1, 41, 43), "CCMP fragment with a gap accepted");
	CHECK(!rtw_rx_pn_frag_follows(1, 41, 41), "CCMP fragment with the same packet number accepted");
	CHECK(!rtw_rx_pn_frag_follows(1, 41, 40), "CCMP fragment with a smaller packet number accepted");
	CHECK(!rtw_rx_pn_frag_follows(1, PN_MAX, 0), "CCMP fragment accepted across the end of the number space");
	/* TKIP: increasing, as the Michael MIC covers the whole MSDU */
	CHECK(rtw_rx_pn_frag_follows(0, 41, 42), "next TKIP fragment refused");
	CHECK(rtw_rx_pn_frag_follows(0, 41, 50), "later TKIP fragment refused");
	CHECK(!rtw_rx_pn_frag_follows(0, 41, 41), "TKIP fragment with the same sequence counter accepted");
	CHECK(!rtw_rx_pn_frag_follows(0, 41, 40), "TKIP fragment with a smaller sequence counter accepted");
}

/*
 * Against a model that remembers the largest number accepted per slot: a
 * frame is fresh exactly when its number is larger, whatever the order of
 * arrival, resets and commits in between.
 */
static void test_model(unsigned long iters, struct t_rng *r)
{
	struct rtw_rx_pn st;
	u64 last[RTW_RX_PN_SLOTS];
	u8 any[RTW_RX_PN_SLOTS];	/* TKIP with no sequence counter: nothing accepted yet */
	unsigned long n;
	unsigned int s;
	int tkip = 0;

	rtw_rx_pn_reset(&st, 0, 0);
	memset(last, 0, sizeof(last));
	memset(any, 0, sizeof(any));

	for (n = 0; n < iters; n++) {
		u64 pn;
		int want, got;

		if (t_below(r, 400) == 0) {
			u64 rsc = t_below(r, 3) ? 0 : (t_rand(r) & PN_MAX) >> t_below(r, 48);

			tkip = (int)t_below(r, 2);
			rtw_rx_pn_reset(&st, tkip, rsc);
			for (s = 0; s < RTW_RX_PN_SLOTS; s++) {
				last[s] = rsc;
				any[s] = (u8)(tkip && rsc == 0);
			}
		}
		s = t_below(r, RTW_RX_PN_SLOTS);
		switch (t_below(r, 4)) {
		case 0: pn = last[s]; break;
		case 1: pn = last[s] + 1; break;
		case 2: pn = last[s] ? last[s] - 1 - t_below(r, (u32)(last[s] > 1000 ? 1000 : last[s])) : 0; break;
		default: pn = (t_rand(r) & PN_MAX) >> t_below(r, 48); break;
		}
		pn &= PN_MAX;

		want = pn > last[s] || (any[s] && pn == last[s]);
		got = rtw_rx_pn_fresh(&st, s, pn);
		CHECK(got == want, "slot %u %s: number %llx after %llx: fresh %d, model %d", s, tkip ? "TKIP" : "CCMP",
		      (unsigned long long)pn, (unsigned long long)last[s], got, want);
		if (got && t_below(r, 8)) {	/* not every fresh frame passes its MIC */
			rtw_rx_pn_commit(&st, s, pn);
			last[s] = pn;
			any[s] = 0;
		}
	}
}

/* a key handed over: which of the four kinds it is, and the guard time of a first key */
static void test_handover(void)
{
	const u64 J = RTW_RX_KEY_GUARD_PNS;
	enum { NONE, TKIP, CCMP };
	u8 a[32], b[32];
	unsigned int len, i, bit;
	int in_place, has_key, same, ca, cb;
	struct rtw_rx_key k;

	for (i = 0; i < 32; i++)
		a[i] = (u8)(0xa5 ^ (i * 7));
	for (len = 0; len <= 32; len++) {
		memcpy(b, a, 32);
		CHECK(rtw_key_bytes_same(a, b, len), "equal keys of %u bytes differ", len);
		for (i = 0; i < 32; i++)
			for (bit = 0; bit < 8; bit++) {
				b[i] ^= (u8)(1u << bit);
				CHECK(rtw_key_bytes_same(a, b, len) == (i >= len),
				      "%u bytes compared, byte %u bit %u differs", len, i, bit);
				b[i] ^= (u8)(1u << bit);
			}
	}

	/* the reinstallation: the key in place, its cipher, its bytes */
	CHECK(rtw_key_handover_kind(1, CCMP, 1, CCMP, 1) == RTW_KEY_REINSTALL, "the key in place is not recognized");
	CHECK(rtw_key_handover_kind(1, CCMP, 1, CCMP, 0) == RTW_KEY_REPLACE, "another key is taken for the one in place");
	CHECK(rtw_key_handover_kind(1, TKIP, 1, CCMP, 1) == RTW_KEY_REPLACE, "the same bytes under another cipher");
	/* taken away and given again: the bytes are still there, the key is not */
	CHECK(rtw_key_handover_kind(0, CCMP, 1, CCMP, 1) == RTW_KEY_FIRST, "a key after none is not a first key");
	CHECK(rtw_key_handover_kind(1, CCMP, 0, CCMP, 1) == RTW_KEY_REMOVE, "taking the key away keeps it");
	for (in_place = 0; in_place < 2; in_place++)
		for (has_key = 0; has_key < 2; has_key++)
			for (same = 0; same < 2; same++)
				for (ca = NONE; ca <= CCMP; ca++)
					for (cb = NONE; cb <= CCMP; cb++) {
						enum rtw_key_handover want = RTW_KEY_REPLACE;

						if (!has_key)
							want = RTW_KEY_REMOVE;
						else if (!in_place)
							want = RTW_KEY_FIRST;
						else if (same && ca == cb)
							want = RTW_KEY_REINSTALL;
						CHECK(rtw_key_handover_kind(in_place, ca, has_key, cb, same) == want,
						      "in place %d/%d, handed %d/%d, same %d", in_place, ca, has_key, cb, same);
					}

	/* a first key's guard time: the window starts at the key's first number */
	memset(&k, 0, sizeof(k));
	rtw_rx_key_guard_arm(&k, 1000);
	CHECK(!rtw_rx_key_guarded(&k), "a guard time without a key");
	rtw_rx_key_set(&k, 1, 0, 40);
	rtw_rx_key_guard_arm(&k, 1000);
	CHECK(rtw_rx_key_guarded(&k), "a first key gets no guard time");
	CHECK(!rtw_rx_key_leftover(&k, 1, 41, 500) && !rtw_rx_key_leftover(&k, 1, 41 + J - 1, 500)
	      && rtw_rx_key_leftover(&k, 1, 41 + J, 500) && rtw_rx_key_leftover(&k, 1, 40, 500),
	      "the window of a first key is not at its first number");
	CHECK(!rtw_rx_key_leftover(&k, 0, 41 + J, 500), "a frame for software decryption is a leftover");
	CHECK(!rtw_rx_key_leftover(&k, 1, 41 + J, 1000) && !rtw_rx_key_guarded(&k), "a first key's guard time does not end");
	/* a replacement that waits gets its guard time at the switch, not now */
	rtw_rx_key_set(&k, 1, 0, 0);
	rtw_rx_key_guard_arm(&k, 2000);
	CHECK(!rtw_rx_key_guarded(&k), "a guard time for the key in place while its replacement waits");
}

/*
 * The guard time after a key replaced one: a frame the hardware decrypted is
 * the new key's only if its number lies where the new key's can be.
 */
static void test_guard(void)
{
	const u64 J = RTW_RX_KEY_GUARD_PNS;
	const u64 t0 = 0xfffffff0ULL;	/* ticks: close to where 32 bits wrap */
	struct rtw_rx_key k;
	u8 gen;

	memset(&k, 0, sizeof(k));
	CHECK(!rtw_rx_key_guarded(&k) && !rtw_rx_key_leftover(&k, 1, 700000, t0), "a key that replaced none has a guard time");

	/* the old key carried 700000 frames; its replacement starts at 1 */
	rtw_rx_key_set(&k, 1, 0, 0);
	rtw_rx_pn_commit(&k.pn, 0, 700000);
	rtw_rx_key_set(&k, 1, 0, 0);
	gen = rtw_rx_key_cmd_gen(&k);
	rtw_rx_key_switch_start(&k, gen);
	rtw_rx_key_switch_finish(&k, t0 + 100);
	CHECK(rtw_rx_key_guarded(&k), "no guard time after a replacement");

	/* a frame of the old key that was still on its way: dropped, the state untouched */
	CHECK(rtw_rx_key_leftover(&k, 1, 700001, t0), "a leftover of the old key is taken for the new key's");
	CHECK(rtw_rx_key_leftover(&k, 1, 0xffffffffffffULL, t0), "the last packet number is taken for the new key's");
	CHECK(rtw_rx_pn_fresh(&k.pn, 0, 1), "a leftover moved the new key's state");
	/* the window: the first number, the last one inside, the first one outside */
	CHECK(!rtw_rx_key_leftover(&k, 1, 1, t0), "the new key's first frame is dropped");
	CHECK(!rtw_rx_key_leftover(&k, 1, J, t0), "the last number of the window is dropped");
	CHECK(rtw_rx_key_leftover(&k, 1, J + 1, t0), "the first number beyond the window is accepted");
	/* below the first number of a CCMP key there is only 0, which no transmitter sends */
	CHECK(rtw_rx_key_leftover(&k, 1, 0, t0), "a number below the key's first is inside the window");
	/* what software will verify with the key in place cannot be a leftover */
	CHECK(!rtw_rx_key_leftover(&k, 0, 700001, t0), "a frame software decrypts is dropped by its number");

	/*
	 * Inside the window one state judges, the new key's: a frame of the new
	 * key that was delivered is a replay, whatever the old key's state in
	 * that slot was (TID 5 never saw a frame of the old key).
	 */
	CHECK(!rtw_rx_key_leftover(&k, 1, 5, t0) && rtw_rx_pn_fresh(&k.pn, 5, 5), "the new key's frame is not accepted");
	rtw_rx_pn_commit(&k.pn, 5, 5);
	CHECK(!rtw_rx_key_leftover(&k, 1, 5, t0) && !rtw_rx_pn_fresh(&k.pn, 5, 5),
	      "a replayed frame of the new key is accepted inside the guard time");

	/* the guard time ends by the clock, at its end and not a tick before, across the 32-bit wrap */
	CHECK(rtw_rx_key_leftover(&k, 1, 700001, t0 + 99) && rtw_rx_key_guarded(&k), "the guard time ended early");
	CHECK(!rtw_rx_key_leftover(&k, 1, 700001, t0 + 100), "the guard time did not end");
	CHECK(!rtw_rx_key_guarded(&k), "the guard time is not over for good");
	CHECK(!rtw_rx_key_leftover(&k, 1, 700001, t0), "a clock that goes back reopens the guard time");

	/* a second replacement inside a guard time: its own window (a group key: the first number follows the counter handed over) */
	rtw_rx_key_set(&k, 1, 0, 0);
	gen = rtw_rx_key_cmd_gen(&k);
	rtw_rx_key_switch_start(&k, gen);
	rtw_rx_key_switch_finish(&k, 1000);
	rtw_rx_key_set(&k, 1, 0, 5000);
	gen = rtw_rx_key_cmd_gen(&k);
	CHECK(rtw_rx_key_leftover(&k, 1, 5000 + J, 10), "the window moved before the switch");
	rtw_rx_key_switch_start(&k, gen);
	rtw_rx_key_switch_finish(&k, 2000);
	CHECK(!rtw_rx_key_leftover(&k, 1, 5001, 1500), "the second replacement's first frame is dropped");
	CHECK(rtw_rx_key_leftover(&k, 1, 5000, 1500) && rtw_rx_key_leftover(&k, 1, 1, 1500),
	      "numbers below the second replacement's first are accepted");
	CHECK(!rtw_rx_key_leftover(&k, 1, 5000 + J, 1500) && rtw_rx_key_leftover(&k, 1, 5001 + J, 1500),
	      "the second window is not anchored on its key's first number");
	CHECK(rtw_rx_key_leftover(&k, 1, 1, 1999), "the second guard time ended with the first");

	/* TKIP without a sequence counter starts at 0 */
	rtw_rx_key_set(&k, 1, 1, 0);
	gen = rtw_rx_key_cmd_gen(&k);
	rtw_rx_key_switch_start(&k, gen);
	rtw_rx_key_switch_finish(&k, 3000);
	CHECK(!rtw_rx_key_leftover(&k, 1, 0, 2500) && !rtw_rx_key_leftover(&k, 1, J - 1, 2500)
	      && rtw_rx_key_leftover(&k, 1, J, 2500), "the TKIP window does not start at 0");

	/* the key taken away, and a first key after it: no guard time left over */
	rtw_rx_key_set(&k, 0, 0, 0);
	CHECK(!rtw_rx_key_guarded(&k), "a key that was taken away keeps its guard time");
	rtw_rx_key_set(&k, 1, 0, 0);
	CHECK(!rtw_rx_key_guarded(&k) && !rtw_rx_key_leftover(&k, 1, 700001, 2500), "a first key has a guard time");

	/*
	 * A replacement whose command had started when "no key" was handed
	 * over: the command's end finds nothing to switch, and the next first
	 * key must not stay blocked.
	 */
	rtw_rx_key_set(&k, 1, 0, 0);
	gen = rtw_rx_key_cmd_gen(&k);
	rtw_rx_key_switch_start(&k, gen);
	CHECK(rtw_rx_key_blocked(&k), "not blocked while the hardware key is written");
	rtw_rx_key_set(&k, 0, 0, 0);
	CHECK(!rtw_rx_key_switch_due(&k, gen), "a key that was taken away still switches");
	CHECK(!rtw_rx_key_blocked(&k), "a key that was taken away is still blocked");
	rtw_rx_key_set(&k, 1, 0, 0);
	CHECK(!rtw_rx_key_blocked(&k) && rtw_rx_key_cmd_gen(&k) == 0, "the first key after it is blocked");
	/* the same with the first key arriving while the old command is still blocked */
	rtw_rx_key_set(&k, 1, 0, 0);
	gen = rtw_rx_key_cmd_gen(&k);
	rtw_rx_key_switch_start(&k, gen);
	k.installed = 0;	/* the association reset its keys */
	rtw_rx_key_set(&k, 1, 0, 0);
	CHECK(!rtw_rx_key_blocked(&k), "a first key inherits the block of a replacement that never finished");
	/* and a first key that finds a guard time: it replaced nothing */
	rtw_rx_key_set(&k, 1, 0, 0);
	gen = rtw_rx_key_cmd_gen(&k);
	rtw_rx_key_switch_start(&k, gen);
	rtw_rx_key_switch_finish(&k, 9000);
	k.installed = 0;
	rtw_rx_key_set(&k, 1, 0, 0);
	CHECK(!rtw_rx_key_guarded(&k) && !rtw_rx_key_leftover(&k, 1, 700001, 8000), "a first key inherits a guard time");
}


/*
 * A key and the key that replaces it. The replacement is handed over first
 * (rtw_rx_key_set) and reaches the hardware later, with the set-key command
 * that carries its generation: only then, and only for that command, does
 * the new key's state take the place of the old one.
 */
static void test_rekey(void)
{
	struct rtw_rx_key k;
	unsigned int i;
	u8 gen, gen2;

	memset(&k, 0, sizeof(k));
	/* no key yet: nothing waits, no command carries anything */
	CHECK(rtw_rx_key_cmd_gen(&k) == 0, "a station without a key has a replacement waiting");
	CHECK(!rtw_rx_key_blocked(&k), "a station without a key is blocked");

	/* the first key: its state is in place at once */
	rtw_rx_key_set(&k, 1, 0, 40);
	CHECK(rtw_rx_key_cmd_gen(&k) == 0, "the first key waits for a command");
	CHECK(!rtw_rx_pn_fresh(&k.pn, 0, 40) && rtw_rx_pn_fresh(&k.pn, 0, 41), "the first key's state is not in place");
	/* its command carries no replacement: start and finish change nothing */
	rtw_rx_key_switch_start(&k, 0);
	CHECK(!rtw_rx_key_blocked(&k), "a command without a replacement blocks the key");
	CHECK(!rtw_rx_key_switch_due(&k, 0), "a command without a replacement switches the key");

	/* the old key in use */
	rtw_rx_pn_commit(&k.pn, 0, 500000);
	rtw_rx_pn_commit(&k.pn, 5, 400000);

	/* a replacement is handed over: the old key's state stays until the command */
	rtw_rx_key_set(&k, 1, 0, 0);
	gen = rtw_rx_key_cmd_gen(&k);
	CHECK(gen != 0, "a replacement key has no generation");
	CHECK(!rtw_rx_key_blocked(&k), "blocked before the command runs");
	CHECK(!rtw_rx_pn_fresh(&k.pn, 0, 500000) && rtw_rx_pn_fresh(&k.pn, 0, 500001),
	      "the old key's state changed when the replacement was handed over");
	CHECK(!rtw_rx_pn_fresh(&k.pn, 0, 1), "the new key's numbers accepted before the switch");
	/*
	 * Management frames are decrypted in software, with the key that was
	 * just handed over: their slot is the new key's from this moment.
	 */
	CHECK(rtw_rx_pn_fresh(&k.pn, RTW_RX_PN_SLOT_MGMT, 1) && !rtw_rx_pn_fresh(&k.pn, RTW_RX_PN_SLOT_MGMT, 0),
	      "the management slot did not change keys when the replacement was handed over");
	rtw_rx_pn_commit(&k.pn, RTW_RX_PN_SLOT_MGMT, 3);

	/* a command that carries no replacement, or another one, in between: nothing */
	rtw_rx_key_switch_start(&k, 0);
	rtw_rx_key_switch_start(&k, (u8)(gen + 1));
	CHECK(!rtw_rx_key_blocked(&k), "another command blocks the key");
	CHECK(!rtw_rx_key_switch_due(&k, 0) && !rtw_rx_key_switch_due(&k, (u8)(gen + 1)),
	      "another command switches the key");

	/* the command: blocked from its start to its end, then the new state */
	rtw_rx_key_switch_start(&k, gen);
	CHECK(rtw_rx_key_blocked(&k), "not blocked while the hardware key is written");
	CHECK(rtw_rx_key_switch_due(&k, gen), "the command that carries the replacement does not switch");
	rtw_rx_key_switch_finish(&k, 0);
	CHECK(!rtw_rx_key_blocked(&k), "still blocked after the switch");
	CHECK(rtw_rx_key_cmd_gen(&k) == 0, "a replacement still waits after the switch");
	for (i = 0; i < RTW_RX_PN_SLOTS; i++)
		if (i != RTW_RX_PN_SLOT_MGMT)
			CHECK(rtw_rx_pn_fresh(&k.pn, i, 1) && !rtw_rx_pn_fresh(&k.pn, i, 0),
			      "slot %u: the new key does not start at 1", i);
	/* the management slot went on under the new key meanwhile: the switch must not take it back */
	CHECK(!rtw_rx_pn_fresh(&k.pn, RTW_RX_PN_SLOT_MGMT, 3) && rtw_rx_pn_fresh(&k.pn, RTW_RX_PN_SLOT_MGMT, 4),
	      "the switch reset the management slot");
	/* the same command once more (the key written again): nothing */
	CHECK(!rtw_rx_key_switch_due(&k, gen), "a finished replacement is due again");

	/* two replacements, the first command late: only the second one's command switches, to the second key */
	rtw_rx_pn_commit(&k.pn, 0, 9000);
	rtw_rx_key_set(&k, 1, 0, 100);
	gen = rtw_rx_key_cmd_gen(&k);
	rtw_rx_key_set(&k, 1, 1, 0);
	gen2 = rtw_rx_key_cmd_gen(&k);
	CHECK(gen2 != gen && gen2 != 0, "two replacements share a generation");
	rtw_rx_key_switch_start(&k, gen);
	CHECK(!rtw_rx_key_blocked(&k) && !rtw_rx_key_switch_due(&k, gen), "the overtaken command switches the key");
	CHECK(!rtw_rx_pn_fresh(&k.pn, 0, 9000), "the overtaken command reset the state");
	rtw_rx_key_switch_start(&k, gen2);
	CHECK(rtw_rx_key_blocked(&k) && rtw_rx_key_switch_due(&k, gen2), "the last command does not switch");
	rtw_rx_key_switch_finish(&k, 0);
	CHECK(rtw_rx_pn_fresh(&k.pn, 0, 0), "the state after the switch is not the last key's (TKIP, no sequence counter)");

	/* the generation never becomes 0 (0 means no replacement) */
	for (i = 0; i < 600; i++) {
		rtw_rx_key_set(&k, 1, 0, 0);
		gen = rtw_rx_key_cmd_gen(&k);
		CHECK(gen != 0, "generation 0 after %u replacements", i);
		rtw_rx_key_switch_start(&k, gen);
		rtw_rx_key_switch_finish(&k, 0);
	}

	/* a cipher without packet numbers, or the key taken away: no state, nothing waits */
	rtw_rx_key_set(&k, 1, 0, 0);
	rtw_rx_key_set(&k, 0, 0, 0);
	CHECK(rtw_rx_key_cmd_gen(&k) == 0, "a replacement waits for a key without packet numbers");
	/* and the next key is a first key again */
	rtw_rx_key_set(&k, 1, 0, 7);
	CHECK(rtw_rx_key_cmd_gen(&k) == 0 && !rtw_rx_pn_fresh(&k.pn, 0, 7) && rtw_rx_pn_fresh(&k.pn, 0, 8),
	      "the key after a key without packet numbers is not treated as a first key");
}

/*
 * A station's group key that user space deletes and then gives again for
 * the same key ID, within one association. The deletion takes the key out
 * of the table at once and out of the hardware later, with the CAM removal
 * command; the key given again reaches the table at once and the hardware
 * after that command, with its own set-key command. In between the MAC
 * still decrypts with the deleted key, and the frames it decrypted are
 * checked against the replay state of the key ID.
 *
 * Kept by the deletion, the state is the deleted key's, and the key given
 * again is a replacement: its state waits for its set-key command, behind
 * the removal, and then has the guard time of a replacement. Reset by the
 * deletion, the key given again would be a first key whose state is in
 * place at once: a frame the MAC still decrypts with the deleted key and
 * that key had already delivered (a replay) would pass, and one genuine
 * late frame of the deleted key would move the new key's window past the
 * new key's own numbers. The second half shows that window on the state
 * functions themselves.
 */
static void test_group_delete_readd(void)
{
	struct rtw_rx_key k;
	u8 gen;

	/* the deleted key: first key at 0, frames up to 1000 delivered */
	memset(&k, 0, sizeof(k));
	rtw_rx_key_set(&k, 1, 0, 0);
	rtw_rx_pn_commit(&k.pn, 0, 1000);

	/* deleted: the state stays (rtw_rx_shared_key_remove()); given again with a counter of 10 */
	rtw_rx_key_set(&k, 1, 0, 10);
	gen = rtw_rx_key_cmd_gen(&k);
	CHECK(gen != 0, "a group key given again after its deletion is not a replacement");
	/* frames the MAC still decrypts with the deleted key: checked against that key's numbers */
	CHECK(!rtw_rx_pn_fresh(&k.pn, 0, 500) && !rtw_rx_pn_fresh(&k.pn, 0, 1000),
	      "a replayed frame of the deleted key passes before the key given again reaches the hardware");
	CHECK(rtw_rx_pn_fresh(&k.pn, 0, 1001), "a genuine late frame of the deleted key is a replay");
	rtw_rx_pn_commit(&k.pn, 0, 5000);
	/* the removal command (no generation), then the set-key command of the key given again */
	rtw_rx_key_switch_start(&k, 0);
	CHECK(!rtw_rx_key_blocked(&k), "the removal command blocks the key ID");
	rtw_rx_key_switch_start(&k, gen);
	CHECK(rtw_rx_key_blocked(&k), "not blocked while the key given again is written to the hardware");
	rtw_rx_key_switch_finish(&k, 100);
	CHECK(rtw_rx_pn_fresh(&k.pn, 0, 11) && !rtw_rx_pn_fresh(&k.pn, 0, 10),
	      "a late frame of the deleted key moved the window of the key given again");
	CHECK(rtw_rx_key_guarded(&k), "the key given again has no guard time");
	CHECK(rtw_rx_key_leftover(&k, 1, 10 + RTW_RX_KEY_GUARD_PNS + 5, 50),
	      "a frame the MAC decrypted far beyond the new key's numbers is taken for its own");

	/* the window of a reset: the key given again as a first key, while the MAC decrypts with the old one */
	memset(&k, 0, sizeof(k));
	rtw_rx_key_set(&k, 1, 0, 0);
	rtw_rx_pn_commit(&k.pn, 0, 1000);
	rtw_rx_key_set(&k, 0, 0, 0);
	rtw_rx_key_set(&k, 1, 0, 10);
	CHECK(rtw_rx_key_cmd_gen(&k) == 0 && rtw_rx_pn_fresh(&k.pn, 0, 500) && !rtw_rx_key_guarded(&k),
	      "model: a reset state does not let a replay of the deleted key through");
}

/*
 * Frames that wait for their key: which may be parked, and which of the
 * parked ones may go on when the key is there.
 */
static void test_park(void)
{
	int station, group, checked, decrypted, wpa_psk, key_ready;
	int a, b;

	CHECK(rtw_rx_park_wanted(1, 0, 1, 0, 1, 0),
	      "a unicast frame left encrypted, on a WPA-PSK station link whose key is not handed over yet, is not parked");
	/* everything else goes on at once */
	for (station = 0; station < 2; station++)
	for (group = 0; group < 2; group++)
	for (checked = 0; checked < 2; checked++)
	for (decrypted = 0; decrypted < 2; decrypted++)
	for (wpa_psk = 0; wpa_psk < 2; wpa_psk++)
	for (key_ready = 0; key_ready < 2; key_ready++) {
		int want = rtw_rx_park_wanted(station, group, checked, decrypted, wpa_psk, key_ready);

		/* decrypted by the MAC: nothing verifies it at its release, so it must not wait */
		if (decrypted)
			CHECK(!want, "a frame the MAC decrypted is parked");
		/* a cipher the software paths do not verify would be released as it is */
		if (!checked)
			CHECK(!want, "a frame of a cipher without a verified software path is parked");
		if (!station || group || !wpa_psk || key_ready)
			CHECK(!want, "parked outside the wait for the pairwise key (station %d group %d psk %d ready %d)",
			      station, group, wpa_psk, key_ready);
	}

	/* released only into the station it was validated against, while that one is the one in the table */
	CHECK(rtw_rx_park_release_ok(&a, &a), "the station still in the table is refused");
	CHECK(!rtw_rx_park_release_ok(&a, NULL), "released although its transmitter has no station any more");
	CHECK(!rtw_rx_park_release_ok(&a, &b), "released into another station entry");
	CHECK(!rtw_rx_park_release_ok(NULL, NULL), "released without a station");
	CHECK(!rtw_rx_park_release_ok(NULL, &a), "a frame validated without a station is released into one");
}

/*
 * The key ID a unicast frame of CCMP or TKIP may name (rtw_rx_keyid_refused()):
 * 0, the only ID a pairwise key is installed under. decryptor() calls a frame
 * "pairwise" when it is unicast and of CCMP or TKIP; a WEP frame, a frame
 * without a cipher and a group-addressed frame are not, whatever ID they name.
 */
static void test_keyid(void)
{
	unsigned int pairwise, id;
	int ok = 1;

	CHECK(!rtw_rx_keyid_refused(1, 0), "a unicast CCMP or TKIP frame under key ID 0 is refused");
	CHECK(rtw_rx_keyid_refused(1, 1), "a unicast CCMP or TKIP frame under key ID 1 is taken");
	CHECK(rtw_rx_keyid_refused(1, 2), "a unicast CCMP or TKIP frame under key ID 2 is taken");
	CHECK(rtw_rx_keyid_refused(1, 3), "a unicast CCMP or TKIP frame under key ID 3 is taken");
	/* WEP (default keys 0-3), no cipher, or group-addressed (its group key's ID) */
	CHECK(!rtw_rx_keyid_refused(0, 1) && !rtw_rx_keyid_refused(0, 2) && !rtw_rx_keyid_refused(0, 3),
	      "a WEP, unprotected or group-addressed frame is refused for the key ID it names");
	/*
	 * Protected management frames (validate_mgmt_protect()): one sent to this
	 * station alone is decrypted with its transmitter's pairwise key and is
	 * judged as pairwise; a group-addressed one is not, with the key number
	 * its integrity element carries (an IGTK's, 4 or 5) or, in a mesh, the
	 * ID of the key its encryption names. These cases model the rule: at the
	 * call the key ID is two bits of the CCMP header, and a frame verified by
	 * its integrity element never reaches it. The site itself is held by
	 * tools/source-rules-test (rx.rules, regressions 2310 and 2311).
	 */
	CHECK(!rtw_rx_keyid_refused(1, 0),
	      "an individually addressed protected management frame under key ID 0 is refused");
	CHECK(rtw_rx_keyid_refused(1, 1) && rtw_rx_keyid_refused(1, 2) && rtw_rx_keyid_refused(1, 3),
	      "an individually addressed protected management frame under key ID 1, 2 or 3 is taken");
	CHECK(!rtw_rx_keyid_refused(0, 4) && !rtw_rx_keyid_refused(0, 5),
	      "a group-addressed protected management frame under its IGTK's key number 4 or 5 is refused");
	CHECK(!rtw_rx_keyid_refused(0, 1) && !rtw_rx_keyid_refused(0, 2),
	      "a group-addressed protected management frame under its group key's ID is refused");

	for (pairwise = 0; pairwise < 2; pairwise++)
		for (id = 0; id < 256; id++) {
			int want = pairwise && id != 0;

			if (rtw_rx_keyid_refused(pairwise, id) != want)
				ok = 0;
		}
	CHECK(ok, "a frame is refused other than when unicast, of CCMP or TKIP, naming a key ID other than 0");
}

void test_pn(unsigned long iters, u64 seed)
{
	struct t_rng r = { seed ? seed : 0x5bd1e995a2c7f00dULL };

	test_parse(&r);
	test_put(&r);
	test_highest();
	test_slots();
	test_strict();
	test_tkip();
	test_frag();
	test_handover();
	test_guard();
	test_rekey();
	test_group_delete_readd();
	test_park();
	test_keyid();
	test_model(iters * 4 + 20000, &r);
}
