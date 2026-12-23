// SPDX-License-Identifier: GPL-2.0
/*
 * What a peer's HT operation element may leave in the copy the driver keeps
 * of it (see the Makefile). HT_info_handler() is the driver's own text
 * (extract.h), and so are the element's layout and the header an element is
 * handed over with (extract_types.h). The rest of the adapter is cut down to
 * the members the handler touches, with a guard on each side of the copy.
 *
 * What must hold:
 * - an element as long as the copy is stored whole, and marked as stored;
 * - an element shorter than the copy leaves nothing of the element that was
 *   stored before it: what a later reader finds is this element's, or zero;
 * - an element that does not fit the copy is not stored, marks nothing as
 *   stored and changes nothing, and nothing next to the copy is written;
 * - no element at all, or an interface that does not use HT, changes nothing.
 *
 * An element is built in a block of exactly its size, so a read outside the
 * element is a read outside the block, which the sanitizer stops. Every case
 * runs in a process of its own: a case the sanitizer stops is one failed
 * case, and the others still run.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

typedef uint8_t u8;

#define CONFIG_80211N_HT
#define _FALSE	0
#define _rtw_memset(dst, c, sz)		memset((dst), (c), (sz))
#define _rtw_memcpy(dst, src, sz)	memcpy((dst), (src), (sz))

#include "extract_types.h"

#define GUARD	0x5a
struct mlme_ext_info {
	u8 guard_before[8];
	u8 HT_info_enable;
	struct HT_info_element HT_info;
	u8 guard_after[8];
};
struct mlme_ext_priv { struct mlme_ext_info mlmext_info; };
struct ht_priv { u8 ht_option; };
struct mlme_priv { struct ht_priv htpriv; };
typedef struct _ADAPTER {
	struct mlme_ext_priv mlmeextpriv;
	struct mlme_priv mlmepriv;
} _adapter;

#include "extract.h"

static int failed;

#define CHECK(cond, ...) do { \
	if (!(cond)) { \
		failed++; \
		printf("FAIL %s:%d: ", __func__, __LINE__); \
		printf(__VA_ARGS__); \
		printf("\n"); \
	} \
} while (0)

#define COPY_LEN	sizeof(struct HT_info_element)
/* what the element stored before was filled with */
#define OLD	0xaa

static _adapter adapter;
static struct mlme_ext_info *info = &adapter.mlmeextpriv.mlmext_info;

/* an interface that uses HT and holds the element of an earlier peer, every byte of it OLD */
static void setup(void)
{
	memset(&adapter, 0, sizeof(adapter));
	memset(info->guard_before, GUARD, sizeof(info->guard_before));
	memset(info->guard_after, GUARD, sizeof(info->guard_after));
	memset(&info->HT_info, OLD, COPY_LEN);
	adapter.mlmepriv.htpriv.ht_option = 1;
}

/* hand the handler an element of @len bytes, each of them @fill, in a block of exactly that element */
static void element(unsigned int len, u8 fill)
{
	PNDIS_802_11_VARIABLE_IEs ie = malloc(2 + len);

	if (!ie)
		abort();
	ie->ElementID = 61;
	ie->Length = (u8)len;
	memset(ie->data, fill, len);
	HT_info_handler(&adapter, ie);
	free(ie);
}

static unsigned int count(u8 value)
{
	const u8 *p = (const u8 *)&info->HT_info;
	unsigned int i, n = 0;

	for (i = 0; i < COPY_LEN; i++)
		n += p[i] == value;
	return n;
}

static int guards_whole(void)
{
	unsigned int i;

	for (i = 0; i < sizeof(info->guard_before); i++)
		if (info->guard_before[i] != GUARD || info->guard_after[i] != GUARD)
			return 0;
	return 1;
}

static void whole_element(void)
{
	setup();
	element(COPY_LEN, 0x11);
	CHECK(info->HT_info_enable == 1, "an element that fits is not marked as stored");
	CHECK(count(0x11) == COPY_LEN, "an element that fits is not stored whole (%u of its bytes)", count(0x11));
	CHECK(guards_whole(), "storing an element wrote next to the copy");
}

/* every length below the copy's: the element's own bytes, then zero, and nothing of the one before */
static void short_element(void)
{
	unsigned int len;

	for (len = 0; len < COPY_LEN; len++) {
		setup();
		element(len, 0x11);
		CHECK(info->HT_info_enable == 1, "a short element is not marked as stored");
		CHECK(count(OLD) == 0, "a short element leaves %u bytes of the element stored before it", count(OLD));
		CHECK(count(0x11) == len && count(0) == COPY_LEN - len,
		      "a short element is stored as %u of its bytes and %u zero bytes", count(0x11), count(0));
		CHECK(guards_whole(), "storing a short element wrote next to the copy");
	}
}

/* every length above the copy's: the element stored before stays as it was, and is not newly marked */
static void element_too_long(void)
{
	unsigned int len;

	for (len = COPY_LEN + 1; len <= 255; len++) {
		setup();
		element(len, 0x11);
		CHECK(info->HT_info_enable == 0, "an element that does not fit is marked as stored");
		CHECK(count(OLD) == COPY_LEN, "an element that does not fit changed the stored one (%u bytes left)", count(OLD));
		CHECK(guards_whole(), "an element that does not fit wrote next to the copy");
	}
}

static void no_element_or_no_ht(void)
{
	setup();
	HT_info_handler(&adapter, NULL);
	CHECK(info->HT_info_enable == 0 && count(OLD) == COPY_LEN, "no element changed the stored one");

	setup();
	adapter.mlmepriv.htpriv.ht_option = _FALSE;
	element(COPY_LEN, 0x11);
	CHECK(info->HT_info_enable == 0 && count(OLD) == COPY_LEN, "an element is stored on an interface that does not use HT");
}

static const struct {
	const char *name;
	void (*fn)(void);
} cases[] = {
	{ "an element that fits", whole_element },
	{ "an element shorter than the copy", short_element },
	{ "an element that does not fit", element_too_long },
	{ "no element, or no HT", no_element_or_no_ht },
};

int main(void)
{
	unsigned int i, bad = 0, n = sizeof(cases) / sizeof(cases[0]);

	for (i = 0; i < n; i++) {
		pid_t pid;
		int st;

		fflush(stdout);
		pid = fork();
		if (pid < 0) {
			perror("fork");
			return 2;
		}
		if (pid == 0) {
			cases[i].fn();
			fflush(stdout);
			_exit(failed ? 1 : 0);
		}
		if (waitpid(pid, &st, 0) != pid || !WIFEXITED(st) || WEXITSTATUS(st) != 0) {
			printf("FAILED case: %s\n", cases[i].name);
			bad++;
		}
	}

	if (bad) {
		printf("ht-op-test: %u of %u cases FAILED\n", bad, n);
		return 1;
	}
	printf("ht-op-test: %u cases passed\n", n);
	return 0;
}
