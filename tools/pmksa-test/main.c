// SPDX-License-Identifier: GPL-2.0
/*
 * Tests of include/rtw_pmksa.h: where the PMKSA cache keeps a PMKID and which
 * entry the next new BSSID takes. See the Makefile.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t u8;
typedef uint16_t u16;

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
 * The cache as the driver's state has it: the entries, the index right
 * behind them, and more state behind that. A write past the last entry lands
 * in the index and in what follows, inside the same object, where no
 * sanitizer sees it: the tests look at those bytes themselves.
 */
struct cache {
	RT_PMKID_LIST list[N];
	u8 next;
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
	rtw_pmksa_store(c->list, &c->next, bssid, pmkid);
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

static void test_fill(void)
{
	struct cache c;
	unsigned int i;

	/* new BSSIDs take the entries in order, and the index goes around */
	cache_init(&c);
	for (i = 0; i < N; i++) {
		CHECK(c.next == i);
		store(&c, 100 + i, i);
		CHECK(entry_is(&c, i, 100 + i, i));
	}
	CHECK(c.next == 0);
	CHECK(behind_intact(&c));

	/* the cache is full: the next new BSSID replaces the oldest one */
	store(&c, 200, 50);
	CHECK(entry_is(&c, 0, 200, 50));
	CHECK(c.next == 1);
	for (i = 1; i < N; i++)
		CHECK(entry_is(&c, i, 100 + i, i));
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
		CHECK(c.list[i].bUsed == 0);
	/* the next new BSSID takes the entry after the one rewritten */
	CHECK(c.next == 4);
	store(&c, 300, 9);
	CHECK(entry_is(&c, 4, 300, 9));
	CHECK(c.next == 5);
	CHECK(behind_intact(&c));
}

/*
 * The last entry is rewritten in a full cache, then a new BSSID comes: the
 * index goes around to the first entry, it does not name one past the last.
 */
static void test_rewrite_last(void)
{
	struct cache c;
	unsigned int i;

	cache_init(&c);
	for (i = 0; i < N; i++)
		store(&c, 100 + i, i);
	store(&c, 100 + N - 1, 60);
	CHECK(entry_is(&c, N - 1, 100 + N - 1, 60));
	CHECK(c.next == 0);
	CHECK(behind_intact(&c));

	store(&c, 400, 61);
	CHECK(entry_is(&c, 0, 400, 61));
	CHECK(c.next == 1);
	CHECK(behind_intact(&c));
	for (i = 1; i < N - 1; i++)
		CHECK(entry_is(&c, i, 100 + i, i));
	CHECK(entry_is(&c, N - 1, 100 + N - 1, 60));
}

/* an index that names no entry is not followed: the store stays inside */
static void test_index_out_of_range(void)
{
	static const u8 bad[] = { N, N + 1, 2 * N + 3, 200, 255 };
	struct cache c;
	unsigned int i, k;

	for (k = 0; k < sizeof(bad); k++) {
		cache_init(&c);
		c.next = bad[k];
		store(&c, 500, 5);
		CHECK(c.next < N);
		CHECK(behind_intact(&c));
		CHECK(entry_is(&c, bad[k] % N, 500, 5));
		for (i = 0; i < N; i++)
			if (i != bad[k] % N)
				CHECK(c.list[i].bUsed == 0);
	}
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
 * Random stores against a model that is written the long way: a table of
 * what each entry holds, and the entry due next.
 */
static void test_random(void)
{
	struct { int used; unsigned int bssid_n, pmkid_n; } model[N];
	unsigned int due = 0, op, i, bssid_n, pmkid_n;
	struct cache c;
	int at;

	cache_init(&c);
	memset(model, 0, sizeof(model));
	for (op = 0; op < 200000; op++) {
		/* now and then the cache is emptied, as a flush does */
		if (rnd() % 5000 == 0) {
			memset(c.list, 0, sizeof(c.list));
			c.next = 0;
			memset(model, 0, sizeof(model));
			due = 0;
		}
		bssid_n = 1 + rnd() % 40;
		pmkid_n = rnd() % 1000;
		at = -1;
		for (i = 0; i < N; i++)
			if (model[i].used && model[i].bssid_n == bssid_n)
				at = (int)i;
		if (at < 0)
			at = (int)due;
		model[at].used = 1;
		model[at].bssid_n = bssid_n;
		model[at].pmkid_n = pmkid_n;
		due = (unsigned int)at + 1 == N ? 0 : (unsigned int)at + 1;

		store(&c, bssid_n, pmkid_n);
		CHECK(c.next == due);
		CHECK(c.next < N);
		for (i = 0; i < N; i++) {
			if (model[i].used)
				CHECK(entry_is(&c, i, model[i].bssid_n, model[i].pmkid_n));
			else
				CHECK(c.list[i].bUsed == 0);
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
	test_rewrite_last();
	test_index_out_of_range();
	test_random();

	printf("pmksa-test: %lu checks, %lu failures\n", t_checks, t_failures);
	return t_failures ? 1 : 0;
}
