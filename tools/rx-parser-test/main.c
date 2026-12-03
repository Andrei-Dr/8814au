// SPDX-License-Identifier: GPL-2.0
/*
 * RX parser tests: usage rxparse_test [iterations [seed [radiotap.pcap]]]
 * Runs the fixed cases, then that many random rounds per suite. With a third
 * argument every radiotap header built is also written to that pcap file, for
 * a dissector to judge (make pcap).
 */
#include "t.h"

unsigned long t_checks, t_failures;

int main(int argc, char **argv)
{
	unsigned long iters = argc > 1 ? strtoul(argv[1], NULL, 0) : 20000;
	u64 seed = argc > 2 ? strtoull(argv[2], NULL, 0) : 0;

	test_agg(iters, seed);
	test_hdr(seed);
	test_c2h(iters, seed);
	test_rtap(argc > 3 ? argv[3] : NULL);

	printf("%lu checks, %lu failures (%lu random rounds, seed %llu)\n",
		t_checks, t_failures, iters, (unsigned long long)seed);
	return t_failures ? 1 : 0;
}
