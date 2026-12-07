// SPDX-License-Identifier: GPL-2.0
/*
 * Test of eqNByte() (hal/hal_com.c), cut out of the driver's source.
 *
 * The driver calls it with a string literal and the literal's length on one
 * side, and on the other a string of the power limit table or a line of a
 * parameter file, which can end before that length ("HT" against "OFDM",
 * 4). The rule: the result is that of a comparison of the first num bytes,
 * _FALSE for num 0, and no byte behind the first difference is read, so the
 * shorter string is read up to its terminator at most.
 *
 * Every string is copied into a heap block of its exact size, so that ASan
 * ends the run on a read past it.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef unsigned char u8;
typedef unsigned int u32;
typedef unsigned char BOOLEAN;
#define _TRUE 1
#define _FALSE 0

#include "eq_extract.h"

/* the literals of the driver's calls: each is passed with its own length */
static const char *const lit[] = {
	"CCK", "OFDM", "HT", "VHT",		/* rate section */
	"1T", "2T", "3T", "4T",			/* TX paths */
	"20M", "40M", "80M", "160M",		/* bandwidth */
	"2.4G", "5G",				/* band */
	"#[v1]", "#[v2]", "[Exact]#", "0xffff",	/* parameter files */
	"#[END]#", "#[2.4G]", "#[5G]", "START", "END",
};

/* what the other side can hold: the literals, and these */
static const char *const other[] = {
	"", "H", "V", "VH", "VHT2", "5", "2", "2.4", "2.4G ", "16", "160", "0",
	"#", "#[", "#[v", "#[END]", "#[END]#x", "STAR", "EN", "0xfff", "0xffff ",
};

#define NLIT (sizeof(lit) / sizeof(lit[0]))
#define NOTHER (sizeof(other) / sizeof(other[0]))

static unsigned int fails, cases;

/* a copy of the first len bytes of s in a block of exactly len bytes */
static u8 *exact(const char *s, size_t len)
{
	u8 *p = malloc(len ? len : 1);

	if (!p)
		exit(2);
	memcpy(p, s, len);
	return p;
}

static void expect(BOOLEAN got, int want, const char *what, const char *a, const char *b, u32 num)
{
	cases++;
	if (!!got != !!want) {
		fails++;
		printf("FAIL %s: \"%s\" \"%s\" %u: got %d, want %d\n", what, a, b, num, got, want);
	}
}

/* str against the literal l and its length, with str on either side */
static void pair(const char *str, const char *l)
{
	u32 num = strlen(l);
	u8 *s = exact(str, strlen(str) + 1);
	u8 *t = exact(l, num + 1);
	int want = strncmp(str, l, num) == 0;

	expect(eqNByte(s, t, num), want, "string first", str, l, num);
	expect(eqNByte(t, s, num), want, "literal first", l, str, num);
	expect(eqNByte(s, t, 0), 0, "count 0", str, l, 0);
	free(s);
	free(t);
}

int main(void)
{
	size_t i, j;
	u8 *a, *b;

	for (i = 0; i < NLIT; i++) {
		for (j = 0; j < NLIT; j++)
			pair(lit[j], lit[i]);
		for (j = 0; j < NOTHER; j++)
			pair(other[j], lit[i]);
	}

	/* bytes with no terminator: all num bytes are compared, and no more */
	a = exact("OFDM", 4);
	b = exact("OFDM", 4);
	expect(eqNByte(a, b, 4), 1, "no terminator", "OFDM", "OFDM", 4);
	b[3] = 'N';
	expect(eqNByte(a, b, 4), 0, "no terminator, last byte", "OFDM", "OFDN", 4);
	b[3] = 'M';
	b[0] = 'P';
	expect(eqNByte(a, b, 4), 0, "no terminator, first byte", "OFDM", "PFDM", 4);
	free(a);
	free(b);

	/* a byte that differs ends the comparison: one byte blocks are enough */
	a = exact("H", 1);
	b = exact("O", 1);
	expect(eqNByte(a, b, 4), 0, "first byte differs", "H", "O", 4);
	free(a);
	free(b);

	if (fails) {
		printf("eq-n-byte-test: %u of %u cases failed\n", fails, cases);
		return 1;
	}
	printf("eq-n-byte-test: %u cases passed\n", cases);
	return 0;
}
