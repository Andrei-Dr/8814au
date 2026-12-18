// SPDX-License-Identifier: GPL-2.0
/*
 * The sequence number draw of include/rtw_seq.h on the build host: the
 * numbers a counter gives from its start and across the wrap of its type,
 * and that draws from several threads at once give every number equally
 * often, which a draw that can lose an increment or hand one number to two
 * callers does not.
 *
 * usage: seq_draw_test [threads [rounds]]
 */
#include <limits.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint16_t u16;

/* the kernel's atomic_t, as far as the header uses it: an int that wraps */
typedef struct {
	int counter;
} ATOMIC_T;

static inline int ATOMIC_INC_RETURN(ATOMIC_T *v)
{
	return __atomic_add_fetch(&v->counter, 1, __ATOMIC_SEQ_CST);
}

static inline int ATOMIC_READ(ATOMIC_T *v)
{
	return __atomic_load_n(&v->counter, __ATOMIC_SEQ_CST);
}

#include "rtw_seq.h"

static unsigned long t_checks, t_failures;

#define CHECK(cond) do { \
		t_checks++; \
		if (!(cond)) { \
			t_failures++; \
			if (t_failures <= 20) \
				fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond); \
		} \
	} while (0)

#define SEQ_SPACE	4096u

/* a station's first frame of a TID goes out as number 1, and the numbers follow each other through 4095 to 0 */
static void test_from_start(void)
{
	ATOMIC_T ctr;
	unsigned int i;

	memset(&ctr, 0, sizeof(ctr));
	CHECK(rtw_seq_last(&ctr) == 0);
	for (i = 1; i <= 3 * SEQ_SPACE; i++) {
		u16 seq;

		/* a block-ack request names the number the next draw gives, and takes none */
		CHECK(rtw_seq_peek(&ctr) == i % SEQ_SPACE);
		CHECK(rtw_seq_peek(&ctr) == i % SEQ_SPACE);
		seq = rtw_seq_next(&ctr);

		CHECK(seq == i % SEQ_SPACE);
		CHECK(seq <= 0xFFF);
		/* a reader that only looks sees the number the last draw gave, and takes none */
		CHECK(rtw_seq_last(&ctr) == seq);
		CHECK(rtw_seq_last(&ctr) == seq);
	}
}

/* no gap and no repeat where the counter's type wraps, in either direction of its sign */
static void test_wrap(void)
{
	static const int starts[] = { INT_MAX - 5000, -5000, INT_MIN + 1, -1 };
	unsigned int s, i;

	for (s = 0; s < sizeof(starts) / sizeof(starts[0]); s++) {
		ATOMIC_T ctr = { starts[s] };
		u16 prev = rtw_seq_last(&ctr);

		for (i = 0; i < 3 * SEQ_SPACE; i++) {
			u16 peek = rtw_seq_peek(&ctr);
			u16 seq = rtw_seq_next(&ctr);

			CHECK(seq == ((unsigned int)prev + 1) % SEQ_SPACE);
			/* after 4095 the peek gives 0, never 4096 */
			CHECK(peek == seq);
			prev = seq;
		}
	}
}

struct drawer {
	ATOMIC_T *ctr;
	unsigned long rounds;
	unsigned long *seen;	/* this thread's count of each number */
};

static volatile int go;

static void *draw(void *arg)
{
	struct drawer *d = arg;
	unsigned long i;

	while (!__atomic_load_n(&go, __ATOMIC_SEQ_CST))
		;
	for (i = 0; i < d->rounds * SEQ_SPACE; i++)
		d->seen[rtw_seq_next(d->ctr) & 0xFFFF]++;
	return NULL;
}

/*
 * Threads that draw from one counter at once, each a multiple of 4096
 * times: every number is drawn exactly threads * rounds times. A lost
 * increment or a number handed out twice shifts the counts.
 */
static void test_threads(unsigned int threads, unsigned long rounds)
{
	pthread_t *tid = calloc(threads, sizeof(*tid));
	struct drawer *d = calloc(threads, sizeof(*d));
	ATOMIC_T ctr;
	unsigned int t, v;
	unsigned long total;

	if (!tid || !d)
		abort();
	memset(&ctr, 0, sizeof(ctr));
	__atomic_store_n(&go, 0, __ATOMIC_SEQ_CST);
	for (t = 0; t < threads; t++) {
		d[t].ctr = &ctr;
		d[t].rounds = rounds;
		d[t].seen = calloc(0x10000, sizeof(*d[t].seen));
		if (!d[t].seen || pthread_create(&tid[t], NULL, draw, &d[t]))
			abort();
	}
	__atomic_store_n(&go, 1, __ATOMIC_SEQ_CST);
	for (t = 0; t < threads; t++)
		pthread_join(tid[t], NULL);

	for (v = 0; v < 0x10000; v++) {
		total = 0;
		for (t = 0; t < threads; t++)
			total += d[t].seen[v];
		CHECK(total == (v < SEQ_SPACE ? threads * rounds : 0));
	}
	/* the counter took every draw */
	CHECK((unsigned int)ATOMIC_READ(&ctr) == (unsigned int)(threads * rounds * SEQ_SPACE));
	CHECK(rtw_seq_last(&ctr) == 0);

	for (t = 0; t < threads; t++)
		free(d[t].seen);
	free(d);
	free(tid);
}

int main(int argc, char **argv)
{
	unsigned int threads = argc > 1 ? (unsigned int)strtoul(argv[1], NULL, 0) : 8;
	unsigned long rounds = argc > 2 ? strtoul(argv[2], NULL, 0) : 256;

	if (threads < 2 || threads > 64 || rounds < 1 || rounds > 4096) {
		fprintf(stderr, "seq_draw_test: 2 to 64 threads, 1 to 4096 rounds\n");
		return 2;
	}

	test_from_start();
	test_wrap();
	test_threads(threads, rounds);

	printf("seq_draw_test: %lu checks, %lu failures\n", t_checks, t_failures);
	return t_failures != 0;
}
