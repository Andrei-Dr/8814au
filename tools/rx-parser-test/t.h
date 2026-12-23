/* SPDX-License-Identifier: GPL-2.0 */
/* Shared pieces of the RX parser tests. */
#ifndef __RXPARSE_T_H__
#define __RXPARSE_T_H__

#include <stdio.h>
#include <stdlib.h>
#include "rxparse_host.h"

extern unsigned long t_checks, t_failures;

#define CHECK(cond, ...) do {						\
	t_checks++;							\
	if (!(cond)) {							\
		t_failures++;						\
		if (t_failures <= 20) {					\
			fprintf(stderr, "FAIL %s:%d: %s: ", __FILE__, __LINE__, #cond); \
			fprintf(stderr, __VA_ARGS__);			\
			fputc('\n', stderr);				\
		}							\
	}								\
} while (0)

/* xorshift64*: reproducible from the seed alone */
struct t_rng { u64 s; };
static inline u64 t_rand(struct t_rng *r)
{
	r->s ^= r->s >> 12;
	r->s ^= r->s << 25;
	r->s ^= r->s >> 27;
	return r->s * 0x2545F4914F6CDD1DULL;
}
static inline u32 t_below(struct t_rng *r, u32 n)
{
	return n ? (u32)(t_rand(r) % n) : 0;
}

/*
 * A heap buffer of exactly len bytes (a 1-byte allocation stands in for an
 * empty one), so the address sanitizer flags the first byte read past it.
 */
static inline u8 *t_exact(const u8 *src, size_t len)
{
	u8 *p = malloc(len ? len : 1);

	if (!p)
		abort();
	if (len)
		memcpy(p, src, len);
	return len ? p : p + 1;
}
static inline void t_exact_free(u8 *p, size_t len)
{
	free(len ? p : p - 1);
}

/* read every byte of a span: an out-of-bounds span trips the sanitizer */
static inline u32 t_touch(const u8 *p, size_t len)
{
	volatile u32 sum = 0;
	size_t i;

	for (i = 0; i < len; i++)
		sum += p[i];
	return sum;
}

void test_agg(unsigned long fuzz_iters, u64 seed);
void test_desc(unsigned long iters, u64 seed);
void test_hdr(u64 seed);
void test_c2h(unsigned long fuzz_iters, u64 seed);
void test_rtap(const char *pcap_path);
void test_ccmp(unsigned long iters, u64 seed);
void test_mic(void);
void test_pn(unsigned long iters, u64 seed);
void test_msdu(unsigned long iters, u64 seed);
void test_ie(unsigned long iters, u64 seed);
void test_getters(void);
void test_wep(void);
void test_keys(void);
void test_txkey(unsigned long iters, u64 seed);
void test_rxagg(void);
void test_recvbuf(void);
void test_pppoe(unsigned long iters, u64 seed);
void test_br(unsigned long iters, u64 seed);
void fuzz_agg_one(const u8 *data, size_t len);
void corpus_agg(const char *dir, u64 seed);

#endif /* __RXPARSE_T_H__ */
