// SPDX-License-Identifier: GPL-2.0
/*
 * The sequence number draw of include/rtw_seq.h on the build host: the
 * numbers a counter gives from its start and across the wrap of its type,
 * and that draws from several threads at once give every number equally
 * often, which a draw that can lose an increment or hand one number to two
 * callers does not. And the start of a TX block-ack session
 * (rtw_ba_start_admit()): every frame drawn after the request is admitted,
 * however its senders interleave, none drawn before it, and the start never
 * moves backward.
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

static inline void ATOMIC_SET(ATOMIC_T *v, int i)
{
	__atomic_store_n(&v->counter, i, __ATOMIC_SEQ_CST);
}

/* the kernel's atomic_cmpxchg(): returns what *v held */
static inline int ATOMIC_CMPXCHG(ATOMIC_T *v, int old, int new_val)
{
	__atomic_compare_exchange_n(&v->counter, &old, new_val, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
	return old;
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

/*
 * The counter of the management frames, whose builders used the counter's
 * value before the increment: it is seeded one below the first number, so
 * the first frame after a reset carries 0; and a frame a caller hands in
 * with a number of its own sets the counter so the next draw continues
 * after that number.
 */
static void test_mgmt_seed(void)
{
	static const unsigned int caller[] = { 0, 1, 4094, 4095 };
	unsigned int i;
	ATOMIC_T ctr = { -1 };

	CHECK(rtw_seq_next(&ctr) == 0);
	CHECK(rtw_seq_next(&ctr) == 1);

	for (i = 0; i < sizeof(caller) / sizeof(caller[0]); i++) {
		/* the frame keeps its own number: the counter is set to it, and
		 * the next draw gives the number after it */
		ATOMIC_SET(&ctr, (int)caller[i]);
		CHECK(rtw_seq_next(&ctr) == (u16)((caller[i] + 1) % SEQ_SPACE));
		CHECK(rtw_seq_next(&ctr) == (u16)((caller[i] + 2) % SEQ_SPACE));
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

#define LAG	RTW_BA_START_LAG

static unsigned int ba_start(ATOMIC_T *start)
{
	return (unsigned int)ATOMIC_READ(start);
}

/* the draws of a counter and the sequence numbers they give agree */
static void test_draw(void)
{
	ATOMIC_T ctr = { 4094 }, twin = { 4094 };
	unsigned int i, d;

	for (i = 0; i < 3; i++) {
		CHECK(rtw_seq_mark(&ctr) == (unsigned int)ATOMIC_READ(&ctr) + 1u);
		CHECK(rtw_seq_of(rtw_seq_mark(&ctr)) == rtw_seq_peek(&ctr));
		d = rtw_seq_draw(&ctr);
		CHECK(d == 4095u + i);
		CHECK(rtw_seq_of(d) == rtw_seq_next(&twin));
		CHECK(rtw_seq_of(d) == rtw_seq_last(&ctr));
	}
	ATOMIC_SET(&ctr, -1);
	CHECK(rtw_seq_mark(&ctr) == 0u);
	CHECK(rtw_seq_draw(&ctr) == 0u);
}

/*
 * Two senders interleaved: the request starts the session at 10, sender
 * A draws 10 and sender B draws 11, and B tests first. Both frames were
 * drawn after the request and both go out in an aggregate; the start does
 * not move backward or past A. The same with A held up for 5000 draws,
 * more than the 2048 a start of 12 bits told apart.
 */
static void test_ba_start_race(void)
{
	ATOMIC_T ctr = { 9 }, start;
	unsigned int a, b, i;

	ATOMIC_SET(&start, (int)rtw_seq_mark(&ctr));
	CHECK(ba_start(&start) == 10);
	a = rtw_seq_draw(&ctr);
	b = rtw_seq_draw(&ctr);
	CHECK(a == 10 && b == 11);
	CHECK(rtw_ba_start_admit(&start, b));
	CHECK(rtw_ba_start_admit(&start, a));
	CHECK(ba_start(&start) == 10);

	ATOMIC_SET(&ctr, 9);
	ATOMIC_SET(&start, (int)rtw_seq_mark(&ctr));
	a = rtw_seq_draw(&ctr);
	for (i = 0; i < 5000; i++)
		CHECK(rtw_ba_start_admit(&start, rtw_seq_draw(&ctr)));
	CHECK(rtw_ba_start_admit(&start, a));
	CHECK(ba_start(&start) == 10);
}

/* frames drawn before the request stay outside, however late they are tested */
static void test_ba_start_before(void)
{
	ATOMIC_T ctr = { 100 }, start;
	unsigned int early, last, i;

	early = rtw_seq_draw(&ctr);
	last = rtw_seq_draw(&ctr);
	ATOMIC_SET(&start, (int)rtw_seq_mark(&ctr));
	CHECK(!rtw_ba_start_admit(&start, last));
	/* the first frame of the session is in it */
	CHECK(rtw_ba_start_admit(&start, rtw_seq_draw(&ctr)));
	for (i = 0; i < 3 * SEQ_SPACE; i++)
		CHECK(rtw_ba_start_admit(&start, rtw_seq_draw(&ctr)));
	CHECK(!rtw_ba_start_admit(&start, early));
	CHECK(!rtw_ba_start_admit(&start, last));
	CHECK(ba_start(&start) == last + 1);
}

/*
 * Over the whole range of the counter, twice through its wrap, in steps of
 * a quarter of LAG: every frame of the session is admitted, the start
 * trails the newest draw by LAG once a draw is LAG past the request and
 * never moves backward, a frame drawn LAG - 1 behind the newest is still
 * in and moves nothing, and a frame drawn before the request stays out.
 */
static void test_ba_start_follows(void)
{
	static const int starts[] = { 3999, INT_MAX - 5, -1000 };
	unsigned int s, i, ssn, d, prev;

	for (s = 0; s < sizeof(starts) / sizeof(starts[0]); s++) {
		ATOMIC_T ctr = { starts[s] }, start;

		ssn = rtw_seq_mark(&ctr);
		ATOMIC_SET(&start, (int)ssn);
		d = rtw_seq_draw(&ctr);
		CHECK(rtw_ba_start_admit(&start, d));
		CHECK(ba_start(&start) == ssn);
		/* exactly LAG past the request: the start stays */
		ATOMIC_SET(&ctr, (int)(ssn + LAG - 1u));
		d = rtw_seq_draw(&ctr);
		CHECK(rtw_ba_start_admit(&start, d));
		CHECK(ba_start(&start) == ssn);

		prev = ba_start(&start);
		for (i = 0; i < 40; i++) {
			/* the draws skipped here would each move the start as this one does */
			ATOMIC_SET(&ctr, (int)(rtw_seq_mark(&ctr) + LAG / 4u + 1000u * i));
			d = rtw_seq_draw(&ctr);
			CHECK(rtw_ba_start_admit(&start, d));
			CHECK(ba_start(&start) == d - LAG);
			CHECK((int)(ba_start(&start) - prev) > 0);
			prev = ba_start(&start);

			CHECK(rtw_ba_start_admit(&start, d - (LAG - 1u)));
			CHECK(ba_start(&start) == prev);
			CHECK(!rtw_ba_start_admit(&start, d - LAG - 1u));
			CHECK(ba_start(&start) == prev);
		}

		/* a new request: the start jumps to the next draw, a frame drawn before it is out */
		d = (unsigned int)ATOMIC_READ(&ctr);
		ssn = rtw_seq_mark(&ctr);
		ATOMIC_SET(&start, (int)ssn);
		CHECK(!rtw_ba_start_admit(&start, d));
		CHECK(ba_start(&start) == ssn);
		CHECK(rtw_ba_start_admit(&start, rtw_seq_draw(&ctr)));
		CHECK(ba_start(&start) == ssn);
	}
}

struct ba_sender {
	ATOMIC_T *ctr, *start;
	unsigned long rounds, refused, backward;
};

static void *ba_send(void *arg)
{
	struct ba_sender *s = arg;
	unsigned long i;
	unsigned int last, now;

	while (!__atomic_load_n(&go, __ATOMIC_SEQ_CST))
		;
	last = ba_start(s->start);
	for (i = 0; i < s->rounds * SEQ_SPACE; i++) {
		if (!rtw_ba_start_admit(s->start, rtw_seq_draw(s->ctr)))
			s->refused++;
		now = ba_start(s->start);
		if ((int)(now - last) < 0)
			s->backward++;
		last = now;
	}
	return NULL;
}

/*
 * Senders of one station and TID at once, through the 12-bit wrap many
 * times, with the start moving under them: no frame is refused, and
 * no sender sees the start go back.
 */
static void test_ba_start_threads(unsigned int threads, unsigned long rounds)
{
	pthread_t *tid = calloc(threads, sizeof(*tid));
	struct ba_sender *s = calloc(threads, sizeof(*s));
	ATOMIC_T ctr = { -77 }, start;
	unsigned int t;

	if (!tid || !s)
		abort();
	ATOMIC_SET(&start, (int)rtw_seq_mark(&ctr));
	/* the draws pass LAG beyond the request a while into the run: the start moves under them */
	ATOMIC_SET(&ctr, (int)(ba_start(&start) + LAG - 1000u));
	__atomic_store_n(&go, 0, __ATOMIC_SEQ_CST);
	for (t = 0; t < threads; t++) {
		s[t].ctr = &ctr;
		s[t].start = &start;
		s[t].rounds = rounds;
		if (pthread_create(&tid[t], NULL, ba_send, &s[t]))
			abort();
	}
	__atomic_store_n(&go, 1, __ATOMIC_SEQ_CST);
	for (t = 0; t < threads; t++) {
		pthread_join(tid[t], NULL);
		CHECK(s[t].refused == 0);
		CHECK(s[t].backward == 0);
	}
	CHECK(ba_start(&start) == (unsigned int)ATOMIC_READ(&ctr) - LAG);
	free(s);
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
	test_mgmt_seed();
	test_threads(threads, rounds);
	test_draw();
	test_ba_start_race();
	test_ba_start_before();
	test_ba_start_follows();
	test_ba_start_threads(threads, rounds > 16 ? 16 : rounds);

	printf("seq_draw_test: %lu checks, %lu failures\n", t_checks, t_failures);
	return t_failures != 0;
}
