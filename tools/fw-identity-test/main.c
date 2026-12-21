// SPDX-License-Identifier: GPL-2.0
/*
 * Tests of include/rtw_fw_identity.h: the firmware version as ethtool -i
 * shows it. See the Makefile.
 */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef uint16_t u16;

#include "rtw_fw_identity.h"

static unsigned long t_checks, t_failures;

#define CHECK(cond) \
	do { \
		t_checks++; \
		if (!(cond)) { \
			t_failures++; \
			fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
		} \
	} while (0)

#define FWVERS 32	/* ETHTOOL_FWVERS_LEN */

/* BUF as the driver gets it from ethtool: zeroed; then the rule */
static const char *shown(char *buf, size_t len, int ready, u16 ver, u16 sub)
{
	memset(buf, 0, len);
	rtw_fw_version_str(buf, len, ready, ver, sub);
	return buf;
}

/* one call whose arguments the compiler cannot fold into the header: this test's
 * short field is truncated on purpose, and a folded version of that call is what
 * a format analysis reads as an overflow of the field */
static __attribute__((noinline)) void into_short_field(char *buf, size_t len, u16 ver, u16 sub)
{
	rtw_fw_version_str(buf, len, 1, ver, sub);
}

int main(void)
{
	char buf[FWVERS], guard[8];

	/* a running firmware: its version, a dot, its sub-version, in decimal */
	CHECK(!strcmp(shown(buf, sizeof(buf), 1, 33, 1), "33.1"));
	CHECK(!strcmp(shown(buf, sizeof(buf), 1, 9, 12), "9.12"));
	CHECK(!strcmp(shown(buf, sizeof(buf), 1, 33, 0), "33.0"));
	CHECK(!strcmp(shown(buf, sizeof(buf), 1, 65535, 65535), "65535.65535"));

	/* none running: nothing, whatever an earlier load left behind */
	CHECK(!strcmp(shown(buf, sizeof(buf), 0, 33, 1), ""));
	CHECK(!strcmp(shown(buf, sizeof(buf), 0, 0, 0), ""));

	/* nothing of a text written before stays behind an empty answer */
	strcpy(buf, "stale");
	rtw_fw_version_str(buf, sizeof(buf), 0, 33, 1);
	CHECK(buf[0] == '\0');

	/* a field too short: what fits, terminated, and not a byte past it */
	memset(guard, 'x', sizeof(guard));
	into_short_field(guard, 4, 65535, 65535);
	CHECK(!memcmp(guard, "655\0xxxx", sizeof(guard)));

	/* no field at all: nothing is written */
	memset(guard, 'x', sizeof(guard));
	rtw_fw_version_str(guard, 0, 1, 33, 1);
	CHECK(!memcmp(guard, "xxxxxxxx", sizeof(guard)));

	printf("%lu checks, %lu failures\n", t_checks, t_failures);
	return t_failures != 0;
}
