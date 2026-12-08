// SPDX-License-Identifier: GPL-2.0
/*
 * The bytes the Michael MIC of a TKIP frame covers (include/rtw_rx_body.h,
 * rtw_rx_tkip_mic_body()), run on frames of exactly their length: the MIC
 * check reads the body and the 8 bytes of MIC behind it, and nothing of a
 * frame too short to hold them.
 */
#include "t.h"
#include "rtw_rx_body.h"

/* what recvframe_chkmic() reads of an exact-size frame; 0 when it reads nothing */
static int mic_read(u32 len, u32 hdrlen, u32 iv_len, u32 icv_len, u32 *data_len)
{
	u8 *f = malloc(len ? len : 1);	/* exactly the frame: ASan flags a read past it */
	int ok;

	if (!f)
		abort();
	memset(f, 0x6d, len);
	ok = rtw_rx_tkip_mic_body(len, hdrlen, iv_len, icv_len, data_len);
	if (ok) {
		/* the MIC is computed over the body and compared with the 8 bytes behind it */
		t_touch(f + hdrlen + iv_len, *data_len);
		t_touch(f + hdrlen + iv_len + *data_len, RTW_BODY_TKIP_MIC_LEN);
	}
	free(f);
	return ok;
}

static void test_mic_fixed(void)
{
	/* the header lengths a TKIP data frame can have: 3 or 4 addresses, QoS, HT Control */
	static const u32 hdr[] = { 24, 26, 30, 32, 36 };
	unsigned int i;
	u32 len, data_len, need;

	for (i = 0; i < ARRAY_SIZE(hdr); i++) {
		need = hdr[i] + 8 + 4 + RTW_BODY_TKIP_MIC_LEN;	/* IV and extended IV, ICV, MIC */
		for (len = 0; len <= need + 40; len++) {
			int ok;

			data_len = 0xdeadbeef;
			ok = mic_read(len, hdr[i], 8, 4, &data_len);
			CHECK(ok == (len >= need), "header %u, frame of %u bytes: MIC body %s", hdr[i], len,
			      ok ? "taken" : "refused");
			if (ok)
				CHECK(data_len == len - need, "header %u, frame of %u bytes: %u bytes under the MIC",
				      hdr[i], len, data_len);
			else
				CHECK(data_len == 0xdeadbeef, "a refused frame set the MIC length");
		}
	}

	/* nothing but the MIC: an empty MSDU is covered by its MIC too */
	CHECK(mic_read(24 + 8 + 4 + 8, 24, 8, 4, &data_len) && data_len == 0, "an empty MSDU refused");
	/* a frame whose header alone is longer than it is */
	CHECK(!mic_read(20, 24, 8, 4, &data_len), "a frame shorter than its header taken");
	CHECK(!mic_read(0, 24, 8, 4, &data_len), "an empty frame taken");
}

static void test_mic_random(unsigned long iters, struct t_rng *r)
{
	unsigned long it;
	u32 len, hdrlen, iv, icv, data_len;

	for (it = 0; it < iters; it++) {
		len = t_below(r, 200);
		hdrlen = t_below(r, 40);
		iv = t_below(r, 20);
		icv = t_below(r, 20);
		CHECK(mic_read(len, hdrlen, iv, icv, &data_len) == (len >= hdrlen + iv + icv + 8),
		      "frame of %u bytes with %u + %u + %u around the body", len, hdrlen, iv, icv);
	}
}

/*
 * The verdict once the MIC is computed (rtw_rx_tkip_mic_verdict()): a frame
 * whose association is over is dropped and never reported, whatever its MIC
 * says; so is a frame whose key is not in place; a wrong MIC is reported
 * only for a frame the MAC decrypted under the key in use, and never while
 * a replacement pairwise key waits for its set-key command: a rekey drop.
 */
static void test_mic_verdict(void)
{
	/* sessions: odd while the entry is a station's, even while it is free */
	static const u32 sess[] = { 0, 1, 2, 3, 5, 0x7fffffff, 0x80000000u, 0xfffffffdu, 0xfffffffeu, 0xffffffffu };
	unsigned int a, b, ok, key, rep, dec, cur;

	for (a = 0; a < sizeof(sess) / sizeof(sess[0]); a++)
		for (b = 0; b < sizeof(sess) / sizeof(sess[0]); b++)
			for (ok = 0; ok < 2; ok++)
				for (key = 0; key < 2; key++)
					for (rep = 0; rep < 2; rep++)
						for (dec = 0; dec < 2; dec++)
							for (cur = 0; cur < 2; cur++) {
								u32 now = sess[a], then = sess[b];
								enum rtw_rx_mic_verdict v = rtw_rx_tkip_mic_verdict(ok, now, then, key, rep, dec, cur);
								enum rtw_rx_mic_verdict want;

								if (now != then || !(then & 1))
									want = RTW_RX_MIC_GONE;
								else if (!key)
									want = RTW_RX_MIC_BAD;
								else if (ok)
									want = RTW_RX_MIC_TAKE;
								else if (rep)
									want = RTW_RX_MIC_REKEY;
								else
									want = dec && cur ? RTW_RX_MIC_REPORT : RTW_RX_MIC_BAD;
								CHECK(v == want, "session %#x then %#x, MIC %s, key in place %u, replacement waits %u, decrypted %u, key in use %u: verdict %d, not %d",
								      now, then, ok ? "right" : "wrong", key, rep, dec, cur, v, want);
							}

	/* the cases the RX path meets */
	CHECK(rtw_rx_tkip_mic_verdict(1, 3, 3, 1, 0, 1, 1) == RTW_RX_MIC_TAKE, "a right MIC in its association refused");
	CHECK(rtw_rx_tkip_mic_verdict(0, 3, 3, 1, 0, 1, 1) == RTW_RX_MIC_REPORT, "a wrong MIC in its association not reported");
	CHECK(rtw_rx_tkip_mic_verdict(0, 4, 3, 1, 0, 1, 1) == RTW_RX_MIC_GONE, "a MIC failure reported for a station that left");
	CHECK(rtw_rx_tkip_mic_verdict(0, 5, 3, 1, 0, 1, 1) == RTW_RX_MIC_GONE,
	      "a MIC failure reported for an entry handed out again, or a station that associated again");
	CHECK(rtw_rx_tkip_mic_verdict(1, 5, 3, 1, 0, 1, 1) == RTW_RX_MIC_GONE, "a frame of an association that is over taken");
	CHECK(rtw_rx_tkip_mic_verdict(1, 0, 0, 1, 0, 1, 1) == RTW_RX_MIC_GONE, "a frame bound to a free entry taken");
	CHECK(rtw_rx_tkip_mic_verdict(0, 3, 3, 1, 0, 0, 1) == RTW_RX_MIC_BAD, "a MIC failure reported for a frame the MAC left encrypted");
	CHECK(rtw_rx_tkip_mic_verdict(0, 3, 3, 1, 0, 1, 0) == RTW_RX_MIC_BAD, "a MIC failure reported under a group key index not in use");
	/* joined again in place, before the handshake's key: the MAC decrypted a frame with the key of before */
	CHECK(rtw_rx_tkip_mic_verdict(0, 5, 5, 0, 0, 1, 1) == RTW_RX_MIC_BAD,
	      "a MIC failure reported for a frame checked with a pairwise key that is not in place");
	CHECK(rtw_rx_tkip_mic_verdict(1, 5, 5, 0, 0, 1, 1) == RTW_RX_MIC_BAD,
	      "a frame taken by a MIC computed with a pairwise key that is not in place");
	/*
	 * A 4-way rekey: the new key is handed over, its set-key command has
	 * not run, and the MAC decrypted a frame the peer sent under the key
	 * before, whose MIC fails against the new MIC key.
	 */
	CHECK(rtw_rx_tkip_mic_verdict(0, 3, 3, 1, 1, 1, 1) == RTW_RX_MIC_REKEY,
	      "a MIC failure reported while a replacement key waits for its set-key command");
	CHECK(rtw_rx_tkip_mic_verdict(1, 3, 3, 1, 1, 1, 1) == RTW_RX_MIC_TAKE,
	      "a frame of the new key refused while its set-key command waits");
	/* the replacement switched (set-key command done): a wrong MIC is a failure again */
	CHECK(rtw_rx_tkip_mic_verdict(0, 3, 3, 1, 0, 1, 1) == RTW_RX_MIC_REPORT,
	      "a MIC failure not reported once the replacement is in the hardware");
	/*
	 * The AP re-adds a station in place (rtw_ap.c update_sta_info_apmode():
	 * the session restarts, 3 -> 5, and the key before stays in place) and
	 * hostapd hands the new PTK over: a replacement that waits.
	 */
	CHECK(rtw_rx_tkip_mic_verdict(0, 5, 5, 1, 1, 1, 1) == RTW_RX_MIC_REKEY,
	      "a MIC failure reported after an in-place re-add while the new PTK waits for its set-key command");
	CHECK(rtw_rx_tkip_mic_verdict(0, 5, 3, 1, 1, 1, 1) == RTW_RX_MIC_GONE,
	      "a frame bound before an in-place re-add not dropped as of the association that ended");
}

/*
 * A station associates again in place, and the join zeroes its pairwise key
 * while frames go on (rtw_sta_pairwise_key_forget(), core/rtw_sta_mgt.c).
 * The join is a list of steps on the entry: its session, the TKIP MIC key
 * (8 bytes) and whether a key is in place. recvframe_chkmic() records the
 * session at the bind, reads whether the key is in place, then the MIC key,
 * then the session again (in that order: the barriers on both sides make
 * every interleaving of the steps one of these). Every interleaving is run,
 * for each order the zeroing can write the 9 bytes in, for the join as the
 * driver runs it (rtw_joinbss_update_stainfo(): the session restarts at its
 * top, rtw_sta_session_restart(), and the forget comes later) and for the
 * fast transition (the forget alone).
 *
 * A frame whose MIC was computed with a key of zeroes must never be taken.
 * A frame the AP sent under the key before (the MAC can still decrypt it
 * with the key it holds) is taken, and a MIC failure is reported, only with
 * the whole key before and in a session the key before still serves: the
 * association before, and the one the join's restart begins, up to the
 * forget's end. In that stretch the MAC and the MIC key both hold the key
 * before, and the frame's packet number is checked against its replay state
 * (the forget zeroes that too), so taking it there takes the AP's own frame
 * once and reporting a failure there reports one under the key the frame
 * was checked with.
 */
enum { J_END, J_BEGIN, J_RESTART, J_ZERO };	/* J_ZERO + i: byte i (8: the key in place) */

struct rejoin {
	u32 session;
	u8 mic[8];
	u8 keyed;
};

static void rejoin_step(struct rejoin *e, int step)
{
	if (step == J_END)
		e->session = rtw_sta_session_end(e->session);
	else if (step == J_BEGIN)
		e->session = rtw_sta_session_begin(e->session);
	else if (step == J_RESTART)
		e->session = rtw_sta_session_begin(e->session);	/* a live session moves on in one step */
	else if (step - J_ZERO < 8)
		e->mic[step - J_ZERO] = 0;
	else
		e->keyed = 0;
}

/* the state after the first n steps of the join */
static struct rejoin rejoin_at(const int *steps, int n)
{
	struct rejoin e = { 3, { 0xa1, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7, 0xa8 }, 1 };
	int i;

	for (i = 0; i < n; i++)
		rejoin_step(&e, steps[i]);
	return e;
}

/* whether then is a session of the entry before the forget of the join ends one: the key before still serves it */
static int rejoin_key_before(const int *steps, int n, u32 then)
{
	int i;

	for (i = 0; i <= n; i++) {
		if (rejoin_at(steps, i).session == then)
			return 1;
		if (i < n && steps[i] == J_END)
			return 0;
	}
	return 0;
}

/* how many interleavings of the join break the rules; 0 when none does */
static unsigned long rejoin_bad(const int *steps, int n, int report, int ask_keyed)
{
	static const u8 sent[8] = { 0xa1, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7, 0xa8 };
	static const u8 zero[8];
	unsigned long bad = 0;
	int b, k, m, s, forged;

	for (b = 0; b <= n; b++)
		for (k = b; k <= n; k++)
			for (m = k; m <= n; m++)
				for (s = m; s <= n; s++)
					for (forged = 0; forged < 2; forged++) {
						u32 then = rejoin_at(steps, b).session;
						int keyed = ask_keyed ? rejoin_at(steps, k).keyed : 1;
						struct rejoin key = rejoin_at(steps, m);
						u32 now = rejoin_at(steps, s).session;
						int ok = !memcmp(key.mic, forged ? zero : sent, 8);
						enum rtw_rx_mic_verdict v = rtw_rx_tkip_mic_verdict(ok, now, then, keyed, 0, 1, 1);
						/* a failure is real only against the whole key of the association the frame is in */
						int before = rejoin_key_before(steps, n, then);
							int wrong = (v == RTW_RX_MIC_REPORT && (memcmp(key.mic, sent, 8) || !before))
							    || (v == RTW_RX_MIC_TAKE && (forged || !before));

						if (report)
							CHECK(!wrong, "bind, key in place, MIC key, session read after join steps %d, %d, %d, %d of %d, %s frame: verdict %d",
							      b, k, m, s, n, forged ? "forged" : "sent", v);
						bad += wrong;
					}
	return bad;
}

/*
 * The steps of a join into steps[] (12 at most); returns how many. restart:
 * the session restarts first, as rtw_joinbss_update_stainfo() does (the
 * fast transition does not). Then the forget: the session ends, the 9 bytes
 * are zeroed (the key in place at position p of the MIC key's bytes, those
 * in reverse order if rev), the session begins.
 */
static int rejoin_steps(int *steps, int restart, int p, int rev)
{
	int n = 0, i;

	if (restart)
		steps[n++] = J_RESTART;
	steps[n++] = J_END;
	for (i = 0; i < 8; i++) {
		if (i == p)
			steps[n++] = J_ZERO + 8;
		steps[n++] = J_ZERO + (rev ? 7 - i : i);
	}
	if (p == 8)
		steps[n++] = J_ZERO + 8;
	steps[n++] = J_BEGIN;
	return n;
}

static void test_mic_rejoin(void)
{
	int steps[12], n = 0, i, p, rev, restart;

	for (restart = 0; restart < 2; restart++)
		for (p = 0; p < 9; p++)
			for (rev = 0; rev < 2; rev++) {
				n = rejoin_steps(steps, restart, p, rev);
				rejoin_bad(steps, n, 1, 1);
			}

	/*
	 * The model can fail. The join as it was, the session moved on before
	 * the zeroing and nothing ended while it ran, breaks the rules; so does
	 * the join of above for a MIC check that does not ask whether the key
	 * is in place (a frame bound after the join, checked with zeroes).
	 */
	CHECK(rejoin_bad(steps, n, 0, 0) > 0, "a MIC check that ignores the key in place passes the rejoin model");
	n = 0;
	steps[n++] = J_RESTART;
	for (i = 0; i < 8; i++)
		steps[n++] = J_ZERO + i;
	steps[n++] = J_ZERO + 8;
	CHECK(rejoin_bad(steps, n, 0, 1) > 0, "a join that zeroes the key in a live session passes the rejoin model");
}

/*
 * rtw_rx_pairwise_verdict(): a unicast frame goes on from decryption only
 * with its station's pairwise key in place, and one software decrypted only
 * in the session it was bound in.
 */
static void test_pairwise_verdict(void)
{
	static const u32 sess[] = { 0, 1, 2, 3, 5, 0x7fffffff, 0x80000000u, 0xfffffffeu, 0xffffffffu };
	unsigned int a, b, key, sw;

	for (a = 0; a < sizeof(sess) / sizeof(sess[0]); a++)
		for (b = 0; b < sizeof(sess) / sizeof(sess[0]); b++)
			for (key = 0; key < 2; key++)
				for (sw = 0; sw < 2; sw++) {
					u32 now = sess[a], then = sess[b];
					enum rtw_rx_pairwise_verdict v = rtw_rx_pairwise_verdict(key, sw, now, then);
					enum rtw_rx_pairwise_verdict want;

					if (!key)
						want = RTW_RX_PAIRWISE_NO_KEY;
					else if (sw && (now != then || !(then & 1)))
						want = RTW_RX_PAIRWISE_GONE;
					else
						want = RTW_RX_PAIRWISE_TAKE;
					CHECK(v == want, "session %#x then %#x, key in place %u, software decrypted %u: verdict %d, not %d",
					      now, then, key, sw, v, want);
				}

	/* the cases the RX path meets */
	CHECK(rtw_rx_pairwise_verdict(1, 1, 3, 3) == RTW_RX_PAIRWISE_TAKE, "a frame decrypted in its association refused");
	CHECK(rtw_rx_pairwise_verdict(1, 0, 5, 3) == RTW_RX_PAIRWISE_TAKE, "a frame the MAC decrypted refused for a session it does not read");
	/* a fresh join before the handshake's key, or a join in place after the zeroing: the key is zeroes */
	CHECK(rtw_rx_pairwise_verdict(0, 0, 3, 3) == RTW_RX_PAIRWISE_NO_KEY,
	      "a frame taken while its station's pairwise key is not in place");
	CHECK(rtw_rx_pairwise_verdict(1, 1, 4, 3) == RTW_RX_PAIRWISE_GONE,
	      "a frame software decrypted while its station's key was zeroed taken");
	CHECK(rtw_rx_pairwise_verdict(1, 1, 4, 4) == RTW_RX_PAIRWISE_GONE, "a frame bound while the session was over taken");
}

/*
 * The join of test_mic_rejoin() against software decryption of a unicast
 * frame (decryptor(), validate_mgmt_protect()): the session recorded at the
 * bind, whether the key is in place, the key's bytes (the 8 of the model
 * stand for the 16 of sw_key), the session again. A frame decrypts when the
 * bytes read are the key it was encrypted under. A frame encrypted under a
 * key of zeroes must never be taken, and one the AP sent under the key
 * before only in the association it was sent in.
 */
static unsigned long rejoin_dec_bad(const int *steps, int n, int report, int ask_keyed, int ask_session)
{
	static const u8 sent[8] = { 0xa1, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7, 0xa8 };
	static const u8 zero[8];
	unsigned long bad = 0;
	int b, k, m, s, forged;

	for (b = 0; b <= n; b++)
		for (k = b; k <= n; k++)
			for (m = k; m <= n; m++)
				for (s = m; s <= n; s++)
					for (forged = 0; forged < 2; forged++) {
						u32 then = rejoin_at(steps, b).session;
						int keyed = ask_keyed ? rejoin_at(steps, k).keyed : 1;
						struct rejoin key = rejoin_at(steps, m);
						u32 now = rejoin_at(steps, s).session;
						int ok = !memcmp(key.mic, forged ? zero : sent, 8);
						enum rtw_rx_pairwise_verdict v = rtw_rx_pairwise_verdict(keyed, ask_session ? keyed : 0, now, then);
						int wrong = v == RTW_RX_PAIRWISE_TAKE && ok && (forged || !rejoin_key_before(steps, n, then));

						if (report)
							CHECK(!wrong, "bind, key in place, key, session read after join steps %d, %d, %d, %d of %d, %s frame: taken",
							      b, k, m, s, n, forged ? "forged" : "sent");
						bad += wrong;
					}
	return bad;
}

static void test_dec_rejoin(void)
{
	int steps[12], n = 0, p, rev, restart;

	for (restart = 0; restart < 2; restart++)
		for (p = 0; p < 9; p++)
			for (rev = 0; rev < 2; rev++) {
				n = rejoin_steps(steps, restart, p, rev);
				rejoin_dec_bad(steps, n, 1, 1, 1);
			}

	/* the model can fail: a decryption that does not ask whether the key is in place, or not the session after it */
	CHECK(rejoin_dec_bad(steps, n, 0, 0, 1) > 0, "a decryption that ignores the key in place passes the rejoin model");
	CHECK(rejoin_dec_bad(steps, n, 0, 1, 0) > 0, "a decryption that ignores the session after it passes the rejoin model");
}

void test_mic(unsigned long iters, u64 seed)
{
	struct t_rng r = { seed ? seed ^ 0x3c1c : 0xd1b54a32d192ed03ULL };

	test_mic_fixed();
	test_mic_verdict();
	test_mic_rejoin();
	test_pairwise_verdict();
	test_dec_rejoin();
	test_mic_random(iters, &r);
}
