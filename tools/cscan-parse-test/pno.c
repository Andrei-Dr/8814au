// SPDX-License-Identifier: GPL-2.0
/*
 * PNO SSID list parser tests: usage pno_tlv_test
 *
 * rtw_parse_ssid_list_tlv() (CONFIG_PNO_SUPPORT) reads the SSID sections of
 * an Android PNOSETUP command, each a letter, a length byte and that many
 * bytes, into a table of max entries. Every byte is the caller's: the parse
 * must stay inside the command, take no SSID longer than an SSID is and no
 * more than the table holds, and fail what it cannot take.
 *
 * The command and the table are heap blocks of their exact size, so a read
 * or write past either is an ASan report.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t u8;
typedef uint32_t u32;

#define RTW_INFO(...) do { } while (0)

/* include/wifi.h and include/rtw_pwrctrl.h; the Makefile checks them */
#define WLAN_SSID_MAXLEN 32
typedef struct pno_ssid {
	u32 SSID_len;
	u8 SSID[32];
} pno_ssid_t;

#include "pno_extract.h"

static unsigned long t_checks, t_failures;

#define CHECK(cond) \
	do { \
		t_checks++; \
		if (!(cond)) { \
			t_failures++; \
			fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond); \
		} \
	} while (0)

#define MAX 4

static pno_ssid_t *table;
static int left, used;

/* parse n bytes into a table of MAX entries; used is how far the parse got */
static int parse(const u8 *bytes, int n)
{
	char *req = malloc(n ? n : 1);
	char *pos = req;
	int ret;

	if (!req)
		exit(2);
	memcpy(req, bytes, n);
	memset(table, 0, sizeof(*table) * MAX);
	left = n;
	ret = rtw_parse_ssid_list_tlv(&pos, table, MAX, &left);
	used = (int)(pos - req);
	free(req);
	return ret;
}

int main(void)
{
	u8 buf[512];
	int n, i, v;

	table = malloc(sizeof(*table) * MAX);
	if (!table)
		return 2;

	/* SSIDs, a broadcast one among them, up to the next section */
	n = parse((const u8 *)"S\x03" "abc" "S\x00" "S\x01" "z" "T\x09", 12);
	CHECK(n == 3);
	CHECK(table[0].SSID_len == 3 && memcmp(table[0].SSID, "abc", 3) == 0);
	CHECK(table[1].SSID_len == 0);
	CHECK(table[2].SSID_len == 1 && table[2].SSID[0] == 'z');
	CHECK(used == 10 && left == 2);

	/* a table's worth, to the end of the command */
	n = 0;
	for (i = 0; i < MAX; i++) {
		buf[n++] = 'S';
		buf[n++] = 1;
		buf[n++] = 'a' + i;
	}
	CHECK(parse(buf, n) == MAX);
	CHECK(table[MAX - 1].SSID[0] == 'a' + MAX - 1);
	CHECK(left == 0);

	/* one more than the table holds */
	buf[n++] = 'S';
	buf[n++] = 1;
	buf[n++] = 'q';
	CHECK(parse(buf, n) == -1);
	/* two more */
	buf[n++] = 'S';
	buf[n++] = 1;
	buf[n++] = 'r';
	CHECK(parse(buf, n) == -1);

	/* an SSID of 32 bytes is taken, 33 up to 255 are not, all bytes there */
	for (v = WLAN_SSID_MAXLEN; v <= 255; v++) {
		n = 0;
		buf[n++] = 'S';
		buf[n++] = (u8)v;
		memset(buf + n, 'q', v);
		n += v;
		CHECK(parse(buf, n) == (v == WLAN_SSID_MAXLEN ? 1 : -1));
	}

	/* a length past the end of the command */
	CHECK(parse((const u8 *)"S\x05" "ab", 4) == -1);
	/* a section letter with no length after it */
	CHECK(parse((const u8 *)"S\x01" "a" "S", 4) == -1);
	CHECK(parse((const u8 *)"S", 1) == -1);
	/* nothing */
	CHECK(parse((const u8 *)"", 0) == 0);

	free(table);
	printf("pno_tlv_test: %lu checks, %lu failures\n", t_checks, t_failures);
	return t_failures ? 1 : 0;
}
