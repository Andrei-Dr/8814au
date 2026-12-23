// SPDX-License-Identifier: GPL-2.0
/*
 * RX parser tests: usage rxparse_test [iterations [seed [radiotap.pcap]]]
 * Runs the fixed cases, then that many random rounds per suite. With a third
 * argument every radiotap header built is also written to that pcap file, for
 * a dissector to judge (make pcap).
 *
 * rxparse_test corpus <dir> [seed] writes transfers and their expected
 * outcome for the driver's rx_selftest proc node instead (make corpus).
 */
#include "t.h"

unsigned long t_checks, t_failures;

int main(int argc, char **argv)
{
	unsigned long iters = argc > 1 ? strtoul(argv[1], NULL, 0) : 20000;
	u64 seed = argc > 2 ? strtoull(argv[2], NULL, 0) : 0;

	if (argc > 2 && !strcmp(argv[1], "corpus")) {
		corpus_agg(argv[2], argc > 3 ? strtoull(argv[3], NULL, 0) : 0);
		if (t_failures)
			fprintf(stderr, "%lu failures while writing the corpus\n", t_failures);
		return t_failures ? 1 : 0;
	}

	test_agg(iters, seed);
	test_desc(iters * 10 + 100000, seed);
	test_hdr(seed);
	test_c2h(iters, seed);
	test_rtap(argc > 3 ? argv[3] : NULL);
	test_ccmp(iters, seed);
	test_mic();
	test_pn(iters, seed);
	test_msdu(iters, seed);
	test_ie(iters, seed);
	test_getters();
	test_wep();
	test_keys();
	test_txkey(iters, seed);
	test_rxagg();
	test_recvbuf();
	test_pppoe(iters, seed);
	test_br(iters, seed);

	printf("%lu checks, %lu failures (%lu random rounds, seed %llu)\n",
		t_checks, t_failures, iters, (unsigned long long)seed);
	return t_failures ? 1 : 0;
}
