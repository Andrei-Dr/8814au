/* SPDX-License-Identifier: GPL-2.0 */
/*
 * What the driver's RX parser headers need from the kernel, for building
 * them in user space (see the Makefile next to this file).
 */
#ifndef __RXPARSE_HOST_H__
#define __RXPARSE_HOST_H__

#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int8_t s8;
typedef int16_t s16;
typedef int32_t s32;

#ifndef likely
#define likely(x)	__builtin_expect(!!(x), 1)
#define unlikely(x)	__builtin_expect(!!(x), 0)
#endif

/* one thread: a plain access is the single access these stand for */
#ifndef READ_ONCE
#define READ_ONCE(x)		(x)
#define WRITE_ONCE(x, v)	((x) = (v))
#endif

/* the kernel's barrier, as include/linux/compiler.h defines it */
#ifndef OPTIMIZER_HIDE_VAR
#define OPTIMIZER_HIDE_VAR(var)	__asm__ ("" : "=r" (var) : "0" (var))
#endif

#ifndef ARRAY_SIZE
#define ARRAY_SIZE(a)	(sizeof(a) / sizeof((a)[0]))
#endif

#endif /* __RXPARSE_HOST_H__ */
