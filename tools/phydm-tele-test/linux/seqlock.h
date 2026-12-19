/* SPDX-License-Identifier: GPL-2.0 */
/*
 * The kernel's seqcount for a host build: an odd count is a writer inside
 * the section. Like the kernel's, a reader that starts inside one retries
 * until a whole pass sees no change; unlike the kernel's, read_seqcount_begin
 * here does not spin until the writer is done first.
 */
#ifndef __SHIM_LINUX_SEQLOCK_H__
#define __SHIM_LINUX_SEQLOCK_H__

#include "atomic.h"

typedef struct {
	_Atomic unsigned int seq;
} seqcount_t;

static inline void seqcount_init(seqcount_t *s)
{
	atomic_store(&s->seq, 0);
}

static inline void write_seqcount_begin(seqcount_t *s)
{
	unsigned int v = atomic_load(&s->seq);

	atomic_store(&s->seq, v + 1);
	atomic_thread_fence(memory_order_release);
}

static inline void write_seqcount_end(seqcount_t *s)
{
	/* the kernel's smp_wmb(): every write of the section is visible before the even count */
	atomic_thread_fence(memory_order_release);
	unsigned int v = atomic_load(&s->seq);

	atomic_store(&s->seq, v + 1);
}

static inline unsigned int read_seqcount_begin(const seqcount_t *s)
{
	return atomic_load_explicit((_Atomic unsigned int *)&s->seq, memory_order_acquire);
}

static inline int read_seqcount_retry(const seqcount_t *s, unsigned int old)
{
	/*
	 * The kernel's read barrier in read_seqcount_retry: every field read of the pass must
	 * complete before this second look at the count. Without it a compiler may sample the
	 * count early, accept a pass whose fields it actually read after the writer ran, and
	 * that is the mixed generation this test looks for.
	 */
	atomic_thread_fence(memory_order_acquire);
	unsigned int v = atomic_load_explicit((_Atomic unsigned int *)&s->seq, memory_order_relaxed);

	return (v & 1) || v != old;
}

#endif /* __SHIM_LINUX_SEQLOCK_H__ */
