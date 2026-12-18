// SPDX-License-Identifier: GPL-2.0
/*
 * The walk over a list of neighbor report elements, as
 * rtw_wnm_nb_elem_parsing() in core/rtw_mlme_ext.c does it for a BSS
 * Transition Management Request's candidate list and for a neighbor report
 * response: cut out of its source file with rtw_get_ie() and the structures
 * it fills (nb_types.h, nb_walk.h: see the Makefile), run case by case and then
 * against a model over every length of a list, each list in a buffer of
 * exactly its length and each table of candidates exactly its size, so that
 * the sanitizer sees a read or a write behind either.
 */
#include <stdio.h>
#include <stdlib.h>

#include "rtw_wnm_btm.h"
#include "rtw_rx_ie.h"

typedef int sint;

#define _TRUE		1
#define _FALSE		0
#define _SUCCESS	1
#define _FAIL		0
#ifndef ETH_ALEN
#define ETH_ALEN	6
#endif
#define BUILD_BUG_ON(c)	_Static_assert(!(c), #c)
#define RTW_ERR(...)	do { } while (0)
#define RTW_DBG(...)	do { } while (0)
#define MAC_FMT		"%02x:%02x:%02x:%02x:%02x:%02x"
#define MAC_ARG(x)	(x)

static void _rtw_memcpy(void *dst, const void *src, u32 sz)
{
	memcpy(dst, src, sz);
}

static int _rtw_memcmp(const void *dst, const void *src, u32 sz)
{
	return memcmp(dst, src, sz) ? _FALSE : _TRUE;
}

#include "nb_types.h"

/* the members of the driver's structure that the walk uses, by their names */
struct roam_nb_info {
	struct nb_rpt_hdr nb_rpt[RTW_MAX_NB_RPT_NUM];
	u8 preference_en;
};

#include "nb_walk.h"

static int failed;

#define CHECK(c, ...) do { \
	if (!(c)) { \
		failed++; \
		printf("FAIL %s:%d: ", __FILE__, __LINE__); \
		printf(__VA_ARGS__); \
		printf("\n"); \
	} \
} while (0)

#define POISON 0xa5

struct walk {
	u8 ret;
	u32 num;
	u8 same;
	u8 pref_en;
	struct wnm_btm_cant cand[RTW_MAX_NB_RPT_NUM];
	struct nb_rpt_hdr rpt[RTW_MAX_NB_RPT_NUM];
};

/*
 * One call of the walk on a copy of src of exactly len bytes, with a table
 * of exactly RTW_MAX_NB_RPT_NUM candidates and a neighbor table that starts
 * out as old (or poisoned), both on the heap.
 */
static void walk(const u8 *src, u32 len, int from_btm, const struct nb_rpt_hdr *old, struct walk *w)
{
	u8 *p = malloc(len ? len : 1);
	struct wnm_btm_cant *cand = malloc(sizeof(*cand) * RTW_MAX_NB_RPT_NUM);
	struct roam_nb_info *pnb = malloc(sizeof(*pnb));
	u32 num = 0xdeadbeef;
	u8 same = _TRUE;

	if (!p || !cand || !pnb)
		abort();
	if (len)
		memcpy(p, src, len);
	memset(cand, POISON, sizeof(*cand) * RTW_MAX_NB_RPT_NUM);
	memset(pnb, POISON, sizeof(*pnb));
	if (old)
		memcpy(pnb->nb_rpt, old, sizeof(pnb->nb_rpt));
	w->ret = rtw_wnm_nb_elem_parsing(p, len, (u8)from_btm, &num, &same, pnb, from_btm ? cand : NULL);
	w->num = num;
	w->same = same;
	w->pref_en = pnb->preference_en;
	memcpy(w->cand, cand, sizeof(w->cand));
	memcpy(w->rpt, pnb->nb_rpt, sizeof(w->rpt));
	free(pnb);
	free(cand);
	free(p);
}

/* a neighbor report element: 13 fixed bytes from seed, then the subelements given */
static u32 element(u8 *out, u8 seed, const u8 *sub, u32 sub_len)
{
	u32 i;

	out[0] = 0x34;
	out[1] = (u8)(13 + sub_len);
	for (i = 2; i < 15; i++)
		out[i] = (u8)(seed + i);
	if (sub_len)
		memcpy(out + 15, sub, sub_len);
	return 15 + sub_len;
}

/* the 15 bytes of an element copied, and the structure's byte behind them untouched */
static int copied(const struct nb_rpt_hdr *dst, const u8 *el)
{
	const u8 *d = (const u8 *)dst;
	u32 i;

	if (memcmp(d, el, RTW_NB_RPT_FIXED_LEN))
		return 0;
	for (i = RTW_NB_RPT_FIXED_LEN; i < sizeof(*dst); i++)
		if (d[i] != POISON)
			return 0;
	return 1;
}

static void test_short(void)
{
	static const u8 two[] = { 0x34, 13 };
	u8 buf[32];
	struct walk w;
	u32 n, len = element(buf, 1, NULL, 0);

	/* nothing, an element's header alone, or an element cut anywhere: none taken */
	for (n = 0; n < len; n++) {
		walk(buf, n, 1, NULL, &w);
		CHECK(w.ret == _SUCCESS && w.num == 0, "cut at %u: ret %u num %u", n, w.ret, w.num);
		CHECK(!w.pref_en, "cut at %u: a preference without a candidate", n);
	}
	walk(two, sizeof(two), 1, NULL, &w);
	CHECK(w.num == 0, "a header alone gave %u candidates", w.num);

	/* exactly 15 bytes: one candidate, by its 15 bytes, with no preference */
	walk(buf, len, 1, NULL, &w);
	CHECK(w.ret == _SUCCESS && w.num == 1, "15 bytes: ret %u num %u", w.ret, w.num);
	CHECK(copied(&w.cand[0].nb_rpt, buf), "15 bytes: the candidate is not the element's 15 bytes alone");
	CHECK(w.cand[0].preference == 0 && !w.pref_en, "15 bytes: preference %u en %u", w.cand[0].preference, w.pref_en);

	/* an element that says it is shorter than its fixed part ends the walk */
	buf[1] = 12;
	walk(buf, 14, 1, NULL, &w);
	CHECK(w.num == 0, "a 12-byte element body gave %u candidates", w.num);
	walk(buf, len, 1, NULL, &w);
	CHECK(w.num == 0, "a 12-byte element body inside 15 bytes gave %u candidates", w.num);

	/* one that says it is longer than what is left ends it too */
	buf[1] = 14;
	walk(buf, len, 1, NULL, &w);
	CHECK(w.num == 0, "an element one byte past the list gave %u candidates", w.num);
}

static void test_preference(void)
{
	static const u8 pref[] = { 0x03, 1, 200 };
	static const u8 other_then_pref[] = { 0x01, 2, 9, 9, 0x03, 1, 77 };
	static const u8 empty_pref[] = { 0x03, 0 };
	static const u8 cut_pref[] = { 0x01, 0, 0x03, 2, 55 };
	u8 buf[64];
	struct walk w;
	u32 len;

	len = element(buf, 3, pref, sizeof(pref));
	walk(buf, len, 1, NULL, &w);
	CHECK(w.num == 1 && w.cand[0].preference == 200 && w.pref_en,
	      "preference subelement: num %u preference %u en %u", w.num, w.cand[0].preference, w.pref_en);
	CHECK(copied(&w.cand[0].nb_rpt, buf), "preference subelement: the candidate took more than 15 bytes");

	len = element(buf, 3, other_then_pref, sizeof(other_then_pref));
	walk(buf, len, 1, NULL, &w);
	CHECK(w.num == 1 && w.cand[0].preference == 77 && w.pref_en,
	      "preference behind another subelement: num %u preference %u", w.num, w.cand[0].preference);

	len = element(buf, 3, empty_pref, sizeof(empty_pref));
	walk(buf, len, 1, NULL, &w);
	CHECK(w.num == 1 && w.cand[0].preference == 0 && !w.pref_en,
	      "an empty preference subelement: preference %u en %u", w.cand[0].preference, w.pref_en);

	/* a preference subelement that runs past its element is not one */
	len = element(buf, 3, cut_pref, sizeof(cut_pref));
	walk(buf, len, 1, NULL, &w);
	CHECK(w.num == 1 && w.cand[0].preference == 0 && !w.pref_en,
	      "a preference past its element: preference %u en %u", w.cand[0].preference, w.pref_en);

	/* the next element's bytes are not a subelement of this one */
	len = element(buf, 3, NULL, 0);
	len += element(buf + len, 5, pref, sizeof(pref));
	walk(buf, len, 1, NULL, &w);
	CHECK(w.num == 2 && w.cand[0].preference == 0 && w.cand[1].preference == 200 && w.pref_en,
	      "two elements: num %u preferences %u %u", w.num, w.cand[0].preference, w.cand[1].preference);
	CHECK(copied(&w.cand[1].nb_rpt, buf + 15), "two elements: the second candidate is not the second element");
}

static void test_id_and_count(void)
{
	u8 buf[16 * 15];
	struct walk w;
	u32 i, len = 0;

	for (i = 0; i < 16; i++)
		len += element(buf + len, (u8)(i * 16), NULL, 0);

	/* never more candidates than the table holds */
	walk(buf, len, 1, NULL, &w);
	CHECK(w.ret == _SUCCESS && w.num == RTW_MAX_NB_RPT_NUM, "16 elements: ret %u num %u", w.ret, w.num);
	for (i = 0; i < RTW_MAX_NB_RPT_NUM; i++)
		CHECK(copied(&w.cand[i].nb_rpt, buf + 15 * i), "16 elements: candidate %u", i);
	walk(buf, len, 0, NULL, &w);
	CHECK(w.ret == _SUCCESS && w.num == RTW_MAX_NB_RPT_NUM, "16 reports: ret %u num %u", w.ret, w.num);

	/* an element that is not a neighbor report fails the list, keeping what came before */
	buf[15 * 2] = 0x33;
	walk(buf, len, 1, NULL, &w);
	CHECK(w.ret == _FAIL && w.num == 2, "a foreign third element: ret %u num %u", w.ret, w.num);
}

static void test_report(void)
{
	static const u8 sub[] = { 0x03, 1, 9 };
	u8 buf[64];
	struct nb_rpt_hdr old[RTW_MAX_NB_RPT_NUM];
	struct walk w;
	u32 len;

	len = element(buf, 7, NULL, 0);
	len += element(buf + len, 9, sub, sizeof(sub));

	/* a neighbor report response: copied into the neighbor table, by 15 bytes */
	walk(buf, len, 0, NULL, &w);
	CHECK(w.ret == _SUCCESS && w.num == 2, "report: ret %u num %u", w.ret, w.num);
	CHECK(copied(&w.rpt[0], buf) && copied(&w.rpt[1], buf + 15), "report: the table is not the elements' 15 bytes");
	CHECK(!w.same, "report: a new table reads as the same");

	/* the same report again: the same */
	memcpy(old, w.rpt, sizeof(old));
	walk(buf, len, 0, old, &w);
	CHECK(w.same, "report: the same elements again read as a change");

	/* one byte of the second element changed: not the same */
	buf[15 + 14] ^= 1;
	walk(buf, len, 0, old, &w);
	CHECK(!w.same, "report: a changed phy type reads as the same");
}

/* the model: the whole neighbor report elements at the start of the list */
static u32 model(const u8 *b, u32 len, int *bad)
{
	u32 off = 0, n = 0, l;

	*bad = 0;
	while (n < RTW_MAX_NB_RPT_NUM && len - off >= 2) {
		l = b[off + 1];
		if (l < 13 || len - off < l + 2)
			break;
		if (b[off] != 0x34) {
			*bad = 1;
			break;
		}
		n++;
		off += l + 2;
	}
	return n;
}

static void test_sweep(void)
{
	static const u8 s1[] = { 0x03, 1, 11 };
	static const u8 s2[] = { 0x01, 3, 1, 2, 3, 0x03, 1, 22 };
	u8 buf[96];
	struct walk w;
	u32 len = 0, n, want;
	int bad, k;

	len += element(buf + len, 0x10, NULL, 0);
	len += element(buf + len, 0x20, s1, sizeof(s1));
	len += element(buf + len, 0x30, s2, sizeof(s2));
	len += element(buf + len, 0x40, NULL, 0);

	/* every cut of the list, as a candidate list and as a report */
	for (k = 0; k < 2; k++)
		for (n = 0; n <= len; n++) {
			want = model(buf, n, &bad);
			walk(buf, n, !k, NULL, &w);
			CHECK(w.num == want && w.ret == (bad ? _FAIL : _SUCCESS),
			      "%s cut at %u: num %u ret %u, want %u", k ? "report" : "candidates", n, w.num, w.ret, want);
		}

	/* every length byte of the second element */
	for (n = 0; n < 256; n++) {
		u8 b[96];

		memcpy(b, buf, len);
		b[15 + 1] = (u8)n;
		want = model(b, len, &bad);
		walk(b, len, 1, NULL, &w);
		CHECK(w.num == want && w.ret == (bad ? _FAIL : _SUCCESS),
		      "second length %u: num %u ret %u, want %u", n, w.num, w.ret, want);
	}
}

int main(void)
{
	test_short();
	test_preference();
	test_id_and_count();
	test_report();
	test_sweep();
	if (failed) {
		printf("wnm-nb-test: %d failed\n", failed);
		return 1;
	}
	printf("wnm-nb-test: ok\n");
	return 0;
}
