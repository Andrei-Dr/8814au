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

int main(void)
{
	test_rx_checked();

	printf("pmf-test: %lu checks, %lu failures\n", t_checks, t_failures);
	return t_failures ? 1 : 0;
}
