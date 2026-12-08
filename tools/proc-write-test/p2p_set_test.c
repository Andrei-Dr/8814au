// SPDX-License-Identifier: GPL-2.0
/*
 * Test of rtw_p2p_set_str(), cut out of os_dep/linux/ioctl_linux.c: the rule
 * that makes a "p2p_set" command a string inside the length its caller
 * states, before the dispatcher compares it with its command names, takes a
 * name's length off the stated length and hands the rest to a handler.
 *
 * The block is a heap block of the size the private ioctl declares, filled
 * with the caller's bytes to its end and with no terminator in it, as the
 * kernel hands it over: ASan ends the run on a byte read or written past it.
 * The names and what the dispatcher takes off for each are read out of the
 * source (p2p_set_names.h).
 */
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint16_t u16;

#include "p2p_set_extract.h"

static const struct {
	const char *name;
	unsigned int n;		/* characters compared */
	unsigned int off;	/* taken off the stated length */
} names[] = {
#include "p2p_set_names.h"
};

#define NNAMES (sizeof(names) / sizeof(names[0]))

static int checks;

static void fail(const char *name, unsigned int length, const char *what)
{
	printf("FAIL %s length=%u: %s\n", name, length, what);
	exit(1);
}

/* the block as the kernel fills it: the name, then bytes that are no terminator */
static char *block(const char *name)
{
	char *extra = malloc(RTW_P2P_SET_SIZE);

	memset(extra, '7', RTW_P2P_SET_SIZE);
	memcpy(extra, name, strlen(name));
	return extra;
}

static void one(unsigned int k, unsigned int length)
{
	char *extra = block(names[k].name);
	int err = rtw_p2p_set_str(extra, (u16)length);
	unsigned int left;

	checks++;
	if (length == 0 || length > RTW_P2P_SET_SIZE) {
		if (err != -EINVAL)
			fail(names[k].name, length, "a length of 0 or past the block is taken");
		free(extra);
		return;
	}
	if (err)
		fail(names[k].name, length, "a command inside the block is refused");
	if (strlen(extra) > length - 1)
		fail(names[k].name, length, "the string does not end inside the stated length");
	/* what the dispatcher does next, for the name that matches */
	if (!memcmp(extra, names[k].name, names[k].n)) {
		if (names[k].n != strlen(names[k].name))
			fail(names[k].name, length, "the dispatcher compares another count than the name's length");
		if (length < names[k].off)
			fail(names[k].name, length, "the length goes below 0 when the name is taken off");
		left = length - names[k].off;
		/*
		 * The handlers of the names that also have the terminator
		 * taken off write one at the length they are handed.
		 */
		if (names[k].off > names[k].n) {
			if (names[k].n + left >= RTW_P2P_SET_SIZE)
				fail(names[k].name, length, "the handler's terminator lies past the block");
			if (extra[names[k].n + left] != '\0')
				fail(names[k].name, length, "the handler's terminator is not the string's");
			extra[names[k].n + left] = '\0';
		}
	}
	free(extra);
}

int main(void)
{
	unsigned int k, length;

	for (k = 0; k < NNAMES; k++) {
		for (length = 0; length <= RTW_P2P_SET_SIZE + 2; length++)
			one(k, length);
		one(k, 4096);
		one(k, 65535);
	}
	printf("p2p-set-test: %d checks, 0 failures\n", checks);
	return 0;
}
