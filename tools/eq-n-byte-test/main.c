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
#include "pqs_extract.h"
#include "trk_extract.h"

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

/*
 * ParseQualifiedString() on a line in a block of its exact size (terminator
 * included), from start, into a destination block of exactly out_size bytes:
 * the result, where it leaves the start, and what it copied.
 */
static void pqs(const char *line, u32 start, u32 out_size, char l, char r,
		int want, u32 want_start, const char *want_out)
{
	char *in = (char *)exact(line, strlen(line) + 1);
	char *out = malloc(out_size ? out_size : 1);
	u32 at = start;
	BOOLEAN got;

	if (!out)
		exit(2);
	memset(out, 'x', out_size);
	got = ParseQualifiedString(in, &at, out, out_size, l, r);
	cases++;
	if (!!got != !!want || at != want_start || (want && strcmp(out, want_out)) ||
	    (!want && out_size && out[0] != 'x')) {
		fails++;
		printf("FAIL ParseQualifiedString(\"%s\", %u, %u bytes, '%c', '%c'): got %d at %u, want %d at %u\n",
		       line, start, out_size, l, r, got, at, want, want_start);
	}
	free(in);
	free(out);
}

static void test_pqs(void)
{
	/* the fields of a table label, one after the other, as the limit file parser reads them */
	pqs(" 2.4G, 20M, 1T, CCK,", 0, 10, ' ', ',', 1, 6, "2.4G");
	pqs(" 2.4G, 20M, 1T, CCK,", 6, 10, ' ', ',', 1, 11, "20M");
	pqs(" 2.4G, 20M, 1T, CCK,", 15, 10, ' ', ',', 1, 20, "CCK");
	pqs("#5# FCC", 0, 10, '#', '#', 1, 3, "5");
	pqs("[OFDM][0] { 1, 2 }", 0, 10, '[', ']', 1, 6, "OFDM");
	pqs("[]", 0, 1, '[', ']', 1, 2, "");

	/* a field needs room for its terminator: 9 characters fit into 10 bytes, 10 do not */
	pqs(" 123456789,", 0, 10, ' ', ',', 1, 11, "123456789");
	pqs(" 1234567890,", 0, 10, ' ', ',', 0, 11, "");
	pqs(" 2.4GGGGGGGGGGGGGGGGGGGGGGGGGGGGGGGGGGGGGGG,", 0, 10, ' ', ',', 0, 43, "");
	pqs("[x]", 0, 1, '[', ']', 0, 2, "");
	pqs("[x]", 0, 0, '[', ']', 0, 2, "");

	/* no left qualifier: the start stays; no right qualifier: it stops at the terminator */
	pqs("2.4G,", 0, 10, ' ', ',', 0, 0, "");
	pqs("", 0, 10, '[', ']', 0, 0, "");
	pqs("[OFDM", 0, 10, '[', ']', 0, 5, "");
	pqs("[", 0, 10, '[', ']', 0, 1, "");
	/* called again where a failed call stopped, as a caller that ignores the result would */
	pqs("[OFDM", 5, 10, '[', ']', 0, 5, "");
}

/*
 * phy_ParseTxPwrTrackLine() on a line in a block of its exact size, into
 * destinations of the sizes the driver's parser has: the result and, for a
 * line that is taken, its six fields.
 */
static void trk(const char *line, int want, const char *band, const char *path, const char *sign,
		const char *rate, const char *chnl, const char *data)
{
	char *in = (char *)exact(line, strlen(line) + 1);
	char *b = calloc(1, 5), *p = calloc(1, 5), *s = calloc(1, 5);
	char *r = calloc(1, 10), *c = calloc(1, 5), *d = calloc(1, 300);
	BOOLEAN got;

	if (!b || !p || !s || !r || !c || !d)
		exit(2);
	got = phy_ParseTxPwrTrackLine(in, b, p, s, r, 10, c, 5, d, 300);
	cases++;
	if (!!got != !!want || (want && (strcmp(b, band) || strcmp(p, path) || strcmp(s, sign) ||
					 strcmp(r, rate) || strcmp(c, chnl) || strcmp(d, data)))) {
		fails++;
		printf("FAIL phy_ParseTxPwrTrackLine(\"%.60s\"): got %d [%s][%s][%s][%s][%s]{%.20s}, want %d\n",
		       line, got, b, p, s, r, c, d, want);
	}
	free(in); free(b); free(p); free(s); free(r); free(c); free(d);
}

static void test_trk(void)
{
	char longline[400];

	/* a 2.4G line has no channel group, with or without the " = " */
	trk("[2G][A][+][CCK] = { 0, 1, 1, 2 }", 1, "2G", "A", "+", "CCK", "", " 0, 1, 1, 2 ");
	trk("[2G][B][-][ALL]{0,1}", 1, "2G", "B", "-", "ALL", "", "0,1");
	/* a 5G line has one */
	trk("[5G][A][+][ALL][0] = { 1, 2 }", 1, "5G", "A", "+", "ALL", "0", " 1, 2 ");
	trk("[5G][D][-][ALL][3]{7}", 1, "5G", "D", "-", "ALL", "3", "7");
	/* a group that does not fit its 5 bytes: the line is taken with no group, which matches no 5G table */
	trk("[5G][A][+][ALL][12345] = { 1 }", 1, "5G", "A", "+", "ALL", "", " 1 ");

	/* no rate, no values, values without an end, a rate or values that do not fit */
	trk("[2G][A][+] = { 0, 1 }", 0, "", "", "", "", "", "");
	trk("[2G][A][+][CCK]", 0, "", "", "", "", "", "");
	trk("[2G][A][+][CCK] = ", 0, "", "", "", "", "", "");
	trk("[2G][A][+][CCK] = { 0, 1", 0, "", "", "", "", "", "");
	trk("[2G][A][+][CCK][0", 0, "", "", "", "", "", "");
	trk("[2G][A][+][CCKCCKCCKC] = { 0 }", 0, "", "", "", "", "", "");
	memset(longline, '1', sizeof(longline));
	memcpy(longline, "[2G][A][+][CCK] = {", 19);
	longline[sizeof(longline) - 2] = '}';
	longline[sizeof(longline) - 1] = '\0';
	trk(longline, 0, "", "", "", "", "", "");

	/* too short for the fixed places, or not a table line */
	trk("", 0, "", "", "", "", "", "");
	trk("[2G][A][+", 0, "", "", "", "", "", "");
	trk("x2G][A][+][CCK] = { 0 }", 0, "", "", "", "", "", "");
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

	test_pqs();
	test_trk();

	if (fails) {
		printf("eq-n-byte-test: %u of %u cases failed\n", fails, cases);
		return 1;
	}
	printf("eq-n-byte-test: %u cases passed\n", cases);
	return 0;
}
