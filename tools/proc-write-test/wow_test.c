// SPDX-License-Identifier: GPL-2.0
/*
 * Test of rtw_wowlan_parser_pattern_cmd() (core/rtw_wlan_util.c), cut out of
 * the driver's source: the parser the wowlan pattern proc writer hands its
 * string to.
 *
 * The rule: a pattern of up to MAX_WKFM_PATTERN_SIZE bytes, masked bytes
 * included, is taken with its length; a longer one is refused, and no byte
 * past the pattern's content or mask array is written.
 *
 * The content and the mask are heap blocks of their exact size in the
 * driver's struct, so that ASan ends the run on a write past either.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>

typedef unsigned char u8;
#define _TRUE 1
#define _FALSE 0
#define RTW_ERR(...) do { } while (0)

#define MAX_WKFM_SIZE		16	/* include/rtw_pwrctrl.h, checked by the Makefile */
#define MAX_WKFM_PATTERN_SIZE	128

static int hexstr2bin(const char *hex, u8 *buf, size_t len)
{
	for (size_t i = 0; i < len; i++) {
		unsigned int v;

		if (sscanf(hex + 2 * i, "%2x", &v) != 1)
			return -1;
		buf[i] = (u8)v;
	}
	return 0;
}

#include "wow_extract.h"

static int checks;

/* n positions: the first n - 1 masked when masked, the last one a hex byte */
static bool parse(int n, bool masked, int *len)
{
	size_t sz = (size_t)n * 3 + 1;
	char *s = malloc(sz), *p = s;
	char *content = malloc(MAX_WKFM_PATTERN_SIZE);
	char *mask = calloc(1, MAX_WKFM_SIZE);
	bool ok;

	for (int i = 0; i < n; i++)
		p += snprintf(p, sz - (size_t)(p - s), i ? ":%s" : "%s",
			      (masked && i < n - 1) ? "-" : "AB");
	*len = -1;
	ok = rtw_wowlan_parser_pattern_cmd((u8 *)s, content, len, mask);
	free(mask);
	free(content);
	free(s);
	return ok;
}

static void expect(int n, bool masked)
{
	int len;
	bool ok = parse(n, masked, &len);

	if (n <= MAX_WKFM_PATTERN_SIZE && (!ok || len != n)) {
		printf("FAIL %d %s positions: refused or length %d\n", n,
		       masked ? "masked" : "hex", len);
		exit(1);
	}
	if (n > MAX_WKFM_PATTERN_SIZE && ok) {
		printf("FAIL %d %s positions: a pattern longer than %d bytes is taken\n",
		       n, masked ? "masked" : "hex", MAX_WKFM_PATTERN_SIZE);
		exit(1);
	}
	checks++;
}

int main(void)
{
	static const int n[] = { 1, 2, MAX_WKFM_PATTERN_SIZE - 1, MAX_WKFM_PATTERN_SIZE,
				 MAX_WKFM_PATTERN_SIZE + 1, 2 * MAX_WKFM_PATTERN_SIZE };

	for (size_t i = 0; i < sizeof(n) / sizeof(n[0]); i++) {
		expect(n[i], false);
		expect(n[i], true);
	}
	printf("wow-pattern-test: %d checks passed\n", checks);
	return 0;
}
