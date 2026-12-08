// SPDX-License-Identifier: GPL-2.0
/*
 * RX body tests: usage rxbody_test [iterations [seed]]
 * Runs the fixed cases, then that many random rounds per suite.
 */
#include "t.h"

unsigned long t_checks, t_failures;

int main(int argc, char **argv)
{
	unsigned long iters = argc > 1 ? strtoul(argv[1], NULL, 0) : 20000;
	u64 seed = argc > 2 ? strtoull(argv[2], NULL, 0) : 0;

	test_eapol(iters, seed);
	test_tcp(iters, seed);
	test_mic(iters, seed);
	test_llc(iters, seed);
	test_mgmt(iters, seed);
	test_defrag(iters, seed);

	printf("%lu checks, %lu failures (%lu random rounds, seed %llu)\n",
		t_checks, t_failures, iters, (unsigned long long)seed);
	return t_failures ? 1 : 0;
}
