// SPDX-License-Identifier: GPL-2.0
/*
 * Must not compile: rtw_proc_write_str() takes its bound from the array it
 * is given, so a pointer (REJECT=1) or an array of elements wider than a
 * byte (REJECT=2) is refused at build time. REJECT=0 is the control: an
 * array of bytes, which compiles.
 */
#include "shim.h"
#include "rtw_proc_write.h"

bool reject(const char *src, size_t count);

bool reject(const char *src, size_t count)
{
#if REJECT == 1
	char buf[32];
	char *dst = buf;
#elif REJECT == 2
	unsigned int dst[8];
#else
	char dst[32];
#endif
	return rtw_proc_write_str(dst, src, count);
}
