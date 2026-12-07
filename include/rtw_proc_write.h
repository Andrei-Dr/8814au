/* SPDX-License-Identifier: GPL-2.0 */
/*
 * The copy of what a write to a proc file gave into a string buffer of the
 * handler's stack. tools/proc-write-test compiles this header as it is.
 */
#ifndef __RTW_PROC_WRITE_H__
#define __RTW_PROC_WRITE_H__

#ifdef __KERNEL__
#include <linux/kernel.h>	/* ARRAY_SIZE(), BUILD_BUG_ON_ZERO() */
#include <linux/types.h>
#include <linux/uaccess.h>	/* copy_from_user() */
#endif

/*
 * Copy count bytes from the user buffer src into dst, a buffer of size bytes,
 * and terminate them at dst[count]. Refused (false): a NULL src, a count of
 * size or more (no room for the terminator) and a failing copy; a refusal of
 * the first two touches no byte of dst. A count of 0 gives an empty string.
 */
static inline bool _rtw_proc_write_str(void *dst, size_t size,
				       const char __user *src, size_t count)
{
	if (!src || count >= size)
		return false;
	if (copy_from_user(dst, src, count))
		return false;
	((char *)dst)[count] = '\0';
	return true;
}

/*
 * dst must be an array of bytes, so that its size is the one the bound is
 * taken from: a pointer or an array of wider elements does not compile.
 */
#define rtw_proc_write_str(dst, src, count)				\
	_rtw_proc_write_str((dst), ARRAY_SIZE(dst)			\
		+ BUILD_BUG_ON_ZERO(__builtin_types_compatible_p(	\
			typeof(dst), typeof(&(dst)[0])))		\
		+ BUILD_BUG_ON_ZERO(sizeof((dst)[0]) != 1),		\
		(src), (count))

#endif /* __RTW_PROC_WRITE_H__ */
