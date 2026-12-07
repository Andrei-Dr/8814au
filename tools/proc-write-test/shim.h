/* SPDX-License-Identifier: GPL-2.0 */
/*
 * What include/rtw_proc_write.h takes from the kernel, for the host. The
 * copy_from_user() stand-in copies like the kernel's, or fails like the
 * kernel's does on a fault (nothing copied, the destination zero-filled,
 * every byte reported not copied), and counts its calls.
 */
#ifndef PROC_WRITE_SHIM_H
#define PROC_WRITE_SHIM_H

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

#define __user
#define ARRAY_SIZE(a)		(sizeof(a) / sizeof((a)[0]))
#define BUILD_BUG_ON_ZERO(e)	((int)(0 * sizeof(char[1 - 2 * !!(e)])))

static int cfu_calls;
static bool cfu_fail;

static unsigned long copy_from_user(void *to, const void *from,
				    unsigned long n)
{
	cfu_calls++;
	if (cfu_fail || !from) {
		memset(to, 0, n);
		return n;
	}
	memcpy(to, from, n);
	return 0;
}

#endif
