// SPDX-License-Identifier: GPL-2.0
/*
 * Tests of rtw_gas_req_holds_scan() and rtw_p2p_rx_answers(): usage gas_req_test
 * A received GAS initial request holds off scans only where an exchange of
 * user space that it can belong to is open (include/rtw_gas_req.h).
 */
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

typedef unsigned char u8;
#define ETH_ALEN 6

#include "rtw_gas_req.h"
#include "rtw_p2p_answer.h"

static unsigned long t_checks, t_failures;

#define CHECK(cond) \
	do { \
		t_checks++; \
		if (!(cond)) { \
			t_failures++; \
			fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond); \
		} \
	} while (0)

/* the cases by name: who receives the request */
static void test_named(void)
{
	/* a station, associated or not, with no remain-on-channel: no hold */
	CHECK(!rtw_gas_req_holds_scan(false, false, false));
	/* a P2P device listening, or a DPP configurator waiting off channel */
	CHECK(rtw_gas_req_holds_scan(true, false, false));
	/* an access point (hostapd's GAS server) or a P2P group owner */
	CHECK(rtw_gas_req_holds_scan(false, true, false));
	/* a P2P group client */
	CHECK(rtw_gas_req_holds_scan(false, false, true));
}

/* every combination: a hold exactly when one of the three states is on */
static void test_all(void)
{
	unsigned int m;

	for (m = 0; m < 8; m++) {
		bool roch = m & 1, ap = m & 2, client = m & 4;

		CHECK(rtw_gas_req_holds_scan(roch, ap, client) == (roch || ap || client));
	}
}

/*
 * A received P2P response or confirm writes the exchange only when it
 * answers a frame of ours (include/rtw_p2p_answer.h): every input.
 */
static void test_answers_all(void)
{
	unsigned int m;

	for (m = 0; m < 8; m++) {
		bool tx = m & 1, matches = m & 2, ours = m & 4;

		CHECK(rtw_p2p_rx_answers(tx, matches, ours) == (matches && (tx || ours)));
	}
}

/* peers are small numbers here; their addresses differ in one byte */
enum { NOBODY = 0, PEER = 1, OTHER = 2, THIRD = 3, FIRST = 4 };

static const u8 addrs[5][ETH_ALEN] = {
	{ 0, 0, 0, 0, 0, 0 },
	{ 0x02, 0x11, 0x22, 0x33, 0x44, 0x01 },
	{ 0x02, 0x11, 0x22, 0x33, 0x44, 0x02 },
	{ 0x02, 0x11, 0x22, 0x33, 0x44, 0x03 },
	{ 0x06, 0x11, 0x22, 0x33, 0x44, 0x01 },
};

/* the record of a frame of ours: its peer and token, once, the newer wins */
static void test_sent(void)
{
	struct rtw_p2p_sent s;
	unsigned int t;

	memset(&s, 0xa5, sizeof(s));
	rtw_p2p_sent_clear(&s);
	/* empty: no frame answers it, not even token 0 from address 0 */
	for (t = 0; t < 256; t++) {
		CHECK(!rtw_p2p_sent_answered(&s, addrs[NOBODY], (u8)t));
		CHECK(!rtw_p2p_sent_answered(&s, addrs[PEER], (u8)t));
	}

	rtw_p2p_sent_set(&s, addrs[PEER], 9);
	for (t = 0; t < 256; t++)
		CHECK(rtw_p2p_sent_answered(&s, addrs[PEER], (u8)t) == (t == 9));
	CHECK(!rtw_p2p_sent_answered(&s, addrs[OTHER], 9));
	CHECK(!rtw_p2p_sent_answered(&s, addrs[FIRST], 9));
	CHECK(!rtw_p2p_sent_answered(&s, addrs[NOBODY], 9));

	rtw_p2p_sent_set(&s, addrs[OTHER], 0);
	CHECK(!rtw_p2p_sent_answered(&s, addrs[PEER], 9));
	CHECK(rtw_p2p_sent_answered(&s, addrs[OTHER], 0));

	rtw_p2p_sent_clear(&s);
	CHECK(!rtw_p2p_sent_answered(&s, addrs[OTHER], 0));
}

/*
 * The exchanges of rtw_p2p_check_frames() (core/rtw_p2p.c), the records of
 * the frames of ours, and the scan hold-offs their readers move, as the
 * driver has them (tools/source-rules-test/p2p-answer.rules holds those
 * lines).
 */
enum { NEGO_REQ, NEGO_RESP, NEGO_CONF, INVIT_REQ, INVIT_RESP, PD_REQ, PD_RESP };

struct xchg {
	u8 state, peer, token, active, status;
};

struct p2p_model {
	struct xchg nego, invit;
	struct rtw_p2p_sent nego_req, nego_resp, invit_req, pd_req;
	unsigned int nego_holds, peer_holds; /* scan hold-offs moved */
};

static void xchg_init(struct xchg *x)
{
	x->state = 0xff;
	x->peer = NOBODY;
	x->token = 0;
	x->active = 0xff;
	x->status = 0xff;
}

static void model_init(struct p2p_model *p)
{
	memset(p, 0, sizeof(*p));
	xchg_init(&p->nego);
	xchg_init(&p->invit);
	rtw_p2p_sent_clear(&p->nego_req);
	rtw_p2p_sent_clear(&p->nego_resp);
	rtw_p2p_sent_clear(&p->invit_req);
	rtw_p2p_sent_clear(&p->pd_req);
}

/* a request: written from any peer, as before */
static void xchg_req(struct xchg *x, bool tx, u8 peer, u8 token)
{
	if (x->token != token)
		xchg_init(x);
	x->peer = peer;
	x->active = tx ? 1 : 0;
	x->token = token;
	x->state = 0;
}

/* one frame through check_frames and the reader of its side; returns "answered" */
static bool frame(struct p2p_model *p, int sub, bool tx, u8 peer, u8 token, u8 status)
{
	struct xchg *n = &p->nego, *i = &p->invit;
	const u8 *a = addrs[peer];
	bool ok = false;

	switch (sub) {
	case NEGO_REQ:
		xchg_req(n, tx, peer, token);
		if (tx)
			rtw_p2p_sent_set(&p->nego_req, a, token);
		break;
	case NEGO_RESP:
		if (tx)
			rtw_p2p_sent_set(&p->nego_resp, a, token);
		ok = rtw_p2p_rx_answers(tx, n->token == token && n->state == 0 && n->peer == peer,
					rtw_p2p_sent_answered(&p->nego_req, a, token));
		if (ok) {
			n->status = status;
			n->state = 1;
			if (status != 0)
				n->token = 0;
		}
		if (!tx && ok)
			rtw_p2p_sent_clear(&p->nego_req);
		break;
	case NEGO_CONF:
		ok = rtw_p2p_rx_answers(tx, n->token == token && n->state == 1 && n->peer == peer,
					rtw_p2p_sent_answered(&p->nego_resp, a, token));
		if (ok) {
			n->status = status;
			n->state = 2;
			n->token = 0;
		}
		if (!tx && ok)
			rtw_p2p_sent_clear(&p->nego_resp);
		/* the reader on either side: our transmit, or a received confirm that answered */
		if ((tx || ok) && n->state == 2 && n->status == 0)
			p->nego_holds++;
		break;
	case INVIT_REQ:
		xchg_req(i, tx, peer, token);
		if (tx)
			rtw_p2p_sent_set(&p->invit_req, a, token);
		break;
	case INVIT_RESP:
		ok = rtw_p2p_rx_answers(tx, i->token == token && i->state == 0 && i->peer == peer,
					rtw_p2p_sent_answered(&p->invit_req, a, token));
		if (ok) {
			i->status = status;
			i->state = 1;
			i->token = 0;
		}
		if (!tx && ok)
			rtw_p2p_sent_clear(&p->invit_req);
		/* received: moved when it answered; sent: the persistent group reader (flags not modeled) */
		if ((!tx && ok) || (tx && i->status == 0))
			p->peer_holds++;
		break;
	case PD_REQ:
		if (tx)
			rtw_p2p_sent_set(&p->pd_req, a, token);
		break;
	case PD_RESP:
		if (!tx && rtw_p2p_sent_answered(&p->pd_req, a, token)) {
			rtw_p2p_sent_clear(&p->pd_req);
			ok = true;
			p->peer_holds++;
		}
		break;
	}
	return !tx && ok;
}

/* a negotiation started here, and one the peer started: written and held as before */
static void test_nego_honest(void)
{
	struct p2p_model p;

	model_init(&p);
	frame(&p, NEGO_REQ, true, PEER, 5, 0);
	CHECK(frame(&p, NEGO_RESP, false, PEER, 5, 0));
	CHECK(p.nego.state == 1 && p.nego.status == 0);
	frame(&p, NEGO_CONF, true, PEER, 5, 0);
	CHECK(p.nego.state == 2 && p.nego_holds == 1);

	model_init(&p);
	frame(&p, NEGO_REQ, false, PEER, 7, 0);
	frame(&p, NEGO_RESP, true, PEER, 7, 0);
	CHECK(p.nego.state == 1);
	CHECK(frame(&p, NEGO_CONF, false, PEER, 7, 0));
	CHECK(p.nego.state == 2 && p.nego_holds == 1);
	/* the finished exchange: a repeated confirm, or one from a third address, moves nothing */
	CHECK(!frame(&p, NEGO_CONF, false, PEER, 7, 0));
	CHECK(!frame(&p, NEGO_CONF, false, THIRD, 7, 0));
	CHECK(!frame(&p, NEGO_CONF, false, THIRD, 0, 0));
	CHECK(p.nego_holds == 1);

	/* the peer has no answer yet (status 1), then sends its own request */
	model_init(&p);
	frame(&p, NEGO_REQ, true, PEER, 1, 0);
	CHECK(frame(&p, NEGO_RESP, false, PEER, 1, 1));
	CHECK(p.nego.state == 1 && p.nego.status == 1 && p.nego.token == 0);
	frame(&p, NEGO_REQ, false, PEER, 4, 0);
	frame(&p, NEGO_RESP, true, PEER, 4, 0);
	CHECK(frame(&p, NEGO_CONF, false, PEER, 4, 0));
	CHECK(p.nego.state == 2 && p.nego_holds == 1);

	/* ... or this side has none yet, and asks again later */
	model_init(&p);
	frame(&p, NEGO_REQ, false, PEER, 2, 0);
	frame(&p, NEGO_RESP, true, PEER, 2, 1);
	CHECK(p.nego.state == 1 && p.nego.token == 0);
	frame(&p, NEGO_REQ, true, PEER, 3, 0);
	CHECK(frame(&p, NEGO_RESP, false, PEER, 3, 0));
	frame(&p, NEGO_CONF, true, PEER, 3, 0);
	CHECK(p.nego.state == 2 && p.nego_holds == 1);
}

/*
 * Both sides send a request with the same dialog token (wpa_supplicant
 * starts each peer's token at 1): the side with the lower address waits for
 * the response to its own, the other answers the peer's, in either order of
 * the two requests.
 */
static void test_nego_crossed(void)
{
	struct p2p_model p;
	unsigned int first;

	for (first = 0; first < 2; first++) {
		/* the lower address: our request is answered, we confirm */
		model_init(&p);
		frame(&p, NEGO_REQ, first == 0, PEER, 1, 0);
		frame(&p, NEGO_REQ, first != 0, PEER, 1, 0);
		CHECK(frame(&p, NEGO_RESP, false, PEER, 1, 0));
		CHECK(p.nego.state == 1);
		frame(&p, NEGO_CONF, true, PEER, 1, 0);
		CHECK(p.nego.state == 2 && p.nego_holds == 1);

		/* the higher address: we answer the peer's request, it confirms */
		model_init(&p);
		frame(&p, NEGO_REQ, first == 0, PEER, 1, 0);
		frame(&p, NEGO_REQ, first != 0, PEER, 1, 0);
		frame(&p, NEGO_RESP, true, PEER, 1, 0);
		CHECK(p.nego.state == 1);
		CHECK(frame(&p, NEGO_CONF, false, PEER, 1, 0));
		CHECK(p.nego.state == 2 && p.nego_holds == 1);
	}
}

/* responses and confirms nobody asked for write and move nothing */
static void test_nego_strangers(void)
{
	struct p2p_model p;

	/* a peer answers its own request, then confirms it */
	model_init(&p);
	frame(&p, NEGO_REQ, false, OTHER, 9, 0);
	CHECK(p.nego.state == 0 && p.nego.active == 0 && p.nego.peer == OTHER);
	CHECK(!frame(&p, NEGO_RESP, false, OTHER, 9, 0));
	CHECK(p.nego.state == 0);
	CHECK(!frame(&p, NEGO_CONF, false, OTHER, 9, 0));
	CHECK(p.nego.state == 0 && p.nego_holds == 0);

	/* our request: a response from a third address, another address or another token */
	model_init(&p);
	frame(&p, NEGO_REQ, true, PEER, 5, 0);
	CHECK(!frame(&p, NEGO_RESP, false, THIRD, 5, 0));
	CHECK(!frame(&p, NEGO_RESP, false, FIRST, 5, 0));
	CHECK(!frame(&p, NEGO_RESP, false, PEER, 6, 0));
	CHECK(p.nego.state == 0);
	/* a confirm of our own request: we confirm, the peer does not */
	CHECK(frame(&p, NEGO_RESP, false, PEER, 5, 0));
	CHECK(!frame(&p, NEGO_CONF, false, PEER, 5, 0));
	CHECK(p.nego.state == 1 && p.nego_holds == 0);

	/* our response, live: a confirm from a third address or with another token */
	model_init(&p);
	frame(&p, NEGO_REQ, false, PEER, 8, 0);
	frame(&p, NEGO_RESP, true, PEER, 8, 0);
	CHECK(!frame(&p, NEGO_CONF, false, THIRD, 8, 0));
	CHECK(!frame(&p, NEGO_CONF, false, FIRST, 8, 0));
	CHECK(!frame(&p, NEGO_CONF, false, PEER, 9, 0));
	CHECK(p.nego.state == 1 && p.nego_holds == 0);
	CHECK(frame(&p, NEGO_CONF, false, PEER, 8, 0));
	CHECK(p.nego_holds == 1);

	/* our response said no (status 1): no confirm answers it, not even token 0 */
	model_init(&p);
	frame(&p, NEGO_REQ, false, PEER, 6, 0);
	frame(&p, NEGO_RESP, true, PEER, 6, 1);
	CHECK(p.nego.state == 1 && p.nego.token == 0);
	CHECK(!frame(&p, NEGO_CONF, false, PEER, 0, 0));
	CHECK(!frame(&p, NEGO_CONF, false, PEER, 6, 0));
	CHECK(p.nego.state == 1 && p.nego_holds == 0);

	/* nothing of ours at all */
	model_init(&p);
	CHECK(!frame(&p, NEGO_RESP, false, PEER, 0, 0));
	CHECK(!frame(&p, NEGO_CONF, false, PEER, 0, 0));
	CHECK(!frame(&p, NEGO_RESP, false, NOBODY, 0, 0));
	CHECK(p.nego.state == 0xff && p.nego_holds == 0);
}

static void test_invit(void)
{
	struct p2p_model p;
	unsigned int first;

	/* our invitation: its response is written and moves the hold-off, once */
	model_init(&p);
	frame(&p, INVIT_REQ, true, PEER, 3, 0);
	CHECK(!frame(&p, INVIT_RESP, false, THIRD, 3, 0));
	CHECK(!frame(&p, INVIT_RESP, false, FIRST, 3, 0));
	CHECK(!frame(&p, INVIT_RESP, false, PEER, 4, 0));
	CHECK(p.invit.state == 0 && p.peer_holds == 0);
	CHECK(frame(&p, INVIT_RESP, false, PEER, 3, 0));
	CHECK(p.invit.state == 1 && p.invit.status == 0 && p.peer_holds == 1);
	CHECK(!frame(&p, INVIT_RESP, false, PEER, 3, 0));
	CHECK(p.peer_holds == 1);

	/* the peer's invitation: our response is written as before, a received one is not */
	model_init(&p);
	frame(&p, INVIT_REQ, false, PEER, 4, 0);
	CHECK(!frame(&p, INVIT_RESP, false, PEER, 4, 0));
	CHECK(p.invit.state == 0 && p.peer_holds == 0);
	frame(&p, INVIT_RESP, true, PEER, 4, 0);
	CHECK(p.invit.state == 1 && p.peer_holds == 1);

	/* both invite with the same token, in either order: our invitation is answered */
	for (first = 0; first < 2; first++) {
		model_init(&p);
		frame(&p, INVIT_REQ, first == 0, PEER, 1, 0);
		frame(&p, INVIT_REQ, first != 0, PEER, 1, 0);
		CHECK(frame(&p, INVIT_RESP, false, PEER, 1, 0));
		CHECK(p.invit.state == 1 && p.peer_holds == 1);
	}

	/* nothing of ours */
	model_init(&p);
	CHECK(!frame(&p, INVIT_RESP, false, PEER, 0, 0));
	CHECK(p.invit.state == 0xff && p.peer_holds == 0);
}

static void test_pd(void)
{
	struct p2p_model p;

	/* our request: only its peer's response with its token, once */
	model_init(&p);
	frame(&p, PD_REQ, true, PEER, 1, 0);
	CHECK(!frame(&p, PD_RESP, false, THIRD, 1, 0));
	CHECK(!frame(&p, PD_RESP, false, FIRST, 1, 0));
	CHECK(!frame(&p, PD_RESP, false, PEER, 2, 0));
	CHECK(p.peer_holds == 0);
	CHECK(frame(&p, PD_RESP, false, PEER, 1, 0));
	CHECK(p.peer_holds == 1);
	CHECK(!frame(&p, PD_RESP, false, PEER, 1, 0));
	CHECK(p.peer_holds == 1);

	/* the newer request wins */
	model_init(&p);
	frame(&p, PD_REQ, true, PEER, 1, 0);
	frame(&p, PD_REQ, true, OTHER, 2, 0);
	CHECK(!frame(&p, PD_RESP, false, PEER, 1, 0));
	CHECK(frame(&p, PD_RESP, false, OTHER, 2, 0));

	/* no request of ours: an empty record matches no frame, not even token 0 from address 0 */
	model_init(&p);
	CHECK(!frame(&p, PD_RESP, false, NOBODY, 0, 0));
	CHECK(!frame(&p, PD_RESP, false, PEER, 1, 0));
	/* the peer's request and our response: nothing to move, as before */
	frame(&p, PD_REQ, false, PEER, 1, 0);
	CHECK(!p.pd_req.valid);
	CHECK(!frame(&p, PD_RESP, true, PEER, 1, 0));
	CHECK(p.peer_holds == 0);
}

int main(void)
{
	test_named();
	test_all();
	test_answers_all();
	test_sent();
	test_nego_honest();
	test_nego_crossed();
	test_nego_strangers();
	test_invit();
	test_pd();

	printf("gas-req-test: %lu checks, %lu failures\n", t_checks, t_failures);
	return t_failures ? 1 : 0;
}
