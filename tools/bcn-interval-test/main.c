// SPDX-License-Identifier: GPL-2.0
/*
 * A beacon interval of 0 is refused at the join, and the 64-bit helpers the
 * TSF code divides with never divide by zero. See the Makefile.
 */
#include "bcn_host.h"
#include "bcn_cut.h"

static unsigned long checks, failures;

#define CHECK(cond, ...) do {						\
	checks++;							\
	if (!(cond)) {							\
		failures++;						\
		if (failures <= 20) {					\
			printf("FAIL %s:%d: ", __FILE__, __LINE__);	\
			printf(__VA_ARGS__);				\
			printf("\n");					\
		}							\
	}								\
} while (0)

/* a small deterministic generator: the same values on every host */
static u64 rng = 0x9e3779b97f4a7c15ULL;
static u64 next(void)
{
	rng ^= rng << 13;
	rng ^= rng >> 7;
	rng ^= rng << 17;
	return rng;
}

static void check_interval(void)
{
	WLAN_BSSID_EX bss;
	unsigned int v;

	for (v = 0; v <= 0xffff; v++) {
		u16 got;

		memset(&bss, 0xa5, sizeof(bss));
		/* timestamp (8 bytes), then the interval, little endian */
		bss.IEs[8] = v & 0xff;
		bss.IEs[9] = v >> 8;
		got = get_beacon_interval(&bss);
		CHECK(got == v, "interval bytes %02x %02x read as %u", v & 0xff, v >> 8, got);
		CHECK(rtw_bcn_interval_joinable(got) == (v != 0),
		      "interval %u: the join %s", v, rtw_bcn_interval_joinable(got) ? "goes on" : "is refused");
	}
}

static void check_one(u64 x, u64 y)
{
	unsigned long z0 = n_div0;
	u64 m = rtw_modular64(x, y);
	u64 d = rtw_division64(x, y);

	CHECK(n_div0 == z0, "x %llu y %llu: a divide by zero", (unsigned long long)x, (unsigned long long)y);
	if (y == 0) {
		CHECK(m == 0, "x %llu mod 0 is %llu, not 0", (unsigned long long)x, (unsigned long long)m);
		CHECK(d == 0, "x %llu / 0 is %llu, not 0", (unsigned long long)x, (unsigned long long)d);
		return;
	}
	CHECK(m == x % y, "x %llu mod y %llu is %llu, not %llu", (unsigned long long)x,
	      (unsigned long long)y, (unsigned long long)m, (unsigned long long)(x % y));
	CHECK(d == x / y, "x %llu / y %llu is %llu, not %llu", (unsigned long long)x,
	      (unsigned long long)y, (unsigned long long)d, (unsigned long long)(x / y));
}

static void check_helpers(void)
{
	static const u64 edge[] = {
		0, 1, 2, 1023, 1024, 102400, 0xffffffffULL, 0x100000000ULL, 0x100000001ULL,
		0x200000000ULL, 0xffffffff00000000ULL, 0x8000000000000000ULL, ~0ULL,
	};
	unsigned int i, j, k;

	for (i = 0; i < sizeof(edge) / sizeof(edge[0]); i++)
		for (j = 0; j < sizeof(edge) / sizeof(edge[0]); j++)
			check_one(edge[i], edge[j]);
	/* the TSF code's divisors: an interval in TU times 1024 us */
	for (k = 0; k <= 0xffff; k += 7)
		check_one(next(), (u64)k * 1024);
	for (k = 0; k < 100000; k++) {
		u64 y = next();

		/* divisors of every width, low words of zero included */
		y >>= next() % 64;
		if (k % 5 == 0)
			y <<= 32;
		check_one(next(), y);
	}
}

int main(void)
{
	check_interval();
	check_helpers();
#ifdef BCN_RULE_ABSENT
	CHECK(0, "the join's rule rtw_bcn_interval_joinable() is not in include/rtw_mlme_ext.h");
#endif
	printf("bcn-interval-test: %lu checks, %lu failures (%lu divides, %lu divides by zero asked for)\n",
	       checks, failures, n_div, n_div0);
	return failures ? 1 : 0;
}
