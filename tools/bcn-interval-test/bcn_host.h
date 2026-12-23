/* SPDX-License-Identifier: GPL-2.0 */
/*
 * What the cut functions need on the host. do_div() is the kernel's
 * (include/asm-generic/div64.h): a 32-bit divisor, the quotient written
 * back into the dividend, the remainder returned. A divide by zero is
 * counted, not executed, so one test run reports every one.
 */
#ifndef BCN_HOST_H
#define BCN_HOST_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#if __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
#error "the host test assumes a little-endian host"
#endif

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;

#define PLATFORM_LINUX 1

static unsigned long n_div0;	/* divides by zero asked for */
static unsigned long n_div;	/* divides done */

#define do_div(n, base) ({						\
	uint32_t __base = (base);					\
	uint32_t __rem = 0;						\
	if (__base == 0) {						\
		n_div0++;						\
		(n) = 0;						\
	} else {							\
		n_div++;						\
		__rem = ((uint64_t)(n)) % __base;			\
		(n) = ((uint64_t)(n)) / __base;				\
	}								\
	__rem;								\
})

static inline u64 div64_u64(u64 dividend, u64 divisor)
{
	if (divisor == 0) {
		n_div0++;
		return 0;
	}
	n_div++;
	return dividend / divisor;
}

#define le16_to_cpu(x) ((u16)(x))
#define _rtw_memcpy(d, s, n) memcpy((d), (s), (n))

typedef struct {
	u8 IEs[64];
} WLAN_BSSID_EX;

#endif
