// SPDX-License-Identifier: GPL-2.0
/*
 * Saved IE tests: usage mlme_ie_test
 *
 * User space hands an interface the IEs to add to its beacons, probe
 * requests and responses, and association requests and responses (hostapd,
 * wpa_supplicant): cfg80211 operations and private ioctls replace them from
 * process context while the command thread and the receive path build frames
 * from them, and the command thread drops them. Each IE is a counted block
 * that is never written after it is published:
 *
 *   - rtw_mlme_set_ie() keeps its own copy of the caller's bytes, drops the
 *     IE when given none, and on an allocation failure drops it and fails;
 *     the block is allocated before the lock is taken and the old one let go
 *     after it is, freed with the size it was allocated with;
 *   - rtw_mlme_copy_ies() copies the IEs it is asked for, in id order, only
 *     when every one of them is set (none at all otherwise), and with no
 *     buffer only counts them;
 *   - rtw_mlme_get_ie() holds a block that a set or a drop then retires: it
 *     stays whole until rtw_mlme_put_ie(), and the last holder frees it;
 *   - an id past the table is refused.
 *
 * Then setters, copiers and holders run on several threads at once: every
 * copy and every held IE must be one whole set (an IE of n bytes is n bytes
 * of value n), and under ThreadSanitizer no access may race.
 */
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t u8;
typedef uint32_t u32;

#define _SUCCESS 1
#define _FAIL 0
#define BIT(x) (1U << (x))

typedef pthread_mutex_t _lock;
typedef int _irqL;
typedef int ATOMIC_T;

#define ATOMIC_SET(v, i) __atomic_store_n((v), (i), __ATOMIC_SEQ_CST)
#define ATOMIC_INC(v) __atomic_add_fetch((v), 1, __ATOMIC_SEQ_CST)
#define ATOMIC_DEC_RETURN(v) __atomic_sub_fetch((v), 1, __ATOMIC_SEQ_CST)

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

/* Each block carries its size ahead of it, so a free with another size is caught. */
static int fail_next_alloc;
static long live;

static void *rtw_malloc(u32 sz)
{
	u32 *p;

	if (held)
		die("a block is allocated under the lock");
	if (fail_next_alloc) {
		fail_next_alloc = 0;
		return NULL;
	}
	p = malloc(sizeof(u32) * 4 + sz);
	if (!p)
		die("out of memory");
	p[0] = sz;
	__atomic_add_fetch(&live, 1, __ATOMIC_SEQ_CST);
	return p + 4;
}

static void rtw_mfree(void *buf, u32 sz)
{
	u32 *p = (u32 *)buf - 4;

	if (held)
		die("a block is freed under the lock");
	if (p[0] != sz)
		die("a block is freed with another size than it was allocated with");
	__atomic_sub_fetch(&live, 1, __ATOMIC_SEQ_CST);
	free(p);
}

#define _rtw_memcpy(d, s, n) memcpy((d), (s), (n))

#include "mlme_ie_extract.h"

static void ie_of(u8 *buf, u32 len)
{
	memset(buf, (int)len, len);
}

/* on the heap at its exact size: an entry past the table is an ASan report */
static struct mlme_priv *new_mlme(void)
{
	struct mlme_priv *m = calloc(1, sizeof(*m));

	if (!m)
		die("out of memory");
	pthread_mutex_init(&m->ie_lock, NULL);
	return m;
}

static void drop_all(struct mlme_priv *m)
{
	u32 id;

	for (id = 0; id < RTW_MLME_IE_NUM; id++)
		rtw_mlme_set_ie(m, id, NULL, 0);
}

static int whole(const struct rtw_mlme_ie *b)
{
	u32 k;

	for (k = 0; k < b->len; k++)
		if (b->data[k] != (u8)b->len)
			return 0;
	return 1;
}

static void test_set_copy_drop(void)
{
	struct mlme_priv *m = new_mlme();
	u8 ie[300], out[1024];
	u32 n, id;

	for (id = 0; id < RTW_MLME_IE_NUM; id++)
		if (rtw_mlme_copy_ies(m, BIT(id), out) != 0)
			FAIL("IE %u copied before it is set", id);

	ie_of(ie, 7);
	if (rtw_mlme_set_ie(m, RTW_MLME_IE_WPS_PROBE_REQ, ie, 7) != _SUCCESS)
		FAIL("a WPS IE is not set");
	ie[0] = 0;	/* the IE kept is a copy */
	memset(out, 0xee, sizeof(out));
	n = rtw_mlme_copy_ies(m, BIT(RTW_MLME_IE_WPS_PROBE_REQ), out);
	ie_of(ie, 7);
	if (n != 7 || memcmp(out, ie, 7) || out[7] != 0xee)
		FAIL("the WPS IE copies %u bytes, not its own 7", n);
	if (rtw_mlme_copy_ies(m, BIT(RTW_MLME_IE_WPS_PROBE_REQ), NULL) != 7)
		FAIL("a count of the WPS IE is not its length");
	if (rtw_mlme_copy_ies(m, BIT(RTW_MLME_IE_P2P_PROBE_REQ), out) != 0)
		FAIL("a P2P IE is copied that is not set");

	/* WPS and P2P together: both or neither */
	memset(out, 0xee, sizeof(out));
	if (rtw_mlme_copy_ies(m, BIT(RTW_MLME_IE_WPS_PROBE_REQ) | BIT(RTW_MLME_IE_P2P_PROBE_REQ), out) != 0 || out[0] != 0xee)
		FAIL("WPS is copied for WPS and P2P while P2P is not set");
	ie_of(ie, 9);
	rtw_mlme_set_ie(m, RTW_MLME_IE_P2P_PROBE_REQ, ie, 9);
	ie_of(ie, 5);
	rtw_mlme_set_ie(m, RTW_MLME_IE_WFD_ASSOC_REQ, ie, 5);
	n = rtw_mlme_copy_ies(m, BIT(RTW_MLME_IE_WFD_ASSOC_REQ) | BIT(RTW_MLME_IE_P2P_PROBE_REQ) | BIT(RTW_MLME_IE_WPS_PROBE_REQ), out);
	if (n != 21 || out[0] != 7 || out[6] != 7 || out[7] != 9 || out[15] != 9 || out[16] != 5 || out[20] != 5)
		FAIL("WPS, P2P, WFD are not copied whole in id order (%u bytes)", n);
	n = rtw_mlme_copy_ies(m, BIT(RTW_MLME_IE_WFD_ASSOC_REQ), out);
	if (n != 5 || out[0] != 5 || out[4] != 5)
		FAIL("the last id alone copies %u bytes", n);

	/* a replacement frees the old IE */
	if (live != 3)
		FAIL("%ld blocks live for three IEs", live);
	ie_of(ie, 200);
	rtw_mlme_set_ie(m, RTW_MLME_IE_WPS_PROBE_REQ, ie, 200);
	if (live != 3)
		FAIL("%ld blocks live after a replacement of one of three IEs", live);
	n = rtw_mlme_copy_ies(m, BIT(RTW_MLME_IE_WPS_PROBE_REQ), out);
	if (n != 200 || out[199] != 200)
		FAIL("the replaced WPS IE copies %u bytes", n);

	/* a drop */
	if (rtw_mlme_set_ie(m, RTW_MLME_IE_P2P_PROBE_REQ, NULL, 0) != _SUCCESS)
		FAIL("a drop fails");
	if (rtw_mlme_copy_ies(m, BIT(RTW_MLME_IE_P2P_PROBE_REQ), out) != 0 || live != 2)
		FAIL("a dropped P2P IE is still there (%ld live)", live);
	rtw_mlme_set_ie(m, RTW_MLME_IE_WFD_ASSOC_REQ, ie, 0);
	if (rtw_mlme_copy_ies(m, BIT(RTW_MLME_IE_WFD_ASSOC_REQ), out) != 0 || live != 1)
		FAIL("an IE of no bytes does not drop the IE (%ld live)", live);

	/* an allocation failure drops the IE and fails */
	fail_next_alloc = 1;
	if (rtw_mlme_set_ie(m, RTW_MLME_IE_WPS_PROBE_REQ, ie, 50) != _FAIL)
		FAIL("an allocation failure does not fail the set");
	if (rtw_mlme_copy_ies(m, BIT(RTW_MLME_IE_WPS_PROBE_REQ), out) != 0 || live != 0)
		FAIL("an allocation failure keeps the old WPS IE (%ld live)", live);

	/* what names no IE */
	ie_of(ie, 4);
	if (rtw_mlme_set_ie(m, RTW_MLME_IE_NUM, ie, 4) != _FAIL || live != 0)
		FAIL("a set of an id past the table is taken");
	if (rtw_mlme_get_ie(m, RTW_MLME_IE_NUM) != NULL)
		FAIL("an id past the table is held");
	rtw_mlme_set_ie(m, RTW_MLME_IE_WPS_PROBE_REQ, ie, 4);
	if (rtw_mlme_copy_ies(m, 0, out) != 0)
		FAIL("a copy of no IE copies something");
	if (rtw_mlme_copy_ies(m, BIT(RTW_MLME_IE_WPS_PROBE_REQ) | BIT(RTW_MLME_IE_NUM), out) != 0)
		FAIL("a copy that names an IE there is not copies something");
	if (rtw_mlme_copy_ies(m, RTW_MLME_IE_ALL, NULL) != 0)
		FAIL("all IEs are counted while one is set");
	for (id = 0; id < RTW_MLME_IE_NUM; id++)
		rtw_mlme_set_ie(m, id, ie, 4);
	if (rtw_mlme_copy_ies(m, RTW_MLME_IE_ALL, NULL) != 4 * RTW_MLME_IE_NUM)
		FAIL("all IEs set do not count %u bytes", 4 * RTW_MLME_IE_NUM);
	drop_all(m);
	if (live != 0)
		FAIL("%ld blocks live after every IE is dropped", live);
	free(m);
}

/*
 * rtw_mlme_copy_ies_room(): the IEs are copied only when all of them fit in
 * the room given; when they do not, nothing is written (the destination is
 * a heap block of exactly the room, so a byte past it trips the sanitizer),
 * 0 is returned and *no_room is set. An IE that is not set is no lack of
 * room. A count with no destination is not limited by the room.
 */
static void test_copy_room(void)
{
	struct mlme_priv *m = new_mlme();
	u8 ie[16];
	u32 room, n;
	u32 ids = BIT(RTW_MLME_IE_WPS_ASSOC_RESP) | BIT(RTW_MLME_IE_P2P_ASSOC_RESP);

	ie_of(ie, 7);
	rtw_mlme_set_ie(m, RTW_MLME_IE_WPS_ASSOC_RESP, ie, 7);
	ie_of(ie, 9);
	rtw_mlme_set_ie(m, RTW_MLME_IE_P2P_ASSOC_RESP, ie, 9);

	for (room = 0; room <= 20; room++) {
		bool no_room = false;
		u8 *out = malloc(room ? room : 1);

		if (!out)
			abort();
		memset(out, 0xee, room);
		n = rtw_mlme_copy_ies_room(m, ids, out, room, &no_room);
		if (room >= 16) {
			if (n != 16 || no_room || out[0] != 7 || out[6] != 7 || out[7] != 9 || out[15] != 9)
				FAIL("room %u: both IEs are not copied whole (%u bytes, no_room %d)", room, n, no_room);
		} else {
			u32 k;

			if (n != 0 || !no_room)
				FAIL("room %u: %u bytes copied or no_room not set (%d) for IEs of 16", room, n, no_room);
			for (k = 0; k < room; k++)
				if (out[k] != 0xee)
					FAIL("room %u: a byte was written though the IEs do not fit", room);
		}
		/* one alone, as a later, smaller block of the caller */
		no_room = false;
		n = rtw_mlme_copy_ies_room(m, BIT(RTW_MLME_IE_WPS_ASSOC_RESP), out, room, &no_room);
		if ((room >= 7) != (n == 7) || no_room == (room >= 7))
			FAIL("room %u: the 7-byte IE gives %u bytes, no_room %d", room, n, no_room);
		/* no flag asked for: the same result */
		if (rtw_mlme_copy_ies_room(m, ids, out, room, NULL) != (room >= 16 ? 16u : 0u))
			FAIL("room %u: without a flag the copy differs", room);
		free(out);
	}

	/* not set: no lack of room; a count is not limited */
	{
		bool no_room = false;
		u8 out[4];

		if (rtw_mlme_copy_ies_room(m, BIT(RTW_MLME_IE_WFD_ASSOC_RESP), out, 0, &no_room) != 0 || no_room)
			FAIL("an IE that is not set is a lack of room");
		if (rtw_mlme_copy_ies_room(m, ids, NULL, 0, &no_room) != 16 || no_room)
			FAIL("a count of the IEs is limited by the room");
		if (rtw_mlme_copy_ies(m, ids, NULL) != 16)
			FAIL("the plain count differs");
	}
	drop_all(m);
	free(m);
}

static void test_hold(void)
{
	struct mlme_priv *m = new_mlme();
	struct rtw_mlme_ie *a, *b;
	u8 ie[64];

	if (rtw_mlme_get_ie(m, RTW_MLME_IE_WPS_BEACON) != NULL)
		FAIL("an IE not set is held");
	rtw_mlme_put_ie(NULL);

	ie_of(ie, 30);
	rtw_mlme_set_ie(m, RTW_MLME_IE_WPS_BEACON, ie, 30);
	a = rtw_mlme_get_ie(m, RTW_MLME_IE_WPS_BEACON);
	b = rtw_mlme_get_ie(m, RTW_MLME_IE_WPS_BEACON);
	if (!a || a != b || a->len != 30 || !whole(a))
		FAIL("the held WPS beacon IE is not the 30 bytes set");
	ie_of(ie, 12);
	rtw_mlme_set_ie(m, RTW_MLME_IE_WPS_BEACON, ie, 12);
	if (!a || a->len != 30 || !whole(a) || live != 2)
		FAIL("a replacement does not leave the held IE whole (%ld live)", live);
	rtw_mlme_put_ie(b);
	if (!a || a->len != 30 || !whole(a) || live != 2)
		FAIL("a holder's put frees the IE another one holds (%ld live)", live);
	rtw_mlme_put_ie(a);
	if (live != 1)
		FAIL("the last put of a retired IE does not free it (%ld live)", live);

	a = rtw_mlme_get_ie(m, RTW_MLME_IE_WPS_BEACON);
	rtw_mlme_set_ie(m, RTW_MLME_IE_WPS_BEACON, NULL, 0);
	if (!a || a->len != 12 || !whole(a) || live != 1)
		FAIL("a drop does not leave the held IE whole (%ld live)", live);
	rtw_mlme_put_ie(a);
	if (live != 0)
		FAIL("the last put of a dropped IE does not free it (%ld live)", live);
	free(m);
}

/* Several setters, copiers and holders at once. */
#define ROUNDS 20000
#define IDS 4
static struct mlme_priv *shared;
static int torn;

static void *setter(void *arg)
{
	unsigned seed = (unsigned)(uintptr_t)arg;
	u8 ie[255];
	int r;

	for (r = 0; r < ROUNDS; r++) {
		u32 id = rand_r(&seed) % IDS;
		u32 len = rand_r(&seed) % 8 ? 1 + rand_r(&seed) % 255 : 0;

		ie_of(ie, len);
		rtw_mlme_set_ie(shared, id, len ? ie : NULL, len);
	}
	return NULL;
}

static void *copier(void *arg)
{
	unsigned seed = (unsigned)(uintptr_t)arg;
	u8 out[IDS * 255];
	int r;

	for (r = 0; r < ROUNDS; r++) {
		u32 ids = 1 + rand_r(&seed) % (BIT(IDS) - 1), n, off = 0, id;

		n = rtw_mlme_copy_ies(shared, ids, out);
		if (!n)
			continue;
		for (id = 0; id < IDS; id++) {
			u32 l, k;

			if (!(ids & BIT(id)))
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

static void *holder(void *arg)
{
	unsigned seed = (unsigned)(uintptr_t)arg;
	int r;

	for (r = 0; r < ROUNDS; r++) {
		struct rtw_mlme_ie *b = rtw_mlme_get_ie(shared, rand_r(&seed) % IDS);

		if (b && !whole(b))
			__atomic_fetch_add(&torn, 1, __ATOMIC_RELAXED);
		rtw_mlme_put_ie(b);
	}
	return NULL;
}

static void test_concurrent(void)
{
	void *(*role[6])(void *) = { setter, copier, holder, setter, copier, holder };
	pthread_t t[6];
	int i;

	shared = new_mlme();
	for (i = 0; i < 6; i++)
		pthread_create(&t[i], NULL, role[i], (void *)(uintptr_t)(i + 1));
	for (i = 0; i < 6; i++)
		pthread_join(t[i], NULL);
	if (torn)
		FAIL("%d copies or held IEs are not one whole set", torn);
	drop_all(shared);
	if (live != 0)
		FAIL("%ld blocks live after the threads drop every IE", live);
	free(shared);
}

int main(void)
{
	test_set_copy_drop();
	test_copy_room();
	test_hold();
	test_concurrent();
	if (failures) {
		printf("mlme_ie_test: %d failures\n", failures);
		return 1;
	}
	printf("mlme_ie_test: set, drop, copy, hold and 6 threads at once: 0 failures\n");
	return 0;
}
