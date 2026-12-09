// SPDX-License-Identifier: GPL-2.0
/*
 * CSCAN section parser tests: usage cscan_parse_test
 *
 * rtw_wx_cscan_parse() reads the sections of a CSCAN request (the Android
 * private scan command, through SIOCSIWSCAN or SIOCSIWPRIV) into the SSIDs
 * of a scan. Every byte of the request is the caller's. Whatever it sends,
 * the parse must stay inside the request, write no SSID longer than an SSID
 * is and no more SSIDs than a scan holds, and end.
 *
 * The request lies in a heap block of its own size and the scan parameters
 * in one of theirs, followed by a guard, so a read or write past either is
 * an ASan report; an alarm ends a parse that does not end.
 */
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef uint8_t u8;
typedef uint32_t u32;

#define _rtw_memcpy(d, s, n) memcpy((d), (s), (n))

/* include/rtw_cmd.h and include/wlan_bssdef.h; the Makefile checks them */
#define RTW_SSID_SCAN_AMOUNT 9
#define SSID_BYTES 32

typedef struct _NDIS_802_11_SSID {
	u32 SsidLength;
	u8 Ssid[SSID_BYTES];
} NDIS_802_11_SSID;

/* what the parser uses of the driver's struct, then a guard */
struct sitesurvey_parm {
	u8 ssid_num;
	NDIS_802_11_SSID ssid[RTW_SSID_SCAN_AMOUNT];
	u8 after[64];
};

#include "cscan_extract.h"

static unsigned long t_checks, t_failures;

#define CHECK(cond) \
	do { \
		t_checks++; \
		if (!(cond)) { \
			t_failures++; \
			fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond); \
		} \
	} while (0)

static void on_alarm(int sig)
{
	(void)sig;
	static const char m[] = "cscan_parse_test: a parse did not end\n";
	if (write(2, m, sizeof(m) - 1) < 0)
		_exit(3);
	_exit(3);
}

static const u8 zero_after[64];

/* parse n bytes of sections; the result is a heap block the caller frees */
static struct sitesurvey_parm *parse(const u8 *sections, int n)
{
	struct sitesurvey_parm *parm = calloc(1, sizeof(*parm));
	u8 *req = malloc(n ? n : 1);

	if (!parm || !req)
		exit(2);
	memcpy(req, sections, n);
	alarm(2);
	rtw_wx_cscan_parse(parm, req, n);
	alarm(0);
	free(req);
	CHECK(memcmp(parm->after, zero_after, sizeof(zero_after)) == 0);
	CHECK(parm->ssid_num <= RTW_SSID_SCAN_AMOUNT);
	return parm;
}

static int ssid_is(const struct sitesurvey_parm *p, int i, const char *s)
{
	size_t n = strlen(s);

	return p->ssid[i].SsidLength == n && memcmp(p->ssid[i].Ssid, s, n) == 0;
}

static int ssid_empty(const struct sitesurvey_parm *p, int i)
{
	static const NDIS_802_11_SSID z;

	return memcmp(&p->ssid[i], &z, sizeof(z)) == 0;
}

int main(void)
{
	struct sitesurvey_parm *p;
	u8 buf[512];
	int n, i, v;

	signal(SIGALRM, on_alarm);

	/* a request of every kind of section: the SSIDs, in order, nothing else */
	{
		static const u8 r[] = "S\x04" "abcd" "C\x06" "S\x00" "A\x01\x02" "P\x03\x04"
				      "H\x05\x06" "S\x03" "xyz" "T\x01";
		p = parse(r, sizeof(r) - 1);
		CHECK(p->ssid_num == 2);
		CHECK(ssid_is(p, 0, "abcd"));
		CHECK(ssid_is(p, 1, "xyz"));
		CHECK(ssid_empty(p, 2));
		free(p);
	}

	/* nothing after the header */
	p = parse((const u8 *)"", 0);
	CHECK(p->ssid_num == 0);
	free(p);

	/* an SSID of 32 bytes is one SSID */
	n = 0;
	buf[n++] = 'S';
	buf[n++] = SSID_BYTES;
	memset(buf + n, 'q', SSID_BYTES);
	n += SSID_BYTES;
	p = parse(buf, n);
	CHECK(p->ssid_num == 1);
	CHECK(p->ssid[0].SsidLength == SSID_BYTES);
	free(p);

	/* an SSID of 33 bytes ends the parse: what came before it stays */
	n = 0;
	memcpy(buf + n, "S\x01" "a", 3);
	n += 3;
	buf[n++] = 'S';
	buf[n++] = SSID_BYTES + 1;
	memset(buf + n, 'q', SSID_BYTES + 1);
	n += SSID_BYTES + 1;
	memcpy(buf + n, "S\x01" "b", 3);
	n += 3;
	p = parse(buf, n);
	CHECK(p->ssid_num == 1);
	CHECK(ssid_is(p, 0, "a"));
	CHECK(ssid_empty(p, 1));
	free(p);

	/* every length up to 255 with all its bytes there: none longer than 32 is taken */
	for (v = SSID_BYTES + 1; v <= 255; v++) {
		n = 0;
		buf[n++] = 'S';
		buf[n++] = (u8)v;
		memset(buf + n, 'q', v);
		n += v;
		p = parse(buf, n);
		CHECK(p->ssid_num == 0);
		CHECK(ssid_empty(p, 0) && ssid_empty(p, 1));
		free(p);
	}

	/* every length from 0x80 with fewer bytes left: the parse ends, reading nothing before the request */
	for (v = 0x80; v <= 0xff; v++) {
		n = 0;
		buf[n++] = 'S';
		buf[n++] = (u8)v;
		memcpy(buf + n, "S\x01" "a", 3);
		n += 3;
		p = parse(buf, n);
		CHECK(p->ssid_num == 0);
		free(p);
	}

	/* an SSID that runs past the end of the request is not taken */
	p = parse((const u8 *)"S\x05" "ab", 4);
	CHECK(p->ssid_num == 0);
	CHECK(ssid_empty(p, 0));
	free(p);

	/* a length byte with nothing after it */
	p = parse((const u8 *)"S", 1);
	CHECK(p->ssid_num == 0);
	free(p);

	/* ten SSIDs: a scan holds nine */
	n = 0;
	for (i = 0; i < RTW_SSID_SCAN_AMOUNT + 1; i++) {
		buf[n++] = 'S';
		buf[n++] = 2;
		buf[n++] = 'a' + i;
		buf[n++] = 'a' + i;
	}
	p = parse(buf, n);
	CHECK(p->ssid_num == RTW_SSID_SCAN_AMOUNT);
	CHECK(ssid_is(p, 0, "aa"));
	CHECK(ssid_is(p, RTW_SSID_SCAN_AMOUNT - 1, "ii"));
	free(p);

	/* a section the driver does not know ends the parse */
	p = parse((const u8 *)"S\x01" "a" "Z" "S\x01" "b", 7);
	CHECK(p->ssid_num == 1);
	CHECK(ssid_is(p, 0, "a"));
	free(p);

	/* fixed-width sections cut short at the end of the request */
	p = parse((const u8 *)"S\x01" "a" "A\x01", 5);
	CHECK(p->ssid_num == 1);
	free(p);
	p = parse((const u8 *)"S\x01" "a" "C", 4);
	CHECK(p->ssid_num == 1);
	free(p);

	printf("cscan_parse_test: %lu checks, %lu failures\n", t_checks, t_failures);
	return t_failures ? 1 : 0;
}
