// SPDX-License-Identifier: GPL-2.0
/*
 * Beacon loss threshold of the gain control: fixed cases, then every beacon
 * interval and every share against the definition worked out in 64 bits.
 */
#include <stdint.h>
#include <stdio.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;

#include "rtw_dig_bcn.h"

static unsigned long t_checks, t_failures;

#define CHECK(cond, ...) \
	do { \
		t_checks++; \
		if (!(cond)) { \
			if (t_failures++ < 20) { \
				fprintf(stderr, "%s:%d: %s: ", __FILE__, __LINE__, #cond); \
				fprintf(stderr, __VA_ARGS__); \
				fputc('\n', stderr); \
			} \
		} \
	} while (0)

/*
 * The definition, from the units: the period is 2 000 000 us, a beacon
 * interval is bi * 1024 us. The limit is pct percent of period / interval,
 * rounded up; nothing when fewer than two beacons fit into the period.
 */
static unsigned int want(unsigned int bi, int pct)
{
	const u64 period_us = 2000000;
	u64 interval_us = (u64)bi * 1024;
	u64 th;

	if (pct <= 0)
		return 0;
	if (pct > 100)
		pct = 100;
	if (!bi)
		return 5;
	if (2 * interval_us > period_us)
		return 0;
	th = (period_us * (u64)pct + interval_us * 100 - 1) / (interval_us * 100);
	return th > 255 ? 255 : (unsigned int)th;
}

static void test_fixed(void)
{
	/* the vendor's count at the usual interval: unchanged */
	CHECK(rtw_dig_bcn_loss_th(100, RTW_DIG_BCN_LOSS_PCT) == 5, "100 TU, default share");
	CHECK(RTW_DIG_BCN_LOSS_TH == 5, "fallback count");
	/* half of the beacons due (19.5), rounded up: the rule of the in-kernel rtw88 driver */
	CHECK(rtw_dig_bcn_loss_th(100, 50) == 10, "100 TU, half");
	/* off */
	CHECK(rtw_dig_bcn_loss_th(100, 0) == 0, "share 0");
	CHECK(rtw_dig_bcn_loss_th(100, -3) == 0, "negative share");
	CHECK(rtw_dig_bcn_loss_th(0, 0) == 0, "share 0, interval unknown");
	/* interval not known yet: the vendor's count */
	CHECK(rtw_dig_bcn_loss_th(0, 25) == 5, "interval unknown");
	/* a share above 100 % is 100 % */
	CHECK(rtw_dig_bcn_loss_th(100, 1000) == rtw_dig_bcn_loss_th(100, 100), "share above 100");
	CHECK(rtw_dig_bcn_loss_th(100, 100) == 20, "100 TU, every beacon");
	/* long intervals: 4.9 beacons are due at 400 TU, a quarter of them is 2 */
	CHECK(rtw_dig_bcn_loss_th(400, 25) == 2, "400 TU");
	CHECK(rtw_dig_bcn_loss_th(200, 25) == 3, "200 TU");
	/* short intervals: the count grows with the beacons due */
	CHECK(rtw_dig_bcn_loss_th(50, 25) == 10, "50 TU");
	CHECK(rtw_dig_bcn_loss_th(20, 25) == 25, "20 TU");
	/* two beacons due: the last interval with a rule */
	CHECK(rtw_dig_bcn_loss_th(976, 25) == 1, "976 TU");
	CHECK(rtw_dig_bcn_loss_th(977, 25) == 0, "977 TU");
	CHECK(rtw_dig_bcn_loss_th(65535, 100) == 0, "longest interval");
	/* the counter the limit is compared with is 8 bits wide */
	CHECK(rtw_dig_bcn_loss_th(1, 100) == 255, "1 TU");
}

static void test_all(void)
{
	unsigned int bi;
	int pct;

	for (bi = 0; bi <= 65535; bi++) {
		unsigned int prev = 0;

		for (pct = -1; pct <= 101; pct++) {
			unsigned int th = rtw_dig_bcn_loss_th((u16)bi, pct);

			CHECK(th == want(bi, pct), "interval %u, share %d: %u, want %u", bi, pct, th, want(bi, pct));
			/* a larger share never lowers the limit */
			CHECK(th >= prev, "interval %u, share %d: %u after %u", bi, pct, th, prev);
			prev = th;
		}
	}
}

int main(void)
{
	test_fixed();
	test_all();
	printf("%lu checks, %lu failures\n", t_checks, t_failures);
	return t_failures != 0;
}
