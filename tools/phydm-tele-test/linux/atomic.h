/* SPDX-License-Identifier: GPL-2.0 */
/*
 * The kernel types the record uses, for a host build: the scalars are
 * atomic the way the kernel's are (one value is never a mix of two
 * writes), on a 32-bit host as on a 64-bit one.
 */
#ifndef __SHIM_LINUX_ATOMIC_H__
#define __SHIM_LINUX_ATOMIC_H__

#include <stdatomic.h>
#include <stdint.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int8_t s8;
typedef int16_t s16;
typedef int32_t s32;
typedef int64_t s64;

typedef struct {
	_Atomic long long v;
} atomic64_t;

#define ATOMIC64_INIT(i) { .v = (i) }

static inline long long atomic64_read(const atomic64_t *a)
{
	return atomic_load_explicit((_Atomic long long *)&a->v, memory_order_acquire);
}

static inline void atomic64_set(atomic64_t *a, long long v)
{
	atomic_store_explicit(&a->v, v, memory_order_release);
}

static inline long long atomic64_inc_return(atomic64_t *a)
{
	return atomic_fetch_add(&a->v, 1) + 1;
}

static inline void atomic64_inc(atomic64_t *a)
{
	atomic_fetch_add(&a->v, 1);
}

#endif /* __SHIM_LINUX_ATOMIC_H__ */
