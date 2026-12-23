// SPDX-License-Identifier: GPL-2.0
/*
 * User-space test of include/rtw_assoc_ies.h: the elements of a stored
 * association frame are what follows its header and fixed fields, and there
 * are none, and no place to read them from, when the frame is missing or
 * shorter than those.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t u8;
typedef uint32_t u32;

#include "rtw_assoc_ies.h"

static unsigned long t_checks, t_failures;

#define CHECK(cond) \
	do { \
		t_checks++; \
		if (!(cond)) { \
			t_failures++; \
			fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
		} \
	} while (0)

#define FILL 0xa5u

/* a frame of exactly len bytes on the heap: ASan sees a read past its end */
static u8 *frame_of(u32 len)
{
	u8 *f = malloc(len ? len : 1);

	if (!f) {
		perror("malloc");
		exit(2);
	}
	memset(f, FILL, len ? len : 1);
	return f;
}

/* what a report does with the elements: every byte of them is read */
static u32 read_all(const u8 *ies, u32 ies_len)
{
	u32 i, sum = 0;

	for (i = 0; i < ies_len; i++)
		sum += ies[i];
	return sum;
}

static void t_skip(u32 skip)
{
	const u32 need = 24 + skip;
	const u8 *ies;
	u32 ies_len, len;
	u8 *f;

	/* shorter than the header and the fixed fields, from no byte to one byte short */
	for (len = 0; len < need; len++) {
		f = frame_of(len);
		ies_len = 0xdeadbeef;
		ies = rtw_stored_frame_ies(f, len, skip, &ies_len);
		CHECK(ies == NULL);
		CHECK(ies_len == 0);
		free(f);
	}

	/* the header and the fixed fields and no more: no element, and where one would start */
	f = frame_of(need);
	ies_len = 0xdeadbeef;
	ies = rtw_stored_frame_ies(f, need, skip, &ies_len);
	CHECK(ies == f + need);
	CHECK(ies_len == 0);
	free(f);

	/* longer: what follows, all of it and no byte more */
	for (len = need + 1; len <= need + 300; len += len < need + 4 ? 1 : 37) {
		f = frame_of(len);
		ies_len = 0xdeadbeef;
		ies = rtw_stored_frame_ies(f, len, skip, &ies_len);
		CHECK(ies == f + need);
		CHECK(ies_len == len - need);
		if (ies == f + need && ies_len == len - need)
			CHECK(read_all(ies, ies_len) == FILL * ies_len);
		free(f);
	}

	/* no frame stored, whatever length stands beside it */
	ies_len = 0xdeadbeef;
	CHECK(rtw_stored_frame_ies(NULL, 0, skip, &ies_len) == NULL);
	CHECK(ies_len == 0);
	ies_len = 0xdeadbeef;
	CHECK(rtw_stored_frame_ies(NULL, need + 8, skip, &ies_len) == NULL);
	CHECK(ies_len == 0);
}

/* a request is kept when it is there and holds its header and what the report steps over */
static void t_stored(void)
{
	const u32 need = 24 + RTW_STORED_ASSOC_REQ_SKIP;
	u32 len;
	u8 *f;

	CHECK(!rtw_assoc_req_stored(NULL, 0));
	CHECK(!rtw_assoc_req_stored(NULL, need));
	CHECK(!rtw_assoc_req_stored(NULL, 200));
	for (len = 0; len < need; len++) {
		f = frame_of(len);
		CHECK(!rtw_assoc_req_stored(f, len));
		free(f);
	}
	for (len = need; len <= need + 200; len += len < need + 4 ? 1 : 49) {
		f = frame_of(len);
		CHECK(rtw_assoc_req_stored(f, len));
		free(f);
	}
}

/* a frame of the join's BSS: sent by it and naming it, every byte of both addresses */
static void t_from_bss(void)
{
	static const u8 own[6] = { 0x02, 0x11, 0x22, 0x33, 0x44, 0x55 };
	static const u8 bss[6] = { 0x02, 0xaa, 0xbb, 0xcc, 0xdd, 0xee };
	u8 f[24];
	int i;

	memset(f, 0, sizeof(f));
	memcpy(f + 4, own, 6);
	memcpy(f + 10, bss, 6);
	memcpy(f + 16, bss, 6);
	CHECK(rtw_mgmt_from_bss(f, bss));

	/* one byte of the transmitter, then of the BSSID, is another's */
	for (i = 0; i < 6; i++) {
		f[10 + i] ^= 0x01;
		CHECK(!rtw_mgmt_from_bss(f, bss));
		f[10 + i] ^= 0x01;
		f[16 + i] ^= 0x80;
		CHECK(!rtw_mgmt_from_bss(f, bss));
		f[16 + i] ^= 0x80;
	}
	CHECK(rtw_mgmt_from_bss(f, bss));

	/* another sender that names the BSS; the BSS's sender naming another */
	memcpy(f + 10, own, 6);
	CHECK(!rtw_mgmt_from_bss(f, bss));
	memcpy(f + 10, bss, 6);
	memcpy(f + 16, own, 6);
	CHECK(!rtw_mgmt_from_bss(f, bss));

	/* the receiver's address is not what is compared */
	memcpy(f + 4, bss, 6);
	memcpy(f + 10, own, 6);
	memcpy(f + 16, own, 6);
	CHECK(!rtw_mgmt_from_bss(f, bss));
	CHECK(rtw_mgmt_from_bss(f, own));
}

int main(void)
{
	/* what the reports step over */
	CHECK(RTW_STORED_HDR_LEN == 24);
	CHECK(RTW_STORED_ASSOC_REQ_SKIP == 2);
	CHECK(RTW_STORED_ASSOC_RSP_SKIP == 6);

	t_skip(RTW_STORED_ASSOC_REQ_SKIP);
	t_skip(RTW_STORED_ASSOC_RSP_SKIP);
	t_skip(0);
	t_skip(4);
	t_skip(10);

	t_stored();

	t_from_bss();

	printf("assoc-ies-test: %lu checks, %lu failures\n", t_checks, t_failures);
	return t_failures ? 1 : 0;
}
