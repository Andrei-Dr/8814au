// SPDX-License-Identifier: GPL-2.0
/*
 * Tests of include/rtw_pmf.h: the management frame protection rules that are
 * plain logic. See the Makefile.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;

#include "rtw_pmf.h"

static unsigned long t_checks, t_failures;

#define CHECK(cond, ...) \
	do { \
		t_checks++; \
		if (!(cond)) { \
			t_failures++; \
			if (t_failures <= 20) { \
				fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); \
				fprintf(stderr, __VA_ARGS__); \
				fprintf(stderr, "\n"); \
			} \
		} \
	} while (0)

/*
 * rtw_pmf_rx_checked(): the protection rules hold from the BIP key on, and
 * from the pairwise key of a protecting peer on; with neither, nothing is
 * checked. rtw_pmf_bip_verifiable(): only with a BIP key.
 */
static void test_rx_checked(void)
{
	int bip, mfp, keyed;

	/* the link the rule was missing for: a protecting peer, its pairwise key in, no BIP key (yet, or ever) */
	CHECK(rtw_pmf_rx_checked(0, 1, 1), "a protecting peer with its pairwise key, no BIP key");
	/* a network without protection: a frame with the Protected bit is its handler's (shared-key authentication) */
	CHECK(!rtw_pmf_rx_checked(0, 0, 0), "no protection at all");
	CHECK(!rtw_pmf_rx_checked(0, 0, 1), "a peer with a pairwise key and no protection");
	/* the handshake is still on: the peer can protect nothing yet */
	CHECK(!rtw_pmf_rx_checked(0, 1, 0), "a protecting peer without its pairwise key");
	/* the callers hand over bits of flag words */
	CHECK(rtw_pmf_rx_checked(0, 0x400, 0x80), "flags given as bits");

	for (bip = 0; bip <= 1; bip++) {
		for (mfp = 0; mfp <= 1; mfp++) {
			for (keyed = 0; keyed <= 1; keyed++) {
				CHECK(!!rtw_pmf_rx_checked(bip, mfp, keyed) == (bip || (mfp && keyed)),
				      "checked: bip %d mfp %d keyed %d", bip, mfp, keyed);
				/* what is verified with the BIP key is checked at all */
				CHECK(!rtw_pmf_bip_verifiable(bip) || rtw_pmf_rx_checked(bip, mfp, keyed),
				      "verifiable and not checked: bip %d mfp %d keyed %d", bip, mfp, keyed);
			}
		}
	}
	CHECK(rtw_pmf_bip_verifiable(1) && rtw_pmf_bip_verifiable(0x10), "a BIP key verifies");
	CHECK(!rtw_pmf_bip_verifiable(0), "no BIP key verifies nothing");
}

/*
 * rtw_sa_query_sent() and rtw_sa_query_answer(): a response is the answer
 * only if it carries the identifier of a request that is out, of the
 * association the station has now.
 */
static void test_sa_query_answer(void)
{
	static const u16 ids[] = { 0, 1, 2, 0x00ff, 0x0100, 0x1234, 0x3412, 0x7fff, 0x8000, 0xfffe, 0xffff };
	struct rtw_sa_query q;
	unsigned int i, j, n;

	/* nothing is asked: nothing is an answer */
	memset(&q, 0, sizeof(q));
	for (i = 0; i < sizeof(ids) / sizeof(ids[0]); i++)
		CHECK(!rtw_sa_query_answer(&q, 1, ids[i]), "an answer to no request (%04x)", ids[i]);

	/* one request: its identifier answers, once; every other one does not, and leaves the request out */
	for (i = 0; i < sizeof(ids) / sizeof(ids[0]); i++) {
		memset(&q, 0, sizeof(q));
		rtw_sa_query_sent(&q, 1, ids[i]);
		for (j = 0; j < sizeof(ids) / sizeof(ids[0]); j++)
			if (j != i)
				CHECK(!rtw_sa_query_answer(&q, 1, ids[j]), "%04x answers a request with %04x", ids[j], ids[i]);
		CHECK(q.sent == 1, "a response that is no answer took the request away");
		CHECK(rtw_sa_query_answer(&q, 1, ids[i]), "the identifier %04x of the request is no answer", ids[i]);
		CHECK(q.sent == 0, "an answered request is still out");
		CHECK(!rtw_sa_query_answer(&q, 1, ids[i]), "the answer %04x counts twice", ids[i]);
	}

	/* several requests: the identifier of any of them answers, and then all of them are over */
	for (n = 2; n <= RTW_SA_QUERY_TRIES; n++) {
		for (i = 0; i < n; i++) {
			memset(&q, 0, sizeof(q));
			for (j = 0; j < n; j++)
				rtw_sa_query_sent(&q, 1, (u16)(0x100 + j));
			CHECK(q.sent == n, "%u requests are %u", n, q.sent);
			CHECK(!rtw_sa_query_answer(&q, 1, (u16)(0x100 + n)), "the next identifier answers");
			CHECK(!rtw_sa_query_answer(&q, 1, 0x00ff), "the identifier before the first answers");
			CHECK(rtw_sa_query_answer(&q, 1, (u16)(0x100 + i)), "request %u of %u is not answered by its identifier", i, n);
			for (j = 0; j < n; j++)
				CHECK(!rtw_sa_query_answer(&q, 1, (u16)(0x100 + j)), "request %u still out after the answer", j);
		}
	}

	/* more requests than the table holds: the oldest are forgotten, the newest answer */
	for (i = 0; i < RTW_SA_QUERY_TRIES + 2; i++) {
		memset(&q, 0, sizeof(q));
		for (j = 0; j < RTW_SA_QUERY_TRIES + 2; j++)
			rtw_sa_query_sent(&q, 1, (u16)(0x200 + j));
		CHECK(q.sent == RTW_SA_QUERY_TRIES, "the table holds %u", q.sent);
		CHECK(!!rtw_sa_query_answer(&q, 1, (u16)(0x200 + i)) == (i >= 2), "request %u of %u", i, RTW_SA_QUERY_TRIES + 2);
	}

	/* the requests of an earlier association: its answers are none, and a new request starts over */
	memset(&q, 0, sizeof(q));
	rtw_sa_query_sent(&q, 1, 0x300);
	rtw_sa_query_sent(&q, 1, 0x301);
	CHECK(!rtw_sa_query_answer(&q, 0, 0x300), "an answer to a request of an earlier association");
	CHECK(q.sent == 0 && !rtw_sa_query_answer(&q, 1, 0x301), "a request of an earlier association is still out");
	rtw_sa_query_sent(&q, 1, 0x300);
	rtw_sa_query_sent(&q, 0, 0x400);
	CHECK(q.sent == 1, "a request of an earlier association kept with the new one");
	CHECK(!rtw_sa_query_answer(&q, 1, 0x300) && rtw_sa_query_answer(&q, 1, 0x400), "the new association's request");
}

int main(void)
{
	test_rx_checked();
	test_sa_query_answer();

	printf("pmf-test: %lu checks, %lu failures\n", t_checks, t_failures);
	return t_failures ? 1 : 0;
}
