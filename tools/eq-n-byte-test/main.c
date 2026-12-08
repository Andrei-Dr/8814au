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

typedef void *PADAPTER;
#define GetLineFromBuffer(buffer)	strsep(&buffer, "\r\n")
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"
#include "dec_extract.h"
#pragma GCC diagnostic pop

/* the file rtw_efuse_file_read() reads, and what it needs around it */
static const char *file_text;
static size_t file_len;

static int rtw_readable_file_sz_chk(const void *path, u32 sz)
{
	(void)path;
	return file_len <= sz;
}

static int rtw_retrieve_from_file(const void *path, void *buf, u32 sz)
{
	size_t n = file_len < sz ? file_len : sz;

	(void)path;
	memcpy(buf, file_text, n);
	return (int)n;
}

static void *rtw_zmalloc(u32 sz)
{
	/* the driver's block is exactly this size */
	return calloc(1, sz);
}

#define rtw_mfree(p, sz)	free(p)
#define RTW_ERR(...)		do {} while (0)
#define RTW_WARN(...)		do {} while (0)
#define RTW_DBG(...)		do {} while (0)
#define RTW_INFO(...)		do {} while (0)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"
#include "efr_extract.h"

/* phy_StoreSwingTable() (hal/hal_com_phycfg.c): the values of a TX power tracking line into their table */
#include "swg_extract.h"
#pragma GCC diagnostic pop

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

/*
 * The encoding phy_DecryptBBPgParaFile() undoes: byte j of the i-th line that
 * is not empty holds 158 - plain + (i + j) * 3 % 128 (mod 256). The lines of
 * plain are separated by sep ("\n" or "\r\n").
 */
static size_t encode(char *dst, const char *const *lines, int n, const char *sep)
{
	size_t at = 0, j;
	int i, k = 0;

	for (i = 0; i < n; i++) {
		for (j = 0; lines[i][j]; j++)
			dst[at++] = (char)(u8)(158 - (u8)lines[i][j] + (k + j) * 3 % 128);
		if (lines[i][0])
			k++;
		if (i < n - 1) {
			memcpy(dst + at, sep, strlen(sep));
			at += strlen(sep);
		}
	}
	dst[at] = '\0';
	return at;
}

/*
 * The decoder on text of len bytes in a block of len + 2 (the terminator and
 * one more zero byte, as the driver's buffer has behind a file shorter than
 * it): the result, and for a file it takes, the decoded text.
 */
static void dec_spare(const char *text, size_t len, int want, const char *want_text, const char *what)
{
	char *buf = calloc(1, len + 2);
	BOOLEAN got;

	if (!buf)
		exit(2);
	memcpy(buf, text, len);
	got = phy_DecryptBBPgParaFile(NULL, buf);
	cases++;
	if (!!got != !!want || (want && memcmp(buf, want_text, len))) {
		fails++;
		printf("FAIL phy_DecryptBBPgParaFile(%s): got %d, want %d\n", what, got, want);
	}
	free(buf);
}

/*
 * The decoder on text of len bytes in a block of exactly len + 1, as the
 * driver's buffer is when the file fills it to its last byte: the text is
 * decoded, the terminator behind it stays, and the decoded buffer can be cut
 * into lines as the parsers do.
 */
static void dec_exact(const char *text, size_t len, const char *want_text, int want_lines, const char *what)
{
	char *buf = malloc(len + 1), *p, *line;
	BOOLEAN got;
	int lines = 0;

	if (!buf)
		exit(2);
	memcpy(buf, text, len + 1);
	got = phy_DecryptBBPgParaFile(NULL, buf);
	cases++;
	if (!got || buf[len] != '\0' || memcmp(buf, want_text, len)) {
		fails++;
		printf("FAIL phy_DecryptBBPgParaFile(%s, exact block): got %d, terminator 0x%02x\n",
		       what, got, (u8)buf[len]);
		free(buf);
		return;
	}
	p = buf;
	for (line = GetLineFromBuffer(p); line != NULL; line = GetLineFromBuffer(p))
		lines++;
	cases++;
	if (lines != want_lines) {
		fails++;
		printf("FAIL phy_DecryptBBPgParaFile(%s, exact block): %d lines, want %d\n", what, lines, want_lines);
	}
	free(buf);
}

static void test_dec(void)
{
	static const char *const two[] = { "#[v2][Exact]#", "0xffff" };
	static const char *const gap[] = { "#[v2][Exact]#", "", "0xffff" };
	char enc[64];
	size_t n;

	/* files it decodes: the delimiters it cut at come back as '\n' */
	n = encode(enc, two, 2, "\n");
	dec_spare(enc, n, 1, "#[v2][Exact]#\n0xffff", "two lines");
	n = encode(enc, gap, 3, "\n");
	dec_spare(enc, n, 1, "#[v2][Exact]#\n\n0xffff", "an empty line between");
	n = encode(enc, two, 2, "\r\n");
	dec_spare(enc, n, 1, "#[v2][Exact]#\n\n0xffff", "CR LF");

	/* a file that fills the buffer, with and without a line end behind its last line */
	n = encode(enc, two, 2, "\n");
	dec_exact(enc, n, "#[v2][Exact]#\n0xffff", 2, "no line end at the end");
	n = encode(enc, two, 2, "\n");
	enc[n++] = '\n';
	enc[n] = '\0';
	dec_exact(enc, n, "#[v2][Exact]#\n0xffff\n", 3, "line end at the end");
	n = encode(enc, two, 2, "\r\n");
	enc[n++] = '\r';
	enc[n++] = '\n';
	enc[n] = '\0';
	dec_exact(enc, n, "#[v2][Exact]#\n\n0xffff\n\n", 5, "CR LF at the end");

	/* a byte that decodes below ' ' or above '~' has no entry in the map: refused */
	dec_spare("\x7f", 1, 0, "", "decodes to 127");
	dec_spare("\x1f", 1, 0, "", "decodes to 31");
	dec_spare("\xff", 1, 0, "", "decodes to 255");
	dec_spare("\x01", 1, 0, "", "decodes to 1");
	n = encode(enc, two, 2, "\n");
	enc[n - 1] = (char)(u8)(127 + (1 + 5) * 3);	/* line 1, byte 5: decodes to 127 */
	dec_spare(enc, n, 0, "", "last byte decodes out of range");
}

/*
 * rtw_efuse_file_read() on a file of len bytes: ntok tokens "00 11 22 ... ",
 * then '0' to the end of the file as one token with no line end behind it,
 * into a 64-byte mask.
 */
static void efr(size_t len, size_t ntok, int want, const char *what)
{
	char *text = malloc(len + 1);
	u8 mask[64], want_mask[64];
	size_t i;
	u8 got;

	if (!text)
		exit(2);
	memset(text, '0', len);
	text[len] = '\0';
	for (i = 0; i < len && i < 3 * ntok; i++)
		text[i] = i % 3 == 2 ? ' ' : "0123456789abcdef"[(i / 3) % 16];
	memset(want_mask, 0xee, sizeof(want_mask));
	for (i = 0; i < ntok && i < sizeof(want_mask); i++)
		want_mask[i] = (u8)(((i % 16) << 4) | (i % 16));
	if (ntok < sizeof(want_mask) && len > 3 * ntok)
		want_mask[ntok] = 0;
	file_text = text;
	file_len = len;
	memset(mask, 0xee, sizeof(mask));
	got = rtw_efuse_file_read(NULL, (u8 *)"mask", mask, sizeof(mask));
	cases++;
	if (!!got != !!want || (want && memcmp(mask, want_mask, sizeof(mask)))) {
		fails++;
		printf("FAIL rtw_efuse_file_read(%s, %zu bytes): got %d, want %d\n", what, len, got, want);
	}
	free(text);
}

static void test_efr(void)
{
	/* files that fit the 4096-byte buffer with its terminator */
	efr(192, 64, 1, "64 tokens");
	efr(4095, 64, 1, "fills all but the terminator");
	efr(4095, 40, 1, "fills all but the terminator, last token to the end");
	/* files that do not: refused, nothing read */
	efr(4096, 40, 0, "one byte too long, last token to the end");
	efr(4096, 64, 0, "one byte too long");
	efr(6000, 40, 0, "longer");
	/* too short to be a map */
	efr(90, 30, 0, "90 bytes");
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

/*
 * nval values "0, 1, 2, ..." stored into a table of size entries: the table
 * and the line are heap blocks of their exact size, and a table that gets
 * fewer values than it has entries keeps the rest as they were.
 */
static void swg(u32 size, u32 nval)
{
	u8 *table = malloc(size ? size : 1);
	char *line = malloc(nval * 5 + 1);
	char *p = line;
	/* an empty line is one value that is no number: it is stored as 0 */
	u32 i, kept = (nval ? nval : 1) < size ? (nval ? nval : 1) : size;

	*p = '\0';
	for (i = 0; i < nval; i++)
		p += snprintf(p, 6, i ? ",%3u" : "%3u", i);
	line = realloc(line, strlen(line) + 1);
	memset(table, 0xee, size ? size : 1);
	phy_StoreSwingTable(table, size, line);
	cases++;
	for (i = 0; i < size; i++) {
		if (table[i] != (i < kept ? (u8)i : 0xee)) {
			fails++;
			printf("FAIL swing table of %u entries, %u values: entry %u is %u\n", size, nval, i, table[i]);
			break;
		}
	}
	free(table);
	free(line);
}

static void test_swg(void)
{
	static const u32 sizes[] = { 1, 30, 61 };
	static const u32 nvals[] = { 0, 1, 2, 29, 30, 31, 60, 61, 62, 150, 300 };
	char line[] = "7,x,,9,300,-1";
	u8 table[8];
	size_t i, j;

	for (i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++)
		for (j = 0; j < sizeof(nvals) / sizeof(nvals[0]); j++)
			swg(sizes[i], nvals[j]);
	/* a table of no entries takes nothing */
	swg(0, 5);

	/* a value that is no number repeats the one before it; a value is stored in one byte */
	memset(table, 0xee, sizeof(table));
	phy_StoreSwingTable(table, sizeof(table), line);
	cases++;
	if (table[0] != 7 || table[1] != 7 || table[2] != 7 || table[3] != 9 || table[4] != (u8)300
	    || table[5] != 0xff || table[6] != 0xee || table[7] != 0xee) {
		fails++;
		printf("FAIL swing table: values that are no numbers\n");
	}
}

int main(void)
{
	size_t i, j;
	u8 *a, *b;

	test_swg();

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
	test_dec();
	test_efr();

	if (fails) {
		printf("eq-n-byte-test: %u of %u cases failed\n", fails, cases);
		return 1;
	}
	printf("eq-n-byte-test: %u cases passed\n", cases);
	return 0;
}
