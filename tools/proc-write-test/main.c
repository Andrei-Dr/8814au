// SPDX-License-Identifier: GPL-2.0
/*
 * Test of rtw_proc_write_str() (include/rtw_proc_write.h), the copy every
 * proc write handler of core/rtw_debug.c and os_dep/linux/rtw_proc.c makes of
 * the written bytes before it parses them.
 *
 * The rule: a write of count bytes into a buffer of size bytes is taken when
 * count < size and ends terminated at [count]; a write of size bytes or more,
 * a NULL user pointer and a failing copy are refused, and the first two touch
 * no byte of the buffer.
 *
 * The written bytes and the buffer are heap blocks of their exact size, both
 * filled with a non-zero byte, so that ASan ends the run on a byte read or
 * written past either and a missing terminator cannot pass by chance.
 */
#include <stdio.h>
#include <stdlib.h>

#include "shim.h"
#include "rtw_proc_write.h"

typedef unsigned char u8;

#define FILL 0x5a

static int checks;

static void fail(size_t size, size_t count, const char *what)
{
	printf("FAIL size=%zu count=%zu: %s\n", size, count, what);
	exit(1);
}

static bool untouched(const char *dst, size_t size)
{
	for (size_t i = 0; i < size; i++)
		if ((u8)dst[i] != FILL)
			return false;
	return true;
}

/* the bytes of a write: count bytes, none of them a terminator */
static char *user_bytes(size_t count)
{
	char *src = malloc(count ? count : 1);

	for (size_t i = 0; i < count; i++)
		src[i] = (char)('0' + i % 10);
	return src;
}

static void one(size_t size, size_t count)
{
	char *dst = malloc(size);
	char *src = user_bytes(count);
	bool taken;
	int calls = cfu_calls;

	memset(dst, FILL, size);
	taken = _rtw_proc_write_str(dst, size, src, count);
	if (count < size) {
		if (!taken)
			fail(size, count, "a write that fits is refused");
		if (memcmp(dst, src, count))
			fail(size, count, "the written bytes are not in the buffer");
		if (dst[count] != '\0')
			fail(size, count, "no terminator at [count]");
		if (strlen(dst) != count)
			fail(size, count, "the string is not count bytes long");
	} else {
		if (taken)
			fail(size, count, "a write with no room for the terminator is taken");
		if (cfu_calls != calls || !untouched(dst, size))
			fail(size, count, "a refused write touched the buffer");
	}
	checks++;
	free(src);
	free(dst);
}

static void refused(size_t size, size_t count, bool null_src)
{
	char *dst = malloc(size);
	char *src = user_bytes(count);
	int calls = cfu_calls;

	memset(dst, FILL, size);
	cfu_fail = !null_src;
	if (_rtw_proc_write_str(dst, size, null_src ? NULL : src, count))
		fail(size, count, null_src ? "a NULL user pointer is taken"
				: "a failing copy is taken");
	if (null_src && (cfu_calls != calls || !untouched(dst, size)))
		fail(size, count, "a NULL user pointer touched the buffer");
	cfu_fail = false;
	checks++;
	free(src);
	free(dst);
}

/* the macro on the stack arrays the handlers declare */
static void arrays(void)
{
	char tmp[32];
	u8 utmp[8];
	char *src = user_bytes(sizeof(tmp));

	memset(tmp, FILL, sizeof(tmp));
	if (!rtw_proc_write_str(tmp, src, sizeof(tmp) - 1) ||
	    tmp[sizeof(tmp) - 1] != '\0')
		fail(sizeof(tmp), sizeof(tmp) - 1, "char array: not taken or not terminated");
	memset(tmp, FILL, sizeof(tmp));
	if (rtw_proc_write_str(tmp, src, sizeof(tmp)) || !untouched(tmp, sizeof(tmp)))
		fail(sizeof(tmp), sizeof(tmp), "char array: a full-size write is taken");
	if (!rtw_proc_write_str(utmp, src, sizeof(utmp) - 1) ||
	    utmp[sizeof(utmp) - 1] != '\0')
		fail(sizeof(utmp), sizeof(utmp) - 1, "u8 array: not taken or not terminated");
	if (rtw_proc_write_str(utmp, src, sizeof(utmp)))
		fail(sizeof(utmp), sizeof(utmp), "u8 array: a full-size write is taken");
	checks += 4;
	free(src);
}

int main(void)
{
	/* the buffer sizes of the handlers, and the smallest ones */
	static const size_t sizes[] = { 1, 2, 6, 8, 16, 32, 64, 80, 255, 256 };

	for (size_t i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++) {
		size_t size = sizes[i];
		const size_t counts[] = { 0, 1, size - 2, size - 1, size, size + 1, 4096 };

		for (size_t j = 0; j < sizeof(counts) / sizeof(counts[0]); j++)
			if (counts[j] <= size + 4096)	/* size - 2 wraps for size 1 */
				one(size, counts[j]);
		refused(size, 0, true);
		refused(size, size - 1, true);
		if (size > 1)	/* a copy of 0 bytes cannot fail */
			refused(size, size - 1, false);
	}
	arrays();
	printf("proc-write-test: %d checks passed\n", checks);
	return 0;
}
