/* SPDX-License-Identifier: GPL-2.0 */
/*
 * The kernel's seqlock for a host build: an odd count is a writer inside
 * the section, and the lock serializes the writers. Like the kernel's, a
 * reader that starts inside a section retries until a whole pass sees no
 * change; unlike the kernel's, read_seqbegin here does not spin until the
 * writer is done first, and the lock is an atomic flag instead of a
 * spinlock. Neither difference changes what a reader can see.
 *
 * The ordering is a pair of seq_cst fences around each store of the count:
 * the strongest the model has. The writer's plain stores of the section
 * must not sink past the even count or rise over the odd one, and the
 * reader's loads must not hoist past its first look at the count; a
 * release on one side alone leaves the other side's plain accesses to the
 * compiler's taste, and the race this test runs is exactly the one that
 * would then go unseen.
 */
#ifndef __SHIM_LINUX_SEQLOCK_H__
#define __SHIM_LINUX_SEQLOCK_H__

#include <sched.h>

#include "atomic.h"

typedef struct {
	_Atomic unsigned int seq;
	_Atomic int wlock;
} seqlock_t;

static inline void seqlock_init(seqlock_t *l)
{
	atomic_store(&l->seq, 0);
	atomic_store(&l->wlock, 0);
}

static inline void write_seqlock(seqlock_t *l)
{
	while (atomic_exchange(&l->wlock, 1))
		sched_yield();
	atomic_thread_fence(memory_order_seq_cst);
	atomic_store(&l->seq, atomic_load(&l->seq) + 1);	/* odd: a writer is inside */
	/* like the kernel's smp_wmb after the odd store: the data stores of the section must not precede it */
	atomic_thread_fence(memory_order_seq_cst);
}

static inline void write_sequnlock(seqlock_t *l)
{
	/* every write of the section is visible before the even count */
	atomic_thread_fence(memory_order_seq_cst);
	atomic_store(&l->seq, atomic_load(&l->seq) + 1);
	atomic_store(&l->wlock, 0);
}

static inline unsigned int read_seqbegin(const seqlock_t *l)
{
	unsigned int v = atomic_load_explicit((_Atomic unsigned int *)&l->seq, memory_order_relaxed);

	atomic_thread_fence(memory_order_seq_cst);
	return v;
}

static inline int read_seqretry(const seqlock_t *l, unsigned int old)
{
	unsigned int v;

	/*
	 * Every field read of the pass must complete before this second look
	 * at the count. Without the fence a compiler may sample the count
	 * early, accept a pass whose fields it actually read after the writer
	 * ran, and that is the mixed generation this test looks for.
	 */
	atomic_thread_fence(memory_order_seq_cst);
	v = atomic_load_explicit((_Atomic unsigned int *)&l->seq, memory_order_relaxed);
	return (v & 1) || v != old;
}

#endif /* __SHIM_LINUX_SEQLOCK_H__ */
