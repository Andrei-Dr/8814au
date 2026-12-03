// SPDX-License-Identifier: GPL-2.0
/* libFuzzer entry: make fuzz (needs clang with -fsanitize=fuzzer) */
#include "t.h"

unsigned long t_checks, t_failures;

int LLVMFuzzerTestOneInput(const u8 *data, size_t size)
{
	fuzz_agg_one(data, size);
	if (t_failures)
		abort();
	return 0;
}
