// SPDX-License-Identifier: GPL-2.0
/*
 * The word scans of proc_set_sec_cam() and proc_set_kfree_bb_gain()
 * (os_dep/linux/rtw_proc.c), cut out of the source file: a command word
 * scans back as itself, and a longer word that starts with a command does
 * not scan to any command, so a mistyped word runs nothing.
 */
#include <stdio.h>
#include <string.h>

#include "scan_extract.h"

static unsigned long checks, failures;

#define CHECK(cond, ...) do {						\
	checks++;							\
	if (!(cond)) {							\
		failures++;						\
		fprintf(stderr, "FAIL %s:%d: %s: ", __FILE__, __LINE__, #cond); \
		fprintf(stderr, __VA_ARGS__);				\
		fputc('\n', stderr);					\
	}								\
} while (0)

#define N(a) (sizeof(a) / sizeof((a)[0]))

/* what proc_set_sec_cam() compares the word with, DBG_SEC_CAM_MOVE included */
static const char *const cam_cmds[] = { "c", "wfc", "sw", "cdk", "sgd", "rsd" };
/* what proc_set_kfree_bb_gain() compares the word with, 5 GHz included */
static const char *const kfree_cmds[] = { "2G", "5GLB1", "5GLB2", "5GMB1", "5GMB2", "5GHB" };
/* tails behind a command word: one, two and many more characters */
static const char *const tails[] = { "x", "5", "0", "c", "55", "wfc", "5GLB1", "0123456789abcdefghijklm" };

static int listed(const char *const *cmds, size_t n, const char *w)
{
	size_t i;

	for (i = 0; i < n; i++)
		if (!strcmp(cmds[i], w))
			return 1;
	return 0;
}

int main(void)
{
	char in[64], w[64];
	size_t i, j;
	int num;

	for (i = 0; i < N(cam_cmds); i++) {
		/* the handler's buffer is 32 bytes: every input below is shorter */
		snprintf(in, sizeof(in), "%s 1 2", cam_cmds[i]);
		num = cam_scan(in, w, sizeof(w));
		CHECK(num == 3 && !strcmp(w, cam_cmds[i]), "sec_cam \"%s\": %d \"%s\"", in, num, w);
		for (j = 0; j < N(tails); j++) {
			snprintf(in, sizeof(in), "%s%s 1 2", cam_cmds[i], tails[j]);
			num = cam_scan(in, w, sizeof(w));
			CHECK(num < 1 || !listed(cam_cmds, N(cam_cmds), w),
			      "sec_cam \"%s\": scanned as the command \"%s\"", in, w);
		}
	}
	for (i = 0; i < N(kfree_cmds); i++) {
		num = kfree_scan(kfree_cmds[i], w, sizeof(w));
		CHECK(num == 1 && !strcmp(w, kfree_cmds[i]), "kfree_bb_gain \"%s\": %d \"%s\"", kfree_cmds[i], num, w);
		for (j = 0; j < N(tails); j++) {
			snprintf(in, sizeof(in), "%s%s", kfree_cmds[i], tails[j]);
			num = kfree_scan(in, w, sizeof(w));
			CHECK(num != 1 || !listed(kfree_cmds, N(kfree_cmds), w),
			      "kfree_bb_gain \"%s\": scanned as the command \"%s\"", in, w);
		}
	}
	printf("%lu checks, %lu failures\n", checks, failures);
	return failures != 0;
}
