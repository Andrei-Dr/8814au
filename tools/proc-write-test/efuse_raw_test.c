// SPDX-License-Identifier: GPL-2.0
/*
 * Test of the "realraw" and "btrealraw" commands of rtw_mp_efuse_get() (the
 * efuse_get private ioctl), their branches cut out of
 * os_dep/linux/ioctl_linux.c whole, and of rtw_efuse_dump_page(), the page of
 * a dump the four paged efuse commands print.
 *
 * A raw dump is longer than one reply: the caller repeats the command and
 * gets the next page each time. Each call, as the handler does, gets a heap
 * block of EFUSE_BT_MAX_MAP_LEN bytes for the raw map and frees it at its
 * end, here with free(): ASan ends the run on the free of a pointer that is
 * not the block's start, and on a byte read past the map or written past
 * the reply block (IW_PRIV_SIZE_MASK bytes).
 */
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* the driver prints with sprintf(); macOS marks it deprecated */
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef struct adapter *PADAPTER;

/* include/uapi/linux/wireless.h */
#define IW_PRIV_SIZE_MASK	0x07FF

/* include/rtw_efuse.h, include/osdep_service.h, include/rtw_debug.h */
#define EFUSE_WIFI			0
#define EFUSE_BT			1
#define TYPE_EFUSE_REAL_CONTENT_LEN	2
#define EFUSE_BT_MAX_MAP_LEN		1024
#define _FALSE				0
#define _FAIL				0
#define _SUCCESS			1
#define RTW_INFO(...)			do { } while (0)
#define _rtw_memset(p, c, n)		memset(p, c, n)
#define rtw_mfree(p, n)			free(p)

static u16 real_len;
static int reads;

static void EFUSE_GetEfuseDefinition(PADAPTER a, u8 efusetype, u8 type, void *out, int test)
{
	(void)a; (void)efusetype; (void)test;
	if (type == TYPE_EFUSE_REAL_CONTENT_LEN)
		*(u16 *)out = real_len;
}

static u8 map_byte(u32 i)
{
	return (u8)(i * 7 + (i >> 8));
}

static u8 rtw_efuse_access(PADAPTER a, u8 write, u16 addr, u16 cnts, u8 *data)
{
	u32 i;

	(void)a; (void)write;
	for (i = 0; i < cnts; i++)
		data[i] = map_byte(addr + i);
	reads++;
	return _SUCCESS;
}

/* the HALMAC build reads the BT map with it; this one does not */
static u8 __attribute__((unused)) rtw_efuse_bt_access(PADAPTER a, u8 write, u16 addr, u16 cnts, u8 *data)
{
	return rtw_efuse_access(a, write, addr, cnts, data);
}

static void rtw_write8(PADAPTER a, u32 addr, u8 v)
{
	(void)a; (void)addr; (void)v;
}

#include "efuse_raw_extract.h"

static int checks;

static void fail(const char *cmd, int call, const char *what)
{
	printf("FAIL %s call %d: %s\n", cmd, call, what);
	exit(1);
}

/* the page of map (map_len bytes) from byte shift on, as the commands print it */
static void expect_page(char *out, const u8 *map, u32 map_len, u32 shift, u32 page)
{
	u32 cnt = map_len - shift, i, j;
	char *p = out;

	if (cnt > page)
		cnt = page;
	p += sprintf(p, "\n");
	for (i = 0; i < cnt; i += 16) {
		p += sprintf(p, "0x%02x\t", shift + i);
		for (j = 0; j < 16 && i + j < cnt; j++)
			p += sprintf(p, j == 8 ? "\t%02X " : "%02X ", map[shift + i + j]);
		p += sprintf(p, "\n");
	}
	if (shift + cnt < map_len)
		sprintf(p, "\t...more (left:%u/%u)\n", map_len - (shift + cnt), map_len);
}

typedef int (*efuse_cmd)(PADAPTER, char *, u8 *);

/* three calls of one command: page 0, page 1, page 0 again; each its own map block */
static void pages(const char *name, efuse_cmd cmd)
{
	static const u32 shifts[] = { 0, 512, 0 };
	u8 *map = malloc(EFUSE_BT_MAX_MAP_LEN);
	char *want = malloc(IW_PRIV_SIZE_MASK);
	u32 i;
	int call;

	real_len = EFUSE_BT_MAX_MAP_LEN;
	for (i = 0; i < EFUSE_BT_MAX_MAP_LEN; i++)
		map[i] = map_byte(i);
	for (call = 0; call < 3; call++) {
		u8 *rawdata = malloc(EFUSE_BT_MAX_MAP_LEN);
		char *extra = malloc(IW_PRIV_SIZE_MASK);

		memset(extra, 0, IW_PRIV_SIZE_MASK);
		strcpy(extra, name);
		/* the call frees rawdata */
		if (cmd(NULL, extra, rawdata))
			fail(name, call, "the command failed");
		expect_page(want, map, EFUSE_BT_MAX_MAP_LEN, shifts[call], 0x200);
		if (strlen(extra) >= IW_PRIV_SIZE_MASK || strcmp(extra, want))
			fail(name, call, "the reply is not the page of the map that call is for");
		free(extra);
		checks++;
	}
	free(want);
	free(map);
}

#ifdef RTW_EFUSE_DUMP_PAGE
/* the page helper over every map length around the page size, the map a heap block of its exact size */
static void dump_page(u32 map_len, u8 order_in)
{
	u8 *map = malloc(map_len ? map_len : 1);
	char *extra = malloc(IW_PRIV_SIZE_MASK);
	char *want = malloc(IW_PRIV_SIZE_MASK);
	u8 order = order_in;
	u32 shift = RTW_EFUSE_DUMP_PAGE * order_in, i;

	if (shift >= map_len)
		shift = 0;
	for (i = 0; i < map_len; i++)
		map[i] = map_byte(i);
	memset(extra, 0x5a, IW_PRIV_SIZE_MASK);
	rtw_efuse_dump_page(extra, map, (u16)map_len, &order);
	expect_page(want, map, map_len, shift, RTW_EFUSE_DUMP_PAGE);
	if (strcmp(extra, want))
		fail("dump_page", (int)map_len, "the page is not the map's bytes from its start");
	if (order != (shift + RTW_EFUSE_DUMP_PAGE < map_len ? shift / RTW_EFUSE_DUMP_PAGE + 1 : 0))
		fail("dump_page", (int)map_len, "the next page is not the one after this, or 0 after the last");
	checks++;
	free(want);
	free(extra);
	free(map);
}
#endif

int main(void)
{
	pages("realraw", efuse_get_realraw);
	pages("btrealraw", efuse_get_btrealraw);
	if (reads != 6)
		fail("realraw", reads, "a call did not read the map");
#ifdef RTW_EFUSE_DUMP_PAGE
	{
		static const u32 lens[] = { 0, 1, 15, 16, 17, 511, 512, 513, 1000, 1023, 1024 };
		u32 i;
		u8 o;

		for (i = 0; i < sizeof(lens) / sizeof(lens[0]); i++)
			for (o = 0; o < 4; o++)
				dump_page(lens[i], o);
		dump_page(1024, 255);
	}
#endif
	printf("efuse-raw-test: %d checks, 0 failures\n", checks);
	return 0;
}
