// SPDX-License-Identifier: GPL-2.0
/*
 * Probe request IE tests: usage probe_req_ie_test
 *
 * User space hands an interface the WPS, P2P and WFD IEs to add to its probe
 * requests: a scan request or a private ioctl replaces them from process
 * context, the command thread drops them (survey done, a disconnect) and
 * copies them into every probe request it builds. Each IE is replaced or
 * dropped only by rtw_mlme_set_probe_req_ie() and read only by
 * rtw_mlme_copy_probe_req_ies(), both under probe_req_ie_lock:
 *
 *   - a set keeps its own copy of the caller's bytes; a drop (no bytes)
 *     frees it; an allocation failure drops the IE and fails;
 *   - a copy takes the IEs it is asked for, in WPS, P2P, WFD order, only
 *     when every one of them is set (none at all otherwise), and with no
 *     buffer only counts them;
 *   - the buffer is allocated before the lock is taken and the old one freed
 *     after it is let go, with the length it was allocated with.
 *
 * Then setters and readers run on several threads at once: every copy must
 * be one whole set of each IE (an IE of n bytes is n bytes of value n), and
 * under ThreadSanitizer no access to the IEs may race.
 */
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t u8;
typedef uint32_t u32;

#define _SUCCESS 1
#define _FAIL 0
#define BIT(x) (1U << (x))
#define CONFIG_AP_MODE
#define CONFIG_NATIVEAP_MLME
#define CONFIG_WFD
#define CONFIG_IOCTL_CFG80211

typedef pthread_mutex_t _lock;
typedef int _irqL;

static __thread int held;
static int failures;

#define FAIL(...) do { printf("FAIL: " __VA_ARGS__); printf("\n"); failures++; } while (0)

static void die(const char *why)
{
	printf("FAIL: %s\n", why);
	exit(1);
}

static void _enter_critical_bh(_lock *l, _irqL *irql)
{
	pthread_mutex_lock(l);
	held++;
}

static void _exit_critical_bh(_lock *l, _irqL *irql)
{
	if (held != 1)
		die("the lock is let go that is not held");
	held--;
	pthread_mutex_unlock(l);
}

/* Each block carries its size ahead of it, so a free with another length is caught. */
static int fail_next_alloc;
static long live;
static pthread_mutex_t live_lock = PTHREAD_MUTEX_INITIALIZER;

static void *rtw_malloc(u32 sz)
{
	u32 *p;

	if (held)
		die("a buffer is allocated under the lock");
	if (fail_next_alloc) {
		fail_next_alloc = 0;
		return NULL;
	}
	p = malloc(sizeof(u32) * 4 + sz);
	if (!p)
		die("out of memory");
	p[0] = sz;
	pthread_mutex_lock(&live_lock);
	live++;
	pthread_mutex_unlock(&live_lock);
	return p + 4;
}

static void rtw_mfree(void *buf, u32 sz)
{
	u32 *p = (u32 *)buf - 4;

	if (held)
		die("a buffer is freed under the lock");
	if (p[0] != sz)
		die("a buffer is freed with another length than it was allocated with");
	pthread_mutex_lock(&live_lock);
	live--;
	pthread_mutex_unlock(&live_lock);
	free(p);
}

#define _rtw_memcpy(d, s, n) memcpy((d), (s), (n))

struct mlme_priv {
	_lock probe_req_ie_lock;
	u8 *wps_probe_req_ie;
	u32 wps_probe_req_ie_len;
	u8 *p2p_probe_req_ie;
	u32 p2p_probe_req_ie_len;
	u8 *wfd_probe_req_ie;
	u32 wfd_probe_req_ie_len;
};

#include "probe_req_ie_extract.h"

static const u32 ids[3] = { RTW_PROBE_REQ_IE_WPS, RTW_PROBE_REQ_IE_P2P, RTW_PROBE_REQ_IE_WFD };

static void ie_of(u8 *buf, u32 len)
{
	memset(buf, (int)len, len);
}

static void init(struct mlme_priv *m)
{
	memset(m, 0, sizeof(*m));
	pthread_mutex_init(&m->probe_req_ie_lock, NULL);
}

static void drop_all(struct mlme_priv *m)
{
	int i;

	for (i = 0; i < 3; i++)
		rtw_mlme_set_probe_req_ie(m, ids[i], NULL, 0);
}

static void test_set_copy_drop(void)
{
	struct mlme_priv m;
	u8 ie[300], out[1024];
	u32 n;
	int i;

	init(&m);
	for (i = 0; i < 3; i++) {
		if (rtw_mlme_copy_probe_req_ies(&m, ids[i], out) != 0)
			FAIL("IE %d copied before it is set", i);
	}

	ie_of(ie, 7);
	if (rtw_mlme_set_probe_req_ie(&m, RTW_PROBE_REQ_IE_WPS, ie, 7) != _SUCCESS)
		FAIL("a WPS IE is not set");
	ie[0] = 0;	/* the IE kept is a copy */
	memset(out, 0xee, sizeof(out));
	n = rtw_mlme_copy_probe_req_ies(&m, RTW_PROBE_REQ_IE_WPS, out);
	ie_of(ie, 7);
	if (n != 7 || memcmp(out, ie, 7) || out[7] != 0xee)
		FAIL("the WPS IE copies %u bytes, not its own 7", n);
	if (rtw_mlme_copy_probe_req_ies(&m, RTW_PROBE_REQ_IE_WPS, NULL) != 7)
		FAIL("a count of the WPS IE is not its length");
	if (rtw_mlme_copy_probe_req_ies(&m, RTW_PROBE_REQ_IE_P2P, out) != 0)
		FAIL("a P2P IE is copied that is not set");

	/* WPS and P2P together: both or neither */
	memset(out, 0xee, sizeof(out));
	if (rtw_mlme_copy_probe_req_ies(&m, RTW_PROBE_REQ_IE_WPS | RTW_PROBE_REQ_IE_P2P, out) != 0 || out[0] != 0xee)
		FAIL("WPS is copied for WPS and P2P while P2P is not set");
	ie_of(ie, 9);
	rtw_mlme_set_probe_req_ie(&m, RTW_PROBE_REQ_IE_P2P, ie, 9);
	ie_of(ie, 5);
	rtw_mlme_set_probe_req_ie(&m, RTW_PROBE_REQ_IE_WFD, ie, 5);
	n = rtw_mlme_copy_probe_req_ies(&m, RTW_PROBE_REQ_IE_WFD | RTW_PROBE_REQ_IE_P2P | RTW_PROBE_REQ_IE_WPS, out);
	if (n != 21 || out[0] != 7 || out[6] != 7 || out[7] != 9 || out[15] != 9 || out[16] != 5 || out[20] != 5)
		FAIL("WPS, P2P, WFD are not copied whole in that order (%u bytes)", n);
	n = rtw_mlme_copy_probe_req_ies(&m, RTW_PROBE_REQ_IE_WFD, out);
	if (n != 5 || out[0] != 5 || out[4] != 5)
		FAIL("the WFD IE alone copies %u bytes", n);

	/* a replacement frees the old IE */
	if (live != 3)
		FAIL("%ld buffers live for three IEs", live);
	ie_of(ie, 200);
	rtw_mlme_set_probe_req_ie(&m, RTW_PROBE_REQ_IE_WPS, ie, 200);
	if (live != 3)
		FAIL("%ld buffers live after a replacement of one of three IEs", live);
	n = rtw_mlme_copy_probe_req_ies(&m, RTW_PROBE_REQ_IE_WPS, out);
	if (n != 200 || out[199] != 200)
		FAIL("the replaced WPS IE copies %u bytes", n);

	/* a drop */
	if (rtw_mlme_set_probe_req_ie(&m, RTW_PROBE_REQ_IE_P2P, NULL, 0) != _SUCCESS)
		FAIL("a drop fails");
	if (rtw_mlme_copy_probe_req_ies(&m, RTW_PROBE_REQ_IE_P2P, out) != 0 || live != 2)
		FAIL("a dropped P2P IE is still there (%ld live)", live);
	rtw_mlme_set_probe_req_ie(&m, RTW_PROBE_REQ_IE_WFD, ie, 0);
	if (rtw_mlme_copy_probe_req_ies(&m, RTW_PROBE_REQ_IE_WFD, out) != 0 || live != 1)
		FAIL("an IE of no bytes does not drop the WFD IE (%ld live)", live);

	/* an allocation failure drops the IE and fails */
	fail_next_alloc = 1;
	if (rtw_mlme_set_probe_req_ie(&m, RTW_PROBE_REQ_IE_WPS, ie, 50) != _FAIL)
		FAIL("an allocation failure does not fail the set");
	if (rtw_mlme_copy_probe_req_ies(&m, RTW_PROBE_REQ_IE_WPS, out) != 0 || live != 0)
		FAIL("an allocation failure keeps the old WPS IE (%ld live)", live);

	/* what names no IE, or more than one for a set */
	ie_of(ie, 4);
	if (rtw_mlme_set_probe_req_ie(&m, RTW_PROBE_REQ_IE_WPS | RTW_PROBE_REQ_IE_P2P, ie, 4) != _FAIL || live != 0)
		FAIL("a set of two IEs at once is taken");
	if (rtw_mlme_set_probe_req_ie(&m, 0, ie, 4) != _FAIL || live != 0)
		FAIL("a set that names no IE is taken");
	rtw_mlme_set_probe_req_ie(&m, RTW_PROBE_REQ_IE_WPS, ie, 4);
	if (rtw_mlme_copy_probe_req_ies(&m, 0, out) != 0)
		FAIL("a copy of no IE copies something");
	if (rtw_mlme_copy_probe_req_ies(&m, RTW_PROBE_REQ_IE_WPS | BIT(31), out) != 0)
		FAIL("a copy that names an IE there is not copies something");
	drop_all(&m);
	if (live != 0)
		FAIL("%ld buffers live after every IE is dropped", live);
}

/* Several setters and readers at once. */
#define ROUNDS 20000
static struct mlme_priv shared;

static void *setter(void *arg)
{
	unsigned seed = (unsigned)(uintptr_t)arg;
	u8 ie[255];
	int r;

	for (r = 0; r < ROUNDS; r++) {
		u32 id = ids[rand_r(&seed) % 3];
		u32 len = rand_r(&seed) % 8 ? 1 + rand_r(&seed) % 255 : 0;

		ie_of(ie, len);
		rtw_mlme_set_probe_req_ie(&shared, id, len ? ie : NULL, len);
	}
	return NULL;
}

static int torn;

static void *reader(void *arg)
{
	unsigned seed = (unsigned)(uintptr_t)arg;
	u8 out[3 * 255];
	int r, i;

	for (r = 0; r < ROUNDS; r++) {
		u32 which = 1 + rand_r(&seed) % 7, n, off = 0;

		n = rtw_mlme_copy_probe_req_ies(&shared, which, out);
		if (!n)
			continue;
		for (i = 0; i < 3; i++) {
			u32 l, k;

			if (!(which & ids[i]))
				continue;
			l = out[off];
			for (k = 0; k < l; k++) {
				if (off + k >= n || out[off + k] != l) {
					__atomic_fetch_add(&torn, 1, __ATOMIC_RELAXED);
					return NULL;
				}
			}
			off += l;
		}
		if (off != n)
			__atomic_fetch_add(&torn, 1, __ATOMIC_RELAXED);
	}
	return NULL;
}

static void test_concurrent(void)
{
	pthread_t t[6];
	int i;

	init(&shared);
	for (i = 0; i < 6; i++)
		pthread_create(&t[i], NULL, i % 2 ? reader : setter, (void *)(uintptr_t)(i + 1));
	for (i = 0; i < 6; i++)
		pthread_join(t[i], NULL);
	if (torn)
		FAIL("%d copies are not one whole set of each IE", torn);
	drop_all(&shared);
	if (live != 0)
		FAIL("%ld buffers live after the threads drop every IE", live);
}

int main(void)
{
	test_set_copy_drop();
	test_concurrent();
	if (failures) {
		printf("probe_req_ie_test: %d failures\n", failures);
		return 1;
	}
	printf("probe_req_ie_test: set, drop, copy and %d threads at once: 0 failures\n", 6);
	return 0;
}
