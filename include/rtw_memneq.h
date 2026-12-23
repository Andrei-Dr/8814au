/* SPDX-License-Identifier: GPL-2.0 */
/*
 * The compare of a received MIC, ICV or tag with the one computed for the
 * frame.
 *
 * It reads every byte and takes the same time wherever the first difference
 * is, so the time to a verdict says nothing about how many leading bytes of
 * a forged value were right. memcmp() and a byte loop that leaves at the
 * first difference do not. The length is never secret.
 *
 * Like the RX parser headers this one uses no driver API, so that
 * tools/rx-parser-test can compile and exercise it in user space.
 */
#ifndef __RTW_MEMNEQ_H__
#define __RTW_MEMNEQ_H__

#ifdef __KERNEL__
#include <linux/compiler.h>
#include <linux/types.h>
#else
#include "rxparse_host.h"
#endif

/* non-zero when the len bytes at a and at b differ */
static inline int rtw_memneq(const u8 *a, const u8 *b, u32 len)
{
	u32 d = 0;
	u32 i;

	for (i = 0; i < len; i++) {
		d |= a[i] ^ b[i];
		/*
		 * Without the barrier the compiler may see that d stays
		 * non-zero once it is and turn the loop into an early exit.
		 */
#ifdef OPTIMIZER_HIDE_VAR
		OPTIMIZER_HIDE_VAR(d);
#endif
	}
	return d != 0;
}

#endif /* __RTW_MEMNEQ_H__ */
