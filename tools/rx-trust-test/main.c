// SPDX-License-Identifier: GPL-2.0
/*
 * Tests of include/rtw_rx_trust.h: which received frames may change what the
 * RX path keeps about a peer. See the Makefile.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint64_t u64;

#include "rtw_rx_trust.h"

static unsigned long t_checks, t_failures;

#define CHECK(cond) \
	do { \
		t_checks++; \
		if (!(cond)) { \
			if (t_failures++ < 20) \
				fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
		} \
	} while (0)

/* sequence control: 12 bits of number, 4 bits of fragment */
#define SC(seq, frag)	((u16)((((seq) & 0xfff) << 4) | ((frag) & 0xf)))

/* every input of the trust rule, against its statement in words */
static void test_trust_every_input(void)
{
	int p, k, s;

	for (p = 0; p < 2; p++) {
		for (k = 0; k < 2; k++) {
			for (s = 0; s < 2; s++) {
				enum rtw_rx_trust t = rtw_rx_trust(p, k, s);

				/* not protected where a key should have protected it */
				CHECK((t == RTW_RX_UNVOUCHED) == (!p && k));
				/* protected, and its packet number is behind */
				CHECK((t == RTW_RX_STALE) == (p && s));
				/* everything else: protected and new, or a link without a key */
				CHECK((t == RTW_RX_TRUSTED) == ((p && !s) || (!p && !k)));
			}
		}
	}
	/* three verdicts that the driver stores and compares */
	CHECK(RTW_RX_TRUSTED == 0);
	CHECK(RTW_RX_UNVOUCHED != RTW_RX_STALE);
}

/*
 * The duplicate rule as IEEE 802.11 has it, with who is remembered where,
 * written apart from the header: two memories, one for what the peer sent
 * and one for what anyone could have.
 */
static int model(unsigned *peer, unsigned *anyone, unsigned *has_peer, unsigned *has_anyone,
		 int trust, int retry, unsigned sc)
{
	if (trust == RTW_RX_UNVOUCHED) {
		if (retry && *has_anyone && *anyone == sc)
			return 1;
		*anyone = sc;
		*has_anyone = 1;
		return 0;
	}
	if (retry && *has_peer && *peer == sc)
		return 1;
	if (trust == RTW_RX_TRUSTED) {
		*peer = sc;
		*has_peer = 1;
	}
	return 0;
}

/* every sequence control value, every trust, with and without Retry, against memories that are near it or far, holding a value or none */
static void test_dup_every_state(void)
{
	static const int trusts[] = { RTW_RX_TRUSTED, RTW_RX_UNVOUCHED, RTW_RX_STALE };
	unsigned sc, i, r, j, k, e;

	for (sc = 0; sc <= 0xffff; sc++) {
		const unsigned lasts[] = {
			sc, (sc + 1) & 0xffff, sc ^ 0x10, sc ^ 1, 0xffff, 0x0010,
		};
		const unsigned n = sizeof(lasts) / sizeof(lasts[0]);

		for (i = 0; i < sizeof(trusts) / sizeof(trusts[0]); i++) {
			for (r = 0; r < 2; r++) {
				for (j = 0; j < n; j++) {
					for (k = 0; k < n; k++) {
						for (e = 0; e < 4; e++) {
							unsigned mp = lasts[j], ma = lasts[k];
							unsigned hp = e & 1, ha = e >> 1;
							struct rtw_rx_dup m = {
								(u16)lasts[j], (u16)lasts[k], (u8)hp, (u8)ha,
							};
							int want = model(&mp, &ma, &hp, &ha, trusts[i], (int)r, sc);
							int d = rtw_rx_dup(&m, (enum rtw_rx_trust)trusts[i], (int)r, (u16)sc);

							CHECK(!!d == want);
							CHECK(m.peer == mp);
							CHECK(m.anyone == ma);
							CHECK(m.has_peer == hp);
							CHECK(m.has_anyone == ha);
						}
					}
				}
			}
		}
	}
}

/* nothing received yet: no first frame is a duplicate, in either memory */
static void test_init(void)
{
	struct rtw_rx_dup m = { 0xffff, 0xffff, 1, 1 };

	rtw_rx_dup_init(&m);
	CHECK(!m.has_peer);
	CHECK(!m.has_anyone);
	CHECK(!rtw_rx_dup(&m, RTW_RX_TRUSTED, 1, SC(0, 0)));
	rtw_rx_dup_init(&m);
	CHECK(!rtw_rx_dup(&m, RTW_RX_UNVOUCHED, 1, SC(0, 0)));
}

/*
 * Number 4095 with fragment 15 is a sequence control like any other: as the
 * first frame a memory sees, with the Retry bit (its first try went
 * unacknowledged), it is no duplicate, whatever its trust; and once received
 * it is one like any other.
 */
static void test_first_frame_4095_15(void)
{
	static const int trusts[] = { RTW_RX_TRUSTED, RTW_RX_UNVOUCHED, RTW_RX_STALE };
	struct rtw_rx_dup m;
	unsigned i;

	for (i = 0; i < sizeof(trusts) / sizeof(trusts[0]); i++) {
		rtw_rx_dup_init(&m);
		CHECK(!rtw_rx_dup(&m, (enum rtw_rx_trust)trusts[i], 1, SC(4095, 15)));
	}
	rtw_rx_dup_init(&m);
	CHECK(!rtw_rx_dup(&m, RTW_RX_TRUSTED, 1, SC(4095, 15)));
	CHECK(rtw_rx_dup(&m, RTW_RX_TRUSTED, 1, SC(4095, 15)));
	CHECK(!rtw_rx_dup(&m, RTW_RX_UNVOUCHED, 1, SC(4095, 15)));
	CHECK(rtw_rx_dup(&m, RTW_RX_UNVOUCHED, 1, SC(4095, 15)));
}

/*
 * What the rule is for. The peer has sent frame n; someone else, who has no
 * key, writes the peer's address and the next number into a frame of their
 * own. The peer's frame n + 1 must arrive, as a first transmission and as a
 * retransmission (the Retry bit is set by the peer whenever its first try
 * was not acknowledged, which on a weak link is often).
 */
static void test_forged_number(int forged_retry, int real_retry)
{
	struct rtw_rx_dup m;
	unsigned n = 100;

	rtw_rx_dup_init(&m);
	CHECK(!rtw_rx_dup(&m, RTW_RX_TRUSTED, 0, SC(n, 0)));
	/* the forgery: not protected, on a link with a key */
	CHECK(!rtw_rx_dup(&m, rtw_rx_trust(0, 1, 0), forged_retry, SC(n + 1, 0)));
	CHECK(m.peer == SC(n, 0));
	/* the peer's frame with that number */
	CHECK(!rtw_rx_dup(&m, rtw_rx_trust(1, 1, 0), real_retry, SC(n + 1, 0)));
	CHECK(m.peer == SC(n + 1, 0));
}

/*
 * The same with a frame of the peer that was recorded and is sent again:
 * it decrypts, and its sequence number is whatever the sender of the copy
 * wrote (the integrity check does not cover it). Its packet number is behind.
 */
static void test_replayed_number(int copy_retry, int real_retry)
{
	struct rtw_rx_dup m;
	unsigned n = 4000;

	rtw_rx_dup_init(&m);
	CHECK(!rtw_rx_dup(&m, RTW_RX_TRUSTED, 0, SC(n, 0)));
	CHECK(!rtw_rx_dup(&m, rtw_rx_trust(1, 1, 1), copy_retry, SC(n + 1, 0)));
	CHECK(m.peer == SC(n, 0));
	CHECK(!m.has_anyone);
	CHECK(!rtw_rx_dup(&m, rtw_rx_trust(1, 1, 0), real_retry, SC(n + 1, 0)));
	CHECK(m.peer == SC(n + 1, 0));
}

/*
 * The duplicates the rule must still catch. The peer did not hear the
 * acknowledgment of frame n and sends it again, with the Retry bit. By then
 * frame n may have been delivered, so the copy's packet number is behind: it
 * is a duplicate all the same, every time it comes, and the frame after it
 * is not.
 */
static void test_real_duplicates(int delivered)
{
	struct rtw_rx_dup m;
	unsigned n = 4095;
	enum rtw_rx_trust copy = rtw_rx_trust(1, 1, delivered);
	int i;

	rtw_rx_dup_init(&m);
	CHECK(!rtw_rx_dup(&m, RTW_RX_TRUSTED, 0, SC(n, 0)));
	for (i = 0; i < 3; i++) {
		CHECK(rtw_rx_dup(&m, copy, 1, SC(n, 0)));
		CHECK(m.peer == SC(n, 0));
	}
	CHECK(!rtw_rx_dup(&m, RTW_RX_TRUSTED, 0, SC(n + 1, 0)));
	CHECK(!rtw_rx_dup(&m, RTW_RX_TRUSTED, 1, SC(n + 2, 0)));
	CHECK(m.peer == SC(n + 2, 0));

	/* a link without a key: the rule is the standard's and nothing more */
	rtw_rx_dup_init(&m);
	CHECK(!rtw_rx_dup(&m, rtw_rx_trust(0, 0, 0), 0, SC(7, 0)));
	CHECK(rtw_rx_dup(&m, rtw_rx_trust(0, 0, 0), 1, SC(7, 0)));
	CHECK(!rtw_rx_dup(&m, rtw_rx_trust(0, 0, 0), 1, SC(8, 0)));
	CHECK(!m.has_anyone);
}

/* the first transmission of a frame is never a duplicate, whatever is remembered */
static void test_first_transmission(void)
{
	struct rtw_rx_dup m = { SC(5, 0), SC(5, 0), 1, 1 };

	/* the number comes round again after 4096 frames, or the peer started over */
	CHECK(!rtw_rx_dup(&m, RTW_RX_TRUSTED, 0, SC(5, 0)));
	CHECK(!rtw_rx_dup(&m, RTW_RX_UNVOUCHED, 0, SC(5, 0)));
	CHECK(m.peer == SC(5, 0));
	CHECK(m.anyone == SC(5, 0));
}

/* fragments of one MSDU share the number: each is its own frame, and each can be a duplicate */
static void test_fragments(void)
{
	struct rtw_rx_dup m;

	rtw_rx_dup_init(&m);
	CHECK(!rtw_rx_dup(&m, RTW_RX_TRUSTED, 0, SC(9, 0)));
	CHECK(!rtw_rx_dup(&m, RTW_RX_TRUSTED, 1, SC(9, 1)));
	CHECK(rtw_rx_dup(&m, RTW_RX_TRUSTED, 1, SC(9, 1)));
	CHECK(!rtw_rx_dup(&m, RTW_RX_TRUSTED, 0, SC(9, 2)));
	CHECK(m.peer == SC(9, 2));
}

/*
 * The key handshake runs unprotected, on a link that is about to have its
 * key or has it already (a message sent again because its answer was lost).
 * Its retransmissions are duplicates as before. What such frames are held
 * against is their own kind only: the peer's protected frames in between
 * neither hide them nor are hidden by them.
 */
static void test_handshake_retransmissions(void)
{
	struct rtw_rx_dup m;

	rtw_rx_dup_init(&m);
	/* message 1, and again: its acknowledgment was lost */
	CHECK(!rtw_rx_dup(&m, RTW_RX_UNVOUCHED, 0, SC(1, 0)));
	CHECK(rtw_rx_dup(&m, RTW_RX_UNVOUCHED, 1, SC(1, 0)));
	/* message 3 */
	CHECK(!rtw_rx_dup(&m, RTW_RX_UNVOUCHED, 0, SC(2, 0)));
	/* the key is in: protected frames, numbered on from there */
	CHECK(!rtw_rx_dup(&m, RTW_RX_TRUSTED, 0, SC(3, 0)));
	CHECK(!rtw_rx_dup(&m, RTW_RX_TRUSTED, 0, SC(4, 0)));
	/* message 3 again, late: still the duplicate of the unprotected frame before it */
	CHECK(rtw_rx_dup(&m, RTW_RX_UNVOUCHED, 1, SC(2, 0)));
	CHECK(m.anyone == SC(2, 0));
	CHECK(m.peer == SC(4, 0));
	/* an unprotected frame that repeats a protected one's number is not its duplicate, and the other way round */
	CHECK(!rtw_rx_dup(&m, RTW_RX_UNVOUCHED, 1, SC(4, 0)));
	CHECK(m.peer == SC(4, 0));
	CHECK(rtw_rx_dup(&m, RTW_RX_TRUSTED, 1, SC(4, 0)));
	CHECK(!rtw_rx_dup(&m, RTW_RX_TRUSTED, 1, SC(5, 0)));
	CHECK(m.anyone == SC(4, 0));
}

/*
 * Who takes part in a block ack session. The frame anyone can send does not:
 * it would move the window to its own number and leave every real frame
 * behind it. A recorded frame sent again does, so that the window's rule
 * refuses and counts it as the replay it is.
 */
static void test_session(void)
{
	CHECK(rtw_rx_in_session(RTW_RX_TRUSTED));
	CHECK(rtw_rx_in_session(RTW_RX_STALE));
	CHECK(!rtw_rx_in_session(RTW_RX_UNVOUCHED));
	/* as the frames come: not protected on a link with a key, on one without, protected */
	CHECK(!rtw_rx_in_session(rtw_rx_trust(0, 1, 0)));
	CHECK(rtw_rx_in_session(rtw_rx_trust(0, 0, 0)));
	CHECK(rtw_rx_in_session(rtw_rx_trust(1, 1, 0)));
	CHECK(rtw_rx_in_session(rtw_rx_trust(1, 1, 1)));
}

/*
 * Reassembly. The peer's MSDU waits for its next fragment; a fragment that
 * anyone could have sent, or a recorded one sent again, must not come near
 * it. Nothing of the peer's is at stake when the queue is empty or what
 * waits in it is not trusted itself.
 */
static void test_fragment_joins(void)
{
	int q;

	for (q = 0; q < 2; q++) {
		CHECK(rtw_rx_frag_joins(RTW_RX_TRUSTED, q));
		CHECK(rtw_rx_frag_joins(RTW_RX_UNVOUCHED, q) == !q);
		CHECK(rtw_rx_frag_joins(RTW_RX_STALE, q) == !q);
	}
	/* a link without a key: every fragment joins */
	CHECK(rtw_rx_frag_joins(rtw_rx_trust(0, 0, 0), 0));
	/* the forged first fragment that would abandon the peer's MSDU, and the recorded one */
	CHECK(!rtw_rx_frag_joins(rtw_rx_trust(0, 1, 0), 1));
	CHECK(!rtw_rx_frag_joins(rtw_rx_trust(1, 1, 1), 1));
	/* the peer's own next fragment */
	CHECK(rtw_rx_frag_joins(rtw_rx_trust(1, 1, 0), 1));
}

/*
 * A copy of a fragment of the MSDU being reassembled. While the peer's MSDU
 * waits for its next fragment, none of its fragments is delivered, so a
 * copy of one decrypts and is not behind on the key: only its packet number
 * gives it away. tail is the number of the last fragment queued.
 */
static void test_fragment_copy(void)
{
	const u64 tail = 1000;
	u64 pn;
	int ccmp, first, cont;

	/* every input against the rule spelled out per number */
	for (ccmp = 0; ccmp < 2; ccmp++)
		for (first = 0; first < 2; first++)
			for (cont = 0; cont < 2; cont++)
				for (pn = tail - 3; pn <= tail + 3; pn++) {
					/* a number this MSDU has used already */
					int used = pn <= tail;
					/*
					 * CCMP numbers the fragments of an MSDU one after the
					 * other, and the fragment number is authenticated:
					 * the next number on a later fragment is the next
					 * fragment, or a copy of it under another sequence
					 * number. TKIP only rises.
					 */
					int claims_next = ccmp && !first && pn == tail + 1 && !cont;

					CHECK(rtw_rx_frag_copy(ccmp, tail, pn, first, cont) == (used || claims_next));
				}

	/* review3 M1: f0 or f1 taken off the air while f0 and f1 wait, Retry cleared */
	CHECK(rtw_rx_frag_copy(1, 1001, 1000, 1, 0));
	CHECK(rtw_rx_frag_copy(1, 1001, 1001, 0, 0));
	CHECK(rtw_rx_frag_copy(0, 1001, 1000, 1, 0));
	CHECK(rtw_rx_frag_copy(0, 1001, 1001, 0, 0));
	/* the real f2, and the first fragment of the peer's next MSDU after it gave this one up */
	CHECK(!rtw_rx_frag_copy(1, 1001, 1002, 0, 1));
	CHECK(!rtw_rx_frag_copy(1, 1001, 1002, 1, 0));
	CHECK(!rtw_rx_frag_copy(0, 1001, 1005, 1, 0));
	/* the real f2 sent ahead of itself under another sequence number */
	CHECK(rtw_rx_frag_copy(1, 1001, 1002, 0, 0));
	/* TKIP: a later fragment that does not continue is no copy, the queue judges it */
	CHECK(!rtw_rx_frag_copy(0, 1001, 1002, 0, 0));
	/* far ahead: never a copy */
	CHECK(!rtw_rx_frag_copy(1, 1001, 5000, 0, 0));
}

/*
 * rtw_rx_action_sender_ok(): on an infrastructure station, spectrum
 * management, block ack, HT, SA Query and VHT action frames go to their
 * handlers only from the BSSID of the link (or the link being made), or the
 * block ack, HT and VHT ones from a TDLS peer; a station with no link takes
 * them from nobody. Every other
 * category, and every frame of a vif that is no infrastructure station (an
 * ad hoc member, an AP, a P2P group owner), goes on as before.
 */
static void test_action_sender_every_input(void)
{
	int sta, linked, from, tdls;
	unsigned int cat;

	for (sta = 0; sta < 2; sta++) {
		for (linked = 0; linked < 2; linked++) {
			for (from = 0; from < 2; from++) {
				for (tdls = 0; tdls < 2; tdls++) {
					for (cat = 0; cat < 256; cat++) {
						int one_sender = cat == 0 || cat == 3 || cat == 7 || cat == 8 || cat == 21;
						int direct_link = cat == 3 || cat == 7 || cat == 21;
						int want = !sta || !one_sender || (tdls && direct_link) || (linked && from);

						CHECK(!!rtw_rx_action_sender_ok(sta, linked, (u8)cat, from, tdls) == want);
					}
				}
			}
		}
	}
}

static void test_action_sender_cases(void)
{
	/* a linked station, a transmitter that is not the BSSID of the link: none of the five */
	CHECK(!rtw_rx_action_sender_ok(1, 1, 0, 0, 0));	/* a channel switch announcement */
	CHECK(!rtw_rx_action_sender_ok(1, 1, 3, 0, 0));	/* block ack */
	CHECK(!rtw_rx_action_sender_ok(1, 1, 7, 0, 0));	/* HT */
	CHECK(!rtw_rx_action_sender_ok(1, 1, 8, 0, 0));	/* SA Query */
	CHECK(!rtw_rx_action_sender_ok(1, 1, 21, 0, 0));	/* VHT */
	/* the same from the AP of the link: every one of them, as before */
	CHECK(rtw_rx_action_sender_ok(1, 1, 0, 1, 0));
	CHECK(rtw_rx_action_sender_ok(1, 1, 3, 1, 0));
	CHECK(rtw_rx_action_sender_ok(1, 1, 7, 1, 0));
	CHECK(rtw_rx_action_sender_ok(1, 1, 8, 1, 0));
	CHECK(rtw_rx_action_sender_ok(1, 1, 21, 1, 0));
	/* a station without a link, making none: from nobody, the last BSSID included */
	CHECK(!rtw_rx_action_sender_ok(1, 0, 0, 1, 0));
	CHECK(!rtw_rx_action_sender_ok(1, 0, 3, 1, 0));
	CHECK(!rtw_rx_action_sender_ok(1, 0, 21, 0, 0));
	/* an ad hoc member, an AP, a P2P group owner: every member's or station's frames, as before */
	CHECK(rtw_rx_action_sender_ok(0, 1, 0, 0, 0));
	CHECK(rtw_rx_action_sender_ok(0, 1, 3, 0, 0));
	CHECK(rtw_rx_action_sender_ok(0, 1, 21, 0, 0));
	CHECK(rtw_rx_action_sender_ok(0, 0, 3, 0, 0));
	/* public, radio measurement, Wi-Fi Direct and vendor categories: anyone's */
	CHECK(rtw_rx_action_sender_ok(1, 1, 4, 0, 0));
	CHECK(rtw_rx_action_sender_ok(1, 1, 5, 0, 0));
	CHECK(rtw_rx_action_sender_ok(1, 1, 0x7f, 0, 0));
	CHECK(rtw_rx_action_sender_ok(1, 0, 4, 0, 0));
	/* a TDLS peer: the block ack, HT and VHT frames of its direct link */
	CHECK(rtw_rx_action_sender_ok(1, 1, 3, 0, 1));
	CHECK(rtw_rx_action_sender_ok(1, 1, 7, 0, 1));
	CHECK(rtw_rx_action_sender_ok(1, 1, 21, 0, 1));
	/* but no channel switch announcement or SA Query frame: a TDLS peer sends none */
	CHECK(!rtw_rx_action_sender_ok(1, 1, 0, 0, 1));
	CHECK(!rtw_rx_action_sender_ok(1, 1, 8, 0, 1));
	/* the callers hand over truth values of flag tests */
	CHECK(!rtw_rx_action_sender_ok(0x8, 0x81, 3, 0, 0));
	CHECK(rtw_rx_action_sender_ok(0x8, 0x80, 3, 1, 0));
}

int main(void)
{
	int a, b;

	test_trust_every_input();
	test_session();
	test_fragment_joins();
	test_fragment_copy();
	test_dup_every_state();
	test_init();
	test_first_frame_4095_15();
	for (a = 0; a < 2; a++) {
		for (b = 0; b < 2; b++) {
			test_forged_number(a, b);
			test_replayed_number(a, b);
		}
		test_real_duplicates(a);
	}
	test_first_transmission();
	test_fragments();
	test_handshake_retransmissions();
	test_action_sender_every_input();
	test_action_sender_cases();
	printf("rx-trust-test: %lu checks, %lu failed\n", t_checks, t_failures);
	return t_failures ? 1 : 0;
}
