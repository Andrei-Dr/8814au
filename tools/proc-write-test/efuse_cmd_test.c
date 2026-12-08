// SPDX-License-Identifier: GPL-2.0
/*
 * Test of rtw_efuse_cmd_from_user(), cut out of os_dep/linux/ioctl_linux.c:
 * the copy the two efuse private ioctls make of their command string into
 * the block the kernel sizes for the reply, IW_PRIV_SIZE_MASK bytes, whatever
 * length the caller states.
 *
 * The block is a heap block of exactly that size and the caller's bytes one
 * of exactly the stated length, so that ASan ends the run on a byte read or
 * written past either.
 */
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "shim.h"
#include "rtw_proc_write.h"

typedef uint16_t u16;

/* include/uapi/linux/wireless.h */
#define IW_PRIV_SIZE_MASK	0x07FF
struct iw_point {
	void *pointer;
	u16 length;
	u16 flags;
};

#include "efuse_cmd_extract.h"

#define FILL 0x5a

static int checks;

static void fail(unsigned int length, const char *what)
{
	printf("FAIL length=%u: %s\n", length, what);
	exit(1);
}

static void one(unsigned int length)
{
	char *extra = malloc(IW_PRIV_SIZE_MASK);
	char *src = malloc(length ? length : 1);
	struct iw_point wrqu = { .pointer = src, .length = (u16)length };
	int calls = cfu_calls, err;
	unsigned int i;

	memset(extra, FILL, IW_PRIV_SIZE_MASK);
	for (i = 0; i < length; i++)
		src[i] = (char)('a' + i % 26);
	err = rtw_efuse_cmd_from_user(extra, &wrqu);
	if (length < IW_PRIV_SIZE_MASK) {
		if (err)
			fail(length, "a command that fits is refused");
		if (memcmp(extra, src, length) || extra[length] != '\0' || strlen(extra) != length)
			fail(length, "the block does not hold the command as a string");
	} else {
		if (err != -E2BIG)
			fail(length, "a command with no room for its terminator is taken");
		if (cfu_calls != calls)
			fail(length, "a refused command was copied");
		for (i = 0; i < IW_PRIV_SIZE_MASK; i++)
			if ((unsigned char)extra[i] != FILL)
				fail(length, "a refused command touched the block");
	}
	checks++;
	free(src);
	free(extra);
}

/* the most bytes a read command prints, n characters each, fill the block and no more */
static void reply(unsigned int n, const char *fmt)
{
	char *extra = malloc(IW_PRIV_SIZE_MASK);
	char *p = extra;
	unsigned int i;

	if (RTW_EFUSE_REPLY_BYTES(n) * n + 1 > IW_PRIV_SIZE_MASK
	    || (RTW_EFUSE_REPLY_BYTES(n) + 1) * n + 1 <= IW_PRIV_SIZE_MASK)
		fail(n, "the count of bytes a reply holds is not the most that fit");
	*p = 0;
	for (i = 0; i < RTW_EFUSE_REPLY_BYTES(n); i++)
		p += snprintf(p, (size_t)(IW_PRIV_SIZE_MASK - (p - extra)), fmt, 0xa5);
	if (strlen(extra) != RTW_EFUSE_REPLY_BYTES(n) * n)
		fail(n, "a byte is not printed in the characters the bound counts");
	checks++;
	free(extra);
}

int main(void)
{
	static const unsigned int lengths[] = {
		0, 1, 2, 127, 128, 129, 1023, 1024, 1025,
		IW_PRIV_SIZE_MASK - 2, IW_PRIV_SIZE_MASK - 1, IW_PRIV_SIZE_MASK,
		IW_PRIV_SIZE_MASK + 1, 4095, 4096, 32768, 65534, 65535,
	};
	char *extra = malloc(IW_PRIV_SIZE_MASK);
	struct iw_point wrqu = { .pointer = NULL, .length = 16 };
	char src[16] = "rmap,00,2";
	unsigned int i;

	for (i = 0; i < sizeof(lengths) / sizeof(lengths[0]); i++)
		one(lengths[i]);

	/* a user pointer that is NULL or faults is an error, not a command */
	if (rtw_efuse_cmd_from_user(extra, &wrqu) != -EFAULT)
		fail(16, "a NULL user pointer is taken");
	wrqu.pointer = src;
	cfu_fail = true;
	if (rtw_efuse_cmd_from_user(extra, &wrqu) != -EFAULT)
		fail(16, "a failing copy is taken");
	cfu_fail = false;
	checks += 2;
	free(extra);

	/* the formats of the read commands */
	reply(5, "0x%02X ");
	reply(6, " 0x%02X ");

	printf("efuse-cmd-test: %d checks, 0 failures\n", checks);
	return 0;
}
