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
typedef int sint;
typedef unsigned int uint;
typedef struct { int counter; } ATOMIC_T;
#define ATOMIC_READ(v) ((v)->counter)
#define ATOMIC_SET(v, i) ((v)->counter = (i))
struct registry_priv { u8 wifi_spec; };

/*
 * What rtw_ap_check_scan() walks: the scanned queue (a list under a lock
 * the test does not need), each entry's network and the time it was last
 * scanned, as include/osdep_service.h, include/rtw_mlme.h and
 * include/wlan_bssdef.h have them, cut to the fields the walk reads.
 */
typedef struct _list { struct _list *next, *prev; } _list;
typedef struct { _list queue; int lock; } _queue;
typedef int _irqL;
#define _enter_critical_bh(l, i) do { (void)(l); (void)(i); } while (0)
#define _exit_critical_bh(l, i) do { (void)(l); (void)(i); } while (0)
static inline _list *get_next(_list *l) { return l->next; }
static inline _list *get_list_head(_queue *q) { return &q->queue; }
static inline int rtw_end_of_queue_search(_list *head, _list *p) { return head == p; }
#define LIST_CONTAINOR(ptr, type, member) ((type *)((char *)(ptr) - __builtin_offsetof(type, member)))
typedef struct { u32 SsidLength; u8 Ssid[32]; } NDIS_802_11_SSID;
typedef struct {
	NDIS_802_11_SSID Ssid;
	struct { u32 DSConfig; } Configuration;
	u32 IELength;
	u8 IEs[64];
} WLAN_BSSID_EX;
struct wlan_network { _list list; systime last_scanned; WLAN_BSSID_EX network; };
#define SCANQUEUE_LIFETIME 20000 /* 20sec, unit:msec */
#define _BEACON_IE_OFFSET_ 12
#define _HT_CAPABILITY_IE_ 45
#define RTW_AUTO_SCAN_REASON_UNSPECIFIED 0
#define RTW_AUTO_SCAN_REASON_2040_BSS (1 << 0)
#define RTW_INFO(...) do { } while (0)

struct mlme_priv {
	ATOMIC_T olbc, olbc_ht;
	struct rtw_legacy_bss_hold legacy_bss_hold;
	_queue scanned_queue;
	/* the BSS's count of associated stations without HT (bss_cap_update_on_sta_join()) */
	int num_sta_no_ht;
};
typedef struct _adapter {
	struct registry_priv registrypriv;
	struct mlme_priv mlmepriv;
} _adapter;

static int op_updates, op_saw_olbc_ht, drv_scans;

static int rtw_ht_operation_update(_adapter *padapter)
{
	op_updates++;
	op_saw_olbc_ht = ATOMIC_READ(&padapter->mlmepriv.olbc_ht);
	return 1;
}

/* every entry is on a channel of the plan, in the band, with a valid SSID */
struct rf_ctl_t;
#define adapter_to_rfctl(a) ((struct rf_ctl_t *)(a))
static int rtw_rfctl_chset_has_ch(struct rf_ctl_t *rfctl, u32 ch) { (void)rfctl; (void)ch; return 1; }
static int rtw_mlme_band_check(_adapter *adapter, const u32 ch) { (void)adapter; (void)ch; return _TRUE; }
static u8 rtw_validate_ssid(NDIS_802_11_SSID *ssid) { return ssid->SsidLength > 0; }
static void rtw_drv_scan_by_self(_adapter *a, u8 reason) { (void)a; (void)reason; drv_scans++; }
static void rtw_scan_wait_completed(_adapter *a) { (void)a; }

/* the element of id index in the limit bytes at pbuf, as core/rtw_ieee80211.c finds it */
static u8 *rtw_get_ie(const u8 *pbuf, sint index, sint *len, sint limit)
{
	sint i = 0;

	*len = 0;
	while (i + 2 <= limit) {
		if (i + 2 + pbuf[i + 1] > limit)
			return NULL;
		if (pbuf[i] == index) {
			*len = pbuf[i + 1];
			return (u8 *)&pbuf[i];
		}
		i += 2 + pbuf[i + 1];
	}
	return NULL;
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

/* the scanned queue of the test: up to four entries, legacy (no HT capabilities) or HT */
static struct wlan_network nets[4];

static void scan_queue(_adapter *ad, int n, const int *legacy, const systime *scanned)
{
	_list *head = &ad->mlmepriv.scanned_queue.queue;
	int i;

	head->next = head->prev = head;
	for (i = 0; i < n; i++) {
		struct wlan_network *w = &nets[i];
		u8 *ie = w->network.IEs + _BEACON_IE_OFFSET_;

		memset(w, 0, sizeof(*w));
		w->last_scanned = scanned[i];
		w->network.Ssid.SsidLength = 3;
		memcpy(w->network.Ssid.Ssid, "nbr", 3);
		w->network.Configuration.DSConfig = 6;
		ie[0] = 1;	/* supported rates */
		ie[1] = 1;
		ie[2] = 0x82;
		w->network.IELength = _BEACON_IE_OFFSET_ + 3;
		if (!legacy[i]) {
			ie[3] = _HT_CAPABILITY_IE_;
			ie[4] = 26;
			w->network.IELength += 2 + 26;
		}
		w->list.prev = head->prev;
		w->list.next = head;
		head->prev->next = &w->list;
		head->prev = &w->list;
	}
}

/*
 * The count of associated stations without HT is the stations': the join
 * takes it and the leave gives it back (tools/ap-auth-test), and a check of
 * the scan results, which runs at each beacon update, leaves it alone, with
 * or without a legacy BSS in the results.
 */
static void test_no_ht_count_across_a_check(void)
{
	static const int legacy[2] = { 1, 0 };
	_adapter ad;
	struct mlme_priv *m = &ad.mlmepriv;
	systime s[2];

	memset(&ad, 0, sizeof(ad));
	rtw_legacy_bss_hold_clear(&m->legacy_bss_hold);
	now = 100000;
	m->num_sta_no_ht = 1;		/* one non-HT station associated */

	scan_queue(&ad, 0, legacy, s);
	rtw_ap_check_scan(&ad);
	CHECK(m->num_sta_no_ht == 1 && drv_scans == 0);

	s[0] = s[1] = now - ms(2000);
	scan_queue(&ad, 2, legacy, s);
	rtw_ap_check_scan(&ad);
	CHECK(m->num_sta_no_ht == 1);
	CHECK(ATOMIC_READ(&m->olbc) == _TRUE && ATOMIC_READ(&m->olbc_ht) == _TRUE);

	/* the walk counts a legacy entry and not an HT one, and not one past the 20 s admission */
	rtw_legacy_bss_hold_clear(&m->legacy_bss_hold);
	ATOMIC_SET(&m->olbc, _FALSE);
	ATOMIC_SET(&m->olbc_ht, _FALSE);
	s[0] = now - ms(SCANQUEUE_LIFETIME) - 1;
	scan_queue(&ad, 2, legacy, s);
	rtw_ap_check_scan(&ad);
	CHECK(ATOMIC_READ(&m->olbc) == _FALSE && ATOMIC_READ(&m->olbc_ht) == _FALSE);
	CHECK(m->num_sta_no_ht == 1);

	/* with wifi_spec an empty queue starts the driver's own scan, as before, and the count stays */
	ad.registrypriv.wifi_spec = 1;
	scan_queue(&ad, 0, legacy, s);
	rtw_ap_check_scan(&ad);
	CHECK(drv_scans == 1 && m->num_sta_no_ht == 1);
	drv_scans = 0;
}

int main(void)
{
	static const u32 ticks[] = { 1, 4, 10 };
	unsigned int i;

	test_hold();
	test_no_ht_count_across_a_check();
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
