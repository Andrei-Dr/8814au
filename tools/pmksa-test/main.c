// SPDX-License-Identifier: GPL-2.0
/*
 * Tests of include/rtw_pmksa.h: where the PMKSA cache keeps a PMKID, which
 * entry a new BSSID takes, what a removal and a flush leave. See the Makefile.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;

#include "rtw_pmksa.h"

static unsigned long t_checks, t_failures;

#define CHECK(cond) \
	do { \
		t_checks++; \
		if (!(cond)) { \
			t_failures++; \
			if (t_failures <= 20) \
				fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
		} \
	} while (0)

#define N NUM_PMKID_CACHE
#define BEHIND 0xa5

/*
 * The cache as the driver's state has it: the entries, the clock right
 * behind them, and more state behind that. A write past the last entry lands
 * in the clock and in what follows, inside the same object, where no
 * sanitizer sees it: the tests look at those bytes themselves.
 */
struct cache {
	RT_PMKID_LIST list[N];
	u32 clock;
	u8 behind[4 * sizeof(RT_PMKID_LIST)];
};

static void cache_init(struct cache *c)
{
	memset(c, 0, sizeof(*c));
	memset(c->behind, BEHIND, sizeof(c->behind));
}

static int behind_intact(const struct cache *c)
{
	size_t i;

	for (i = 0; i < sizeof(c->behind); i++)
		if (c->behind[i] != BEHIND)
			return 0;
	return 1;
}

static void bssid_of(u8 *bssid, unsigned int n)
{
	bssid[0] = 0x02;
	bssid[1] = 0x00;
	bssid[2] = 0x5e;
	bssid[3] = 0x10;
	bssid[4] = (u8)(n >> 8);
	bssid[5] = (u8)n;
}

static void pmkid_of(u8 *pmkid, unsigned int n)
{
	unsigned int i;

	for (i = 0; i < 16; i++)
		pmkid[i] = (u8)(n * 31 + i * 7 + 1);
}

static void store(struct cache *c, unsigned int bssid_n, unsigned int pmkid_n)
{
	u8 bssid[6], pmkid[16];

	bssid_of(bssid, bssid_n);
	pmkid_of(pmkid, pmkid_n);
	rtw_pmksa_store(c->list, &c->clock, bssid, pmkid);
}

static int remove_bssid(struct cache *c, unsigned int bssid_n)
{
	u8 bssid[6];

	bssid_of(bssid, bssid_n);
	return rtw_pmksa_remove(c->list, bssid);
}

static int find_bssid(const struct cache *c, unsigned int bssid_n)
{
	u8 bssid[6];

	bssid_of(bssid, bssid_n);
	return rtw_pmksa_find(c->list, bssid);
}

/* entry i holds this BSSID with this PMKID, in use */
static int entry_is(const struct cache *c, unsigned int i, unsigned int bssid_n, unsigned int pmkid_n)
{
	u8 bssid[6], pmkid[16];

	bssid_of(bssid, bssid_n);
	pmkid_of(pmkid, pmkid_n);
	return c->list[i].bUsed == 1 && !memcmp(c->list[i].Bssid, bssid, 6)
	       && !memcmp(c->list[i].PMKID, pmkid, 16);
}

static int entry_zero(const struct cache *c, unsigned int i)
{
	static const RT_PMKID_LIST zero;

	return !memcmp(&c->list[i], &zero, sizeof(zero));
}

static int holds(const struct cache *c, unsigned int bssid_n, unsigned int pmkid_n)
{
	unsigned int i;

	for (i = 0; i < N; i++)
		if (entry_is(c, i, bssid_n, pmkid_n))
			return 1;
	return 0;
}

static void fill(struct cache *c)
{
	unsigned int i;

	for (i = 0; i < N; i++)
		store(c, 100 + i, i);
}

static void test_fill(void)
{
	struct cache c;
	unsigned int i;

	/* new BSSIDs take the free entries in order */
	cache_init(&c);
	for (i = 0; i < N; i++) {
		store(&c, 100 + i, i);
		CHECK(entry_is(&c, i, 100 + i, i));
		CHECK(find_bssid(&c, 100 + i) == (int)i);
		CHECK(c.clock == i + 1);
	}
	CHECK(behind_intact(&c));

	/* the cache is full: a new BSSID replaces the one stored longest ago, then the next */
	store(&c, 200, 50);
	CHECK(entry_is(&c, 0, 200, 50));
	store(&c, 201, 51);
	CHECK(entry_is(&c, 1, 201, 51));
	for (i = 2; i < N; i++)
		CHECK(entry_is(&c, i, 100 + i, i));
	CHECK(find_bssid(&c, 100) == -1 && find_bssid(&c, 101) == -1);
	CHECK(behind_intact(&c));
}

static void test_rewrite(void)
{
	struct cache c;
	unsigned int i;

	/* a BSSID the cache has keeps its entry and gets the new PMKID */
	cache_init(&c);
	for (i = 0; i < 8; i++)
		store(&c, 100 + i, i);
	store(&c, 103, 77);
	CHECK(entry_is(&c, 3, 103, 77));
	for (i = 0; i < 8; i++)
		if (i != 3)
			CHECK(entry_is(&c, i, 100 + i, i));
	for (i = 8; i < N; i++)
		CHECK(entry_zero(&c, i));
	/* a new BSSID takes the first free entry, not one behind the rewrite */
	store(&c, 300, 9);
	CHECK(entry_is(&c, 8, 300, 9));
	CHECK(behind_intact(&c));

	/* a PMKSA stored again is the newest: a full cache gives up the next oldest */
	cache_init(&c);
	fill(&c);
	store(&c, 100, 60);
	store(&c, 400, 61);
	CHECK(entry_is(&c, 0, 100, 60));
	CHECK(entry_is(&c, 1, 400, 61));
	store(&c, 100 + N - 1, 62);
	store(&c, 401, 63);
	CHECK(entry_is(&c, 2, 401, 63));
	CHECK(entry_is(&c, N - 1, 100 + N - 1, 62));
	CHECK(behind_intact(&c));
}

/* no entry in use is given up while the cache has a free one */
static void test_no_live_eviction(void)
{
	struct cache c;

	/* a rewrite, then a new BSSID: all three kept */
	cache_init(&c);
	store(&c, 1, 1);
	store(&c, 2, 2);
	store(&c, 1, 3);
	store(&c, 3, 4);
	CHECK(holds(&c, 1, 3) && holds(&c, 2, 2) && holds(&c, 3, 4));

	/* a removed entry is taken again before any entry in use */
	cache_init(&c);
	store(&c, 1, 1);
	store(&c, 2, 2);
	store(&c, 3, 3);
	store(&c, 1, 4);
	CHECK(remove_bssid(&c, 3) == 2);
	store(&c, 4, 5);
	CHECK(holds(&c, 1, 4) && holds(&c, 2, 2) && holds(&c, 4, 5));
	CHECK(entry_is(&c, 2, 4, 5));
}

static void test_remove(void)
{
	static const u8 zero[6];
	struct cache c;
	unsigned int i;

	/* an empty cache has no entry for any BSSID, the zero one included */
	cache_init(&c);
	CHECK(rtw_pmksa_find(c.list, zero) == -1);
	CHECK(rtw_pmksa_remove(c.list, zero) == -1);
	CHECK(remove_bssid(&c, 5) == -1);

	/* a removal zeroes its entry; the free entries are taken in order, then the oldest */
	fill(&c);
	CHECK(remove_bssid(&c, 100 + 9) == 9);
	CHECK(remove_bssid(&c, 100 + 5) == 5);
	CHECK(entry_zero(&c, 9) && entry_zero(&c, 5));
	CHECK(remove_bssid(&c, 100 + 5) == -1);
	CHECK(find_bssid(&c, 100 + 5) == -1);
	CHECK(rtw_pmksa_find(c.list, zero) == -1);
	store(&c, 500, 1);
	CHECK(entry_is(&c, 5, 500, 1));
	store(&c, 501, 2);
	CHECK(entry_is(&c, 9, 501, 2));
	store(&c, 502, 3);
	CHECK(entry_is(&c, 0, 502, 3));
	for (i = 1; i < N; i++)
		if (i != 5 && i != 9)
			CHECK(entry_is(&c, i, 100 + i, i));
	CHECK(behind_intact(&c));
}

static void test_flush(void)
{
	struct cache c;
	unsigned int i;

	cache_init(&c);
	fill(&c);
	rtw_pmksa_flush(c.list, &c.clock);
	for (i = 0; i < N; i++)
		CHECK(entry_zero(&c, i));
	CHECK(c.clock == 0);
	CHECK(behind_intact(&c));
	store(&c, 7, 7);
	CHECK(entry_is(&c, 0, 7, 7));
}

/* the clock wraps: the entry stored longest ago is still the one given up */
static void test_clock_wrap(void)
{
	struct cache c;
	unsigned int i;

	cache_init(&c);
	c.clock = 0xfffffff8u;
	fill(&c);
	CHECK(c.clock == 0xfffffff8u + N);
	store(&c, 600, 1);
	CHECK(entry_is(&c, 0, 600, 1));
	store(&c, 601, 2);
	CHECK(entry_is(&c, 1, 601, 2));
	for (i = 2; i < N; i++)
		CHECK(entry_is(&c, i, 100 + i, i));
}

/*
 * A cache in an allocation of its own size: a read past the last entry, which
 * the struct above hides inside itself, is the sanitizer's to report here.
 */
static void test_exact_bounds(void)
{
	RT_PMKID_LIST *list = calloc(N, sizeof(*list));
	u8 bssid[6], pmkid[16];
	u32 clock = 0;
	unsigned int i;

	if (!list) {
		CHECK(list != NULL);
		return;
	}
	bssid_of(bssid, 900);
	CHECK(rtw_pmksa_find(list, bssid) == -1);
	CHECK(rtw_pmksa_remove(list, bssid) == -1);
	for (i = 0; i < N; i++) {
		bssid_of(bssid, 100 + i);
		pmkid_of(pmkid, i);
		rtw_pmksa_store(list, &clock, bssid, pmkid);
	}
	bssid_of(bssid, 900);
	CHECK(rtw_pmksa_find(list, bssid) == -1);
	rtw_pmksa_store(list, &clock, bssid, pmkid);
	CHECK(rtw_pmksa_find(list, bssid) == 0);
	rtw_pmksa_flush(list, &clock);
	free(list);
}

/*
 * A join's copy: the PMKID of its BSS as the cache had it, kept whatever the
 * cache does afterwards, and none for any other BSS.
 */
static void test_snap(void)
{
	struct rtw_pmksa_snap snap;
	u8 a[6], b[6], pmkid[RTW_PMKID_LEN], want[RTW_PMKID_LEN];
	struct cache c;

	cache_init(&c);
	fill(&c);
	bssid_of(a, 103);
	bssid_of(b, 104);
	pmkid_of(want, 3);

	memset(&snap, 0x5a, sizeof(snap));
	rtw_pmksa_snap_take(c.list, a, &snap);
	CHECK(snap.found == 1 && !memcmp(snap.bssid, a, 6) && !memcmp(snap.pmkid, want, RTW_PMKID_LEN));

	/* the cache changes: the copy does not */
	store(&c, 103, 99);
	CHECK(remove_bssid(&c, 103) == 3);
	rtw_pmksa_flush(c.list, &c.clock);
	memset(pmkid, 0, sizeof(pmkid));
	CHECK(rtw_pmksa_snap_get(&snap, a, pmkid) == 1);
	CHECK(!memcmp(pmkid, want, RTW_PMKID_LEN));
	CHECK(rtw_pmksa_snap_get(&snap, a, NULL) == 1);

	/* another BSS has nothing in this copy, and nothing is written for it */
	memset(pmkid, 0x77, sizeof(pmkid));
	CHECK(rtw_pmksa_snap_get(&snap, b, pmkid) == 0);
	CHECK(pmkid[0] == 0x77 && pmkid[RTW_PMKID_LEN - 1] == 0x77);

	/* a BSS the cache has no PMKSA for: a copy that says so, the old one gone */
	rtw_pmksa_snap_take(c.list, a, &snap);
	CHECK(snap.found == 0 && !memcmp(snap.bssid, a, 6));
	CHECK(rtw_pmksa_snap_get(&snap, a, pmkid) == 0);
	CHECK(snap.pmkid[0] == 0 && snap.pmkid[RTW_PMKID_LEN - 1] == 0);

	/* a removed entry is no PMKSA for a copy either */
	fill(&c);
	CHECK(remove_bssid(&c, 104) == 4);
	rtw_pmksa_snap_take(c.list, b, &snap);
	CHECK(snap.found == 0);
	CHECK(behind_intact(&c));
}

/* a small deterministic generator: the run is the same everywhere */
static uint32_t rnd_state = 0x1234567u;

static uint32_t rnd(void)
{
	rnd_state ^= rnd_state << 13;
	rnd_state ^= rnd_state >> 17;
	rnd_state ^= rnd_state << 5;
	return rnd_state;
}

/*
 * Random stores and removals against a model that is written the long way:
 * a table of what each entry holds and when it was last written, with a
 * counter that does not wrap. The cache's clock starts close to its wrap.
 */
static void test_random(void)
{
	struct { int used; unsigned int bssid_n, pmkid_n; unsigned long long at; } model[N];
	unsigned long long now = 0;
	unsigned int op, i, bssid_n, pmkid_n;
	struct cache c;
	int at, want;

	cache_init(&c);
	c.clock = 0xffff0000u;
	memset(model, 0, sizeof(model));
	for (op = 0; op < 200000; op++) {
		bssid_n = 1 + rnd() % 40;
		/* now and then the cache is emptied, as a flush does */
		if (rnd() % 5000 == 0) {
			rtw_pmksa_flush(c.list, &c.clock);
			memset(model, 0, sizeof(model));
		} else if (rnd() % 4 == 0) {
			want = -1;
			for (i = 0; i < N; i++)
				if (model[i].used && model[i].bssid_n == bssid_n)
					want = (int)i;
			if (want >= 0)
				model[want].used = 0;
			CHECK(remove_bssid(&c, bssid_n) == want);
		} else {
			pmkid_n = rnd() % 1000;
			at = -1;
			for (i = 0; i < N; i++)
				if (model[i].used && model[i].bssid_n == bssid_n)
					at = (int)i;
			for (i = 0; at < 0 && i < N; i++)
				if (!model[i].used)
					at = (int)i;
			if (at < 0) {
				at = 0;
				for (i = 1; i < N; i++)
					if (model[i].at < model[at].at)
						at = (int)i;
			}
			model[at].used = 1;
			model[at].bssid_n = bssid_n;
			model[at].pmkid_n = pmkid_n;
			model[at].at = ++now;
			store(&c, bssid_n, pmkid_n);
		}

		for (i = 0; i < N; i++) {
			if (model[i].used)
				CHECK(entry_is(&c, i, model[i].bssid_n, model[i].pmkid_n));
			else
				CHECK(entry_zero(&c, i));
		}
		CHECK(behind_intact(&c));
		if (t_failures)
			return;
	}
}

int main(void)
{
	test_fill();
	test_rewrite();
	test_no_live_eviction();
	test_remove();
	test_flush();
	test_clock_wrap();
	test_exact_bounds();
	test_snap();
	test_random();

	printf("pmksa-test: %lu checks, %lu failures\n", t_checks, t_failures);
	return t_failures ? 1 : 0;
}
