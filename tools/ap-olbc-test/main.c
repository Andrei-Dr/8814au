// SPDX-License-Identifier: GPL-2.0
/*
 * User-space test of include/rtw_ap_olbc.h: how long a legacy BSS seen in
 * a scan keeps an AP's BSS from 40 MHz, on a clock the test drives.
 */
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef uint8_t u8;
typedef uint32_t u32;
typedef unsigned long systime;

/*
 * The driver's clock: jiffies, and the time passed since a reading in
 * milliseconds (jiffies_to_msecs() of the difference, so a u32 that wraps
 * as the kernel's does). tick_ms is how many milliseconds one tick is.
 */
static systime now;
static u32 tick_ms = 1;

static __attribute__((unused)) int rtw_time_after(systime a, systime b)
{
	return (long)(b - a) < 0;
}

static __attribute__((unused)) u32 rtw_get_passing_time_ms(systime start)
{
	return (u32)((now - start) * tick_ms);
}

#include "rtw_ap_olbc.h"

/*
 * What rtw_ap_legacy_bss_update() reads of the driver: the flags, the hold,
 * wifi_spec, and the HT operation mode worked out again (counted, with the
 * olbc_ht it saw).
 */
#define _TRUE 1
#define _FALSE 0
#define CONFIG_80211N_HT
typedef struct { int counter; } ATOMIC_T;
#define ATOMIC_READ(v) ((v)->counter)
#define ATOMIC_SET(v, i) ((v)->counter = (i))
struct registry_priv { u8 wifi_spec; };
struct mlme_priv {
	ATOMIC_T olbc, olbc_ht;
	struct rtw_legacy_bss_hold legacy_bss_hold;
};
typedef struct _adapter {
	struct registry_priv registrypriv;
	struct mlme_priv mlmepriv;
} _adapter;

static int op_updates, op_saw_olbc_ht;

static int rtw_ht_operation_update(_adapter *padapter)
{
	op_updates++;
	op_saw_olbc_ht = ATOMIC_READ(&padapter->mlmepriv.olbc_ht);
	return 1;
}

#include RTW_EXTRACT

static unsigned long t_checks, t_failures;

#define CHECK(cond) \
	do { \
		t_checks++; \
		if (!(cond)) { \
			t_failures++; \
			fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
		} \
	} while (0)

/* milliseconds as ticks of the driven clock */
static systime ms(u32 m)
{
	return m / tick_ms;
}

#define HOLD RTW_AP_LEGACY_BSS_HOLD_MS

/* one check: the walk's sightings (each an entry's last_scanned), then the answer */
static u8 check(struct rtw_legacy_bss_hold *h, int n, const systime *scanned)
{
	int i;

	for (i = 0; i < n; i++)
		rtw_legacy_bss_sighted(h, scanned[i]);
	return rtw_legacy_bss_held(h);
}

/* the cases the hold keeps through, from a start at t0 */
static void test_keep_through(systime t0)
{
	struct rtw_legacy_bss_hold h;
	systime s, t1;

	rtw_legacy_bss_hold_clear(&h);
	now = t0;
	CHECK(check(&h, 0, NULL) == 0);			/* nothing sighted: not held */

	/* a legacy BSS sighted at the start sets the flags, as before */
	s = now - ms(3000);
	CHECK(check(&h, 1, &s) == 1);

	/* a check inside the hold with no fresh entry keeps them */
	now = s + ms(HOLD) - 1;
	CHECK(check(&h, 0, NULL) == 1);

	/* a rescan that sees it again extends the hold */
	t1 = s + ms(HOLD / 2);
	CHECK(check(&h, 1, &t1) == 1);
	now = s + ms(HOLD) + ms(1000);
	CHECK(check(&h, 0, NULL) == 1);			/* past the first sighting's hold */
	now = t1 + ms(HOLD) - 1;
	CHECK(check(&h, 0, NULL) == 1);

	/* an older entry of the same walk does not take the newest back */
	CHECK(check(&h, 1, &s) == 1);
	now = t1 + ms(HOLD) - 1;
	CHECK(check(&h, 0, NULL) == 1);

	/* after the hold the next check lets go */
	now = t1 + ms(HOLD);
	CHECK(check(&h, 0, NULL) == 0);
	CHECK(h.seen == 0);

	/* and stays let go, even where the clock comes back to the old sighting */
	now = t1 + ms(HOLD) + ms(5000);
	CHECK(check(&h, 0, NULL) == 0);
	now = t1;
	CHECK(check(&h, 0, NULL) == 0);

	/* a new sighting holds again, from its own time */
	now = t1 + 2 * ms(HOLD);
	s = now - ms(100);
	CHECK(check(&h, 1, &s) == 1);
	now = s + ms(HOLD) - 1;
	CHECK(check(&h, 0, NULL) == 1);
	now = s + ms(HOLD);
	CHECK(check(&h, 0, NULL) == 0);
}

/* several entries in one walk: the newest of them holds */
static void test_newest_of_a_walk(void)
{
	struct rtw_legacy_bss_hold h;
	systime walk[3];

	rtw_legacy_bss_hold_clear(&h);
	now = 1000000;
	walk[0] = now - ms(19000);
	walk[1] = now - ms(100);
	walk[2] = now - ms(7000);
	CHECK(check(&h, 3, walk) == 1);
	CHECK(h.newest == walk[1]);
	now = walk[1] + ms(HOLD) - 1;
	CHECK(check(&h, 0, NULL) == 1);
	now = walk[1] + ms(HOLD);
	CHECK(check(&h, 0, NULL) == 0);
}

/* the AP starts again: what the last run sighted holds nothing */
static void test_clear(void)
{
	struct rtw_legacy_bss_hold h;
	systime s;

	memset(&h, 0xa5, sizeof(h));
	rtw_legacy_bss_hold_clear(&h);
	now = 42;
	CHECK(h.seen == 0 && check(&h, 0, NULL) == 0);
	s = now;
	CHECK(check(&h, 1, &s) == 1);
	rtw_legacy_bss_hold_clear(&h);
	CHECK(check(&h, 0, NULL) == 0);
}

/* one check of the driver: the walk's sightings, then the flags */
static void drv_check(_adapter *ad, int n, const systime *scanned)
{
	int i;

	for (i = 0; i < n; i++)
		rtw_legacy_bss_sighted(&ad->mlmepriv.legacy_bss_hold, scanned[i]);
	rtw_ap_legacy_bss_update(ad, n > 0);
}

/* the flags a check leaves: the hold's answer, and wifi_spec's own tracking */
static void test_flags(void)
{
	_adapter ad;
	struct mlme_priv *m = &ad.mlmepriv;
	systime s;
	int a, b;

	memset(&ad, 0, sizeof(ad));
	rtw_legacy_bss_hold_clear(&m->legacy_bss_hold);
	op_updates = 0;
	now = 100000;

	drv_check(&ad, 0, NULL);
	a = ATOMIC_READ(&m->olbc), b = ATOMIC_READ(&m->olbc_ht);
	CHECK(a == _FALSE && b == _FALSE && op_updates == 0);

	/* a legacy BSS sighted at the start sets both flags, as before */
	s = now - ms(2000);
	drv_check(&ad, 1, &s);
	CHECK(ATOMIC_READ(&m->olbc) == _TRUE && ATOMIC_READ(&m->olbc_ht) == _TRUE && op_updates == 0);

	/* a check inside the hold with no fresh entry keeps them */
	now = s + ms(HOLD) - 1;
	drv_check(&ad, 0, NULL);
	CHECK(ATOMIC_READ(&m->olbc) == _TRUE && ATOMIC_READ(&m->olbc_ht) == _TRUE && op_updates == 0);

	/* after the hold the next check lets both go, and the operation mode follows without them */
	now = s + ms(HOLD);
	drv_check(&ad, 0, NULL);
	CHECK(ATOMIC_READ(&m->olbc) == _FALSE && ATOMIC_READ(&m->olbc_ht) == _FALSE);
	CHECK(op_updates == 1 && op_saw_olbc_ht == _FALSE);
	drv_check(&ad, 0, NULL);
	CHECK(ATOMIC_READ(&m->olbc) == _FALSE && op_updates == 1);	/* let go once */

	/* a sighting holds again */
	s = now;
	drv_check(&ad, 1, &s);
	CHECK(ATOMIC_READ(&m->olbc) == _TRUE && ATOMIC_READ(&m->olbc_ht) == _TRUE && op_updates == 1);

	/*
	 * wifi_spec: the vendor's tracking. A sighting sets both flags; a check
	 * clears nothing, past the hold or not, whoever set them (its beacon
	 * handler, here by hand); the operation mode is left to its watchdog.
	 */
	memset(&ad, 0, sizeof(ad));
	ad.registrypriv.wifi_spec = 1;
	rtw_legacy_bss_hold_clear(&m->legacy_bss_hold);
	op_updates = 0;
	now = 100000;
	drv_check(&ad, 0, NULL);
	CHECK(ATOMIC_READ(&m->olbc) == _FALSE && ATOMIC_READ(&m->olbc_ht) == _FALSE);
	s = now;
	drv_check(&ad, 1, &s);
	CHECK(ATOMIC_READ(&m->olbc) == _TRUE && ATOMIC_READ(&m->olbc_ht) == _TRUE);
	now = s + 2 * ms(HOLD);
	drv_check(&ad, 0, NULL);
	CHECK(ATOMIC_READ(&m->olbc) == _TRUE && ATOMIC_READ(&m->olbc_ht) == _TRUE && op_updates == 0);
	ATOMIC_SET(&m->olbc, _FALSE);
	ATOMIC_SET(&m->olbc_ht, _FALSE);		/* the watchdog cleared them */
	drv_check(&ad, 0, NULL);
	CHECK(ATOMIC_READ(&m->olbc) == _FALSE && ATOMIC_READ(&m->olbc_ht) == _FALSE);
	ATOMIC_SET(&m->olbc, _TRUE);
	ATOMIC_SET(&m->olbc_ht, _TRUE);			/* a received beacon set them */
	drv_check(&ad, 0, NULL);
	CHECK(ATOMIC_READ(&m->olbc) == _TRUE && ATOMIC_READ(&m->olbc_ht) == _TRUE && op_updates == 0);
}

/* the hold is the factor times the interval, in milliseconds: 5 times 300 s */
static void test_hold(void)
{
	CHECK(RTW_AP_OBSS_TRANS_DELAY_FACTOR == 5U);
	CHECK(RTW_AP_OBSS_TRIGGER_SCAN_INTERVAL_S == 300U);
	CHECK(RTW_AP_LEGACY_BSS_HOLD_MS == 1500000U);
}

int main(void)
{
	static const u32 ticks[] = { 1, 4, 10 };
	unsigned int i;

	test_hold();
	for (i = 0; i < sizeof(ticks) / sizeof(ticks[0]); i++) {
		tick_ms = ticks[i];
		test_keep_through(5000);
		/* across the wrap of the clock */
		test_keep_through(ULONG_MAX - ms(HOLD / 4));
		test_newest_of_a_walk();
		test_clear();
		test_flags();
	}

	printf("ap-olbc-test: %lu checks, %lu failures\n", t_checks, t_failures);
	return t_failures ? 1 : 0;
}
