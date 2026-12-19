// SPDX-License-Identifier: GPL-2.0
/*
 * Host test of the phydm tick's copy (include/rtw_phydm_tele.h, the three
 * functions of hal/hal_dm.c that tele_extract.h cuts out). What it holds:
 *
 *   - fill and copy move every field, with the sign of CFO kept;
 *   - the tick is counted and timed, and init starts it over;
 *   - the rows ethtool -S shows of the record are exactly the expected
 *     ones, with the expected kind, scope, unit, domain and the expected
 *     field of the reader struct as their value, and no two of them read
 *     the same field;
 *   - a reader racing the tick never sees a mix: the scalars are always a
 *     whole generation's and the NHM set is always taken whole, once while
 *     a writer demonstrably sits inside the seq section and once again as
 *     a fill/copy race of a few million passes.
 *
 * The torn reads model here are what the Pi cannot show: a single-core,
 * non-SMP target cannot run the reader while the writer is halfway
 * through. The record's answer is atomic64_t scalars and a seqcount over
 * the NHM set (rtw_phydm_tele.h); these tests fail if either protection
 * goes.
 */
#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* the table asks for rtw_recv.h to have decided two options; we take every build's rows */
#define RTW_RECV_STAT_OPTIONS_DECIDED
#define CONFIG_RTW_RX_URB_RECOVERY
#define CONFIG_PROC_DEBUG
#define CONFIG_RTW_RX_AGG_ADAPTIVE
#define ETH_GSTRING_LEN 32
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))

#include "tele_shim.h"
#include "rtw_phydm_tele.h"

_Atomic unsigned long long shim_jiffies;

#include "tele_extract.h"

/* the table, stringified as tools read it */
enum tele_stat {
#define RTW_STAT(name, kind, scope, unit, domain, value) TELE_STAT_##name,
#include "rtw_ethtool_stats.h"
	TELE_STAT_NUM
};

struct row {
	const char *name, *kind, *scope, *unit, *domain, *value;
};

static const struct row rows[] = {
#define RTW_STAT(name, kind, scope, unit, domain, value) [TELE_STAT_##name] = { #name, #kind, #scope, #unit, #domain, #value },
#include "rtw_ethtool_stats.h"
};

static int failures;

#define CHECK(cond, ...) do { \
	if (!(cond)) { \
		failures++; \
		printf("FAIL %s:%d: ", __func__, __LINE__); \
		printf(__VA_ARGS__); \
		printf("\n"); \
	} \
} while (0)

static const struct row *find(const char *name)
{
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(rows); i++)
		if (rows[i].name && !strcmp(rows[i].name, name))
			return &rows[i];
	return NULL;
}

/*
 * The sample reading of the record: every field carries its own value, so
 * a row that reads the wrong field of the reader struct shows up. The
 * values are 100 + 3 * place, which stay distinct after each field's own
 * width truncates them.
 */
struct tele_case {
	const char *name, *kind, *scope, *unit, *domain, *value;
};

static const struct tele_case tele_cases[] = {
	{ "fa_cck", "gauge", "device", "events", "air", "tele.fa_cck" },
	{ "fa_ofdm", "gauge", "device", "events", "air", "tele.fa_ofdm" },
	{ "cca_cck", "gauge", "device", "events", "air", "tele.cca_cck" },
	{ "cca_ofdm", "gauge", "device", "events", "air", "tele.cca_ofdm" },
	{ "crc_ok_cck", "gauge", "device", "PPDUs", "air", "tele.crc_ok_cck" },
	{ "crc_err_cck", "gauge", "device", "PPDUs", "air", "tele.crc_err_cck" },
	{ "crc_ok_ofdm", "gauge", "device", "PPDUs", "air", "tele.crc_ok_ofdm" },
	{ "crc_err_ofdm", "gauge", "device", "PPDUs", "air", "tele.crc_err_ofdm" },
	{ "crc_ok_ht", "gauge", "device", "PPDUs", "air", "tele.crc_ok_ht" },
	{ "crc_err_ht", "gauge", "device", "PPDUs", "air", "tele.crc_err_ht" },
	{ "crc_ok_ht_agg", "gauge", "device", "PPDUs", "air", "tele.crc_ok_ht_agg" },
	{ "crc_err_ht_agg", "gauge", "device", "PPDUs", "air", "tele.crc_err_ht_agg" },
	{ "crc_ok_vht", "gauge", "device", "PPDUs", "air", "tele.crc_ok_vht" },
	{ "crc_err_vht", "gauge", "device", "PPDUs", "air", "tele.crc_err_vht" },
	{ "crc_ok_all", "gauge", "device", "PPDUs", "air", "tele.crc_ok_all" },
	{ "crc_err_all", "gauge", "device", "PPDUs", "air", "tele.crc_err_all" },
	{ "edcca_on", "gauge", "device", "flag", "policy", "tele.edcca" },
	{ "nhm_ratio", "gauge", "device", "index", "air", "tele.nhm_ratio" },
	{ "nhm_igi", "gauge", "device", "index", "policy", "tele.nhm_igi" },
	{ "nhm_period", "gauge", "device", "index", "policy", "tele.nhm_period" },
	{ "nhm_sum", "gauge", "device", "index", "air", "tele.nhm_sum" },
	{ "nhm_stamp", "gauge", "device", "events", "air", "tele.nhm_stamp" },
	{ "nhm_incl_cca", "gauge", "device", "flag", "policy", "tele.nhm_incl_cca" },
	{ "nhm_incl_txon", "gauge", "device", "flag", "policy", "tele.nhm_incl_txon" },
	{ "nhm_divider", "gauge", "device", "code", "policy", "tele.nhm_divider" },
	{ "nhm_bin_00", "gauge", "device", "index", "air", "tele.nhm_bin[0]" },
	{ "nhm_bin_01", "gauge", "device", "index", "air", "tele.nhm_bin[1]" },
	{ "nhm_bin_02", "gauge", "device", "index", "air", "tele.nhm_bin[2]" },
	{ "nhm_bin_03", "gauge", "device", "index", "air", "tele.nhm_bin[3]" },
	{ "nhm_bin_04", "gauge", "device", "index", "air", "tele.nhm_bin[4]" },
	{ "nhm_bin_05", "gauge", "device", "index", "air", "tele.nhm_bin[5]" },
	{ "nhm_bin_06", "gauge", "device", "index", "air", "tele.nhm_bin[6]" },
	{ "nhm_bin_07", "gauge", "device", "index", "air", "tele.nhm_bin[7]" },
	{ "nhm_bin_08", "gauge", "device", "index", "air", "tele.nhm_bin[8]" },
	{ "nhm_bin_09", "gauge", "device", "index", "air", "tele.nhm_bin[9]" },
	{ "nhm_bin_10", "gauge", "device", "index", "air", "tele.nhm_bin[10]" },
	{ "nhm_bin_11", "gauge", "device", "index", "air", "tele.nhm_bin[11]" },
	{ "nhm_th_00", "threshold", "device", "index", "policy", "tele.nhm_th[0]" },
	{ "nhm_th_01", "threshold", "device", "index", "policy", "tele.nhm_th[1]" },
	{ "nhm_th_02", "threshold", "device", "index", "policy", "tele.nhm_th[2]" },
	{ "nhm_th_03", "threshold", "device", "index", "policy", "tele.nhm_th[3]" },
	{ "nhm_th_04", "threshold", "device", "index", "policy", "tele.nhm_th[4]" },
	{ "nhm_th_05", "threshold", "device", "index", "policy", "tele.nhm_th[5]" },
	{ "nhm_th_06", "threshold", "device", "index", "policy", "tele.nhm_th[6]" },
	{ "nhm_th_07", "threshold", "device", "index", "policy", "tele.nhm_th[7]" },
	{ "nhm_th_08", "threshold", "device", "index", "policy", "tele.nhm_th[8]" },
	{ "nhm_th_09", "threshold", "device", "index", "policy", "tele.nhm_th[9]" },
	{ "nhm_th_10", "threshold", "device", "index", "policy", "tele.nhm_th[10]" },
	{ "clm_ratio", "gauge", "device", "index", "air", "tele.clm_ratio" },
	{ "clm_result", "gauge", "device", "index", "air", "tele.clm_result" },
	{ "clm_period", "gauge", "device", "index", "policy", "tele.clm_period" },
	{ "clm_stamp", "gauge", "device", "events", "air", "tele.clm_stamp" },
	{ "phydm_tick", "counter", "device", "events", "host", "tele.tick" },
	{ "phydm_tick_ms", "gauge", "device", "index", "host", "tele.tick_ms" },
	{ "cfo_tail_a", "gauge", "device", "index", "air", "tele.cfo[0]" },
	{ "cfo_tail_b", "gauge", "device", "index", "air", "tele.cfo[1]" },
	{ "cfo_tail_c", "gauge", "device", "index", "air", "tele.cfo[2]" },
	{ "cfo_tail_d", "gauge", "device", "index", "air", "tele.cfo[3]" },
	{ "cfo_frames", "gauge", "device", "frames", "air", "tele.cfo_frames" },
	{ "cfo_cnt_a", "gauge", "device", "reports", "air", "tele.cfo_cnt[0]" },
	{ "cfo_cnt_b", "gauge", "device", "reports", "air", "tele.cfo_cnt[1]" },
	{ "cfo_cnt_c", "gauge", "device", "reports", "air", "tele.cfo_cnt[2]" },
	{ "cfo_cnt_d", "gauge", "device", "reports", "air", "tele.cfo_cnt[3]" },
};

/*
 * The value of one field of a reading, named as a table row names it
 * ("tele.crc_ok_ht", "tele.nhm_bin[3]"); 0 when no field bears the name,
 * which fails the caller's check rather than passing on a wrong one.
 */
static u64 field_val(const struct rtw_phydm_tele_read *t, const char *value)
{
	char fname[32];
	int idx = -1;
	const char *dot = strchr(value, '.');

	if (!dot)
		return 0;
	size_t n = strcspn(dot + 1, "[");

	if (n >= sizeof(fname))
		return 0;
	memcpy(fname, dot + 1, n);
	fname[n] = 0;
	if (dot[1 + n] == '[')
		idx = atoi(&dot[2 + n]);

#define F(name) if (!strcmp(fname, #name) && idx < 0) return (u64)t->name
#define FA(name, count) \
	if (!strcmp(fname, #name) && idx >= 0 && idx < (count)) return (u64)(t->name[idx] & 0xffffffffu)
	F(tick);
	F(tick_ms);
	F(fa_cck);
	F(fa_ofdm);
	F(cca_cck);
	F(cca_ofdm);
	F(crc_ok_cck);
	F(crc_err_cck);
	F(crc_ok_ofdm);
	F(crc_err_ofdm);
	F(crc_ok_ht);
	F(crc_err_ht);
	F(crc_ok_ht_agg);
	F(crc_err_ht_agg);
	F(crc_ok_vht);
	F(crc_err_vht);
	F(crc_ok_all);
	F(crc_err_all);
	F(edcca);
	F(clm_ratio);
	F(clm_result);
	F(clm_period);
	F(cfo_frames);
	F(nhm_period);
	F(nhm_igi);
	F(nhm_ratio);
	F(nhm_sum);
	F(nhm_stamp);
	F(clm_stamp);
	F(nhm_incl_cca);
	F(nhm_incl_txon);
	F(nhm_divider);
	FA(cfo, RTW_TELE_CFO_PATHS);
	FA(cfo_cnt, RTW_TELE_CFO_PATHS);
	FA(nhm_bin, RTW_TELE_NHM_BINS);
	FA(nhm_th, RTW_TELE_NHM_THS);
	return 0;
#undef F
#undef FA
}

/* every readable field of the record, in the order the cases name them */
struct sample {
	const char *value;
	u64 want;
};

static void mk_sample(struct rtw_phydm_tele_read *s, struct sample *map, size_t *nmap)
{
	size_t n = 0;
	int i;

	memset(s, 0, sizeof(*s));
#define PUT(v, expr) do { s->expr = (__typeof__(s->expr))(100 + 3 * (int)n); map[n].value = v; \
	map[n].want = (u64)s->expr; n++; } while (0)
	PUT("tele.tick", tick);
	PUT("tele.tick_ms", tick_ms);
	PUT("tele.fa_cck", fa_cck);
	PUT("tele.fa_ofdm", fa_ofdm);
	PUT("tele.cca_cck", cca_cck);
	PUT("tele.cca_ofdm", cca_ofdm);
	PUT("tele.crc_ok_cck", crc_ok_cck);
	PUT("tele.crc_err_cck", crc_err_cck);
	PUT("tele.crc_ok_ofdm", crc_ok_ofdm);
	PUT("tele.crc_err_ofdm", crc_err_ofdm);
	PUT("tele.crc_ok_ht", crc_ok_ht);
	PUT("tele.crc_err_ht", crc_err_ht);
	PUT("tele.crc_ok_ht_agg", crc_ok_ht_agg);
	PUT("tele.crc_err_ht_agg", crc_err_ht_agg);
	PUT("tele.crc_ok_vht", crc_ok_vht);
	PUT("tele.crc_err_vht", crc_err_vht);
	PUT("tele.crc_ok_all", crc_ok_all);
	PUT("tele.crc_err_all", crc_err_all);
	PUT("tele.edcca", edcca);
	PUT("tele.clm_ratio", clm_ratio);
	PUT("tele.clm_result", clm_result);
	PUT("tele.clm_period", clm_period);
	PUT("tele.cfo_frames", cfo_frames);
	for (i = 0; i < RTW_TELE_CFO_PATHS; i++) {
		char buf[32];

		snprintf(buf, sizeof(buf), "tele.cfo[%d]", i);
		s->cfo[i] = (s32)(100 + 3 * (int)n);
		map[n].value = strdup(buf);
		map[n].want = (u64)(u32)s->cfo[i];
		n++;
	}
	for (i = 0; i < RTW_TELE_CFO_PATHS; i++) {
		char buf[32];

		snprintf(buf, sizeof(buf), "tele.cfo_cnt[%d]", i);
		s->cfo_cnt[i] = (u32)(100 + 3 * (int)n);
		map[n].value = strdup(buf);
		map[n].want = s->cfo_cnt[i];
		n++;
	}
	PUT("tele.nhm_period", nhm_period);
	PUT("tele.nhm_igi", nhm_igi);
	PUT("tele.nhm_ratio", nhm_ratio);
	PUT("tele.nhm_sum", nhm_sum);
	PUT("tele.nhm_stamp", nhm_stamp);
	PUT("tele.clm_stamp", clm_stamp);
	PUT("tele.nhm_incl_cca", nhm_incl_cca);
	PUT("tele.nhm_incl_txon", nhm_incl_txon);
	PUT("tele.nhm_divider", nhm_divider);
	for (i = 0; i < RTW_TELE_NHM_BINS; i++) {
		char buf[32];

		snprintf(buf, sizeof(buf), "tele.nhm_bin[%d]", i);
		s->nhm_bin[i] = (u8)(100 + 3 * (int)n);
		map[n].value = strdup(buf);
		map[n].want = s->nhm_bin[i];
		n++;
	}
	for (i = 0; i < RTW_TELE_NHM_THS; i++) {
		char buf[32];

		snprintf(buf, sizeof(buf), "tele.nhm_th[%d]", i);
		s->nhm_th[i] = (u8)(100 + 3 * (int)n);
		map[n].value = strdup(buf);
		map[n].want = s->nhm_th[i];
		n++;
	}
#undef PUT
	*nmap = n;
}

static void test_rows(void)
{
	struct rtw_phydm_tele_read sample;
	struct sample map[128];
	size_t nmap, i;
	unsigned int tele_rows = 0;

	mk_sample(&sample, map, &nmap);

	for (i = 0; i < ARRAY_SIZE(tele_cases); i++) {
		const struct tele_case *c = &tele_cases[i];
		const struct row *r = find(c->name);
		size_t k;
		int known = 0;

		CHECK(r, "%s: no such statistic", c->name);
		if (!r)
			continue;
		CHECK(!strcmp(r->kind, c->kind) && !strcmp(r->scope, c->scope) &&
		      !strcmp(r->unit, c->unit) && !strcmp(r->domain, c->domain) &&
		      !strcmp(r->value, c->value),
		      "%s is [%s, %s, %s, %s, %s], not [%s, %s, %s, %s, %s]", c->name,
		      r->kind, r->scope, r->unit, r->domain, r->value,
		      c->kind, c->scope, c->unit, c->domain, c->value);
		/* the value names a field of the reading, and that field has its own sample */
		for (k = 0; k < nmap; k++) {
			if (!strcmp(map[k].value, c->value)) {
				known = 1;
				CHECK(field_val(&sample, r->value) == map[k].want,
				      "%s reads %s which is not its field's value", c->name, r->value);
				break;
			}
		}
		CHECK(known, "%s reads %s: no field of the reading bears that name", c->name, c->value);
	}

	/* no other row reads the record, and no case was left out of the table */
	for (i = 0; i < ARRAY_SIZE(rows); i++) {
		if (rows[i].name && !strncmp(rows[i].value, "tele.", 5))
			tele_rows++;
	}
	CHECK(tele_rows == ARRAY_SIZE(tele_cases), "%u rows read the record, the test knows %zu",
	      tele_rows, ARRAY_SIZE(tele_cases));
	/* and every sample field is read by a row: a field with no row is a field no one shows */
	for (i = 0; i < nmap; i++) {
		size_t j, hits = 0;

		for (j = 0; j < ARRAY_SIZE(tele_cases); j++)
			if (!strcmp(tele_cases[j].value, map[i].value))
				hits++;
		CHECK(hits == 1, "%s is read by %zu rows", map[i].value, hits);
	}
}

static void set_dm(struct dm_struct *dm, u32 g)
{
	int i;

	memset(dm, 0, sizeof(*dm));
	dm->false_alm_cnt.cnt_cck_fail = g * 1000 + 1;
	dm->false_alm_cnt.cnt_ofdm_fail = g * 1000 + 2;
	dm->false_alm_cnt.cnt_cck_cca = g * 1000 + 3;
	dm->false_alm_cnt.cnt_ofdm_cca = g * 1000 + 4;
	dm->false_alm_cnt.cnt_cck_crc32_ok = g * 1000 + 5;
	dm->false_alm_cnt.cnt_cck_crc32_error = g * 1000 + 6;
	dm->false_alm_cnt.cnt_ofdm_crc32_ok = g * 1000 + 7;
	dm->false_alm_cnt.cnt_ofdm_crc32_error = g * 1000 + 8;
	dm->false_alm_cnt.cnt_ht_crc32_ok = g * 1000 + 9;
	dm->false_alm_cnt.cnt_ht_crc32_error = g * 1000 + 10;
	dm->false_alm_cnt.cnt_ht_crc32_ok_agg = g * 1000 + 11;
	dm->false_alm_cnt.cnt_ht_crc32_error_agg = g * 1000 + 12;
	dm->false_alm_cnt.cnt_vht_crc32_ok = g * 1000 + 13;
	dm->false_alm_cnt.cnt_vht_crc32_error = g * 1000 + 14;
	dm->false_alm_cnt.cnt_crc32_ok_all = g * 1000 + 15;
	dm->false_alm_cnt.cnt_crc32_error_all = g * 1000 + 16;
	dm->false_alm_cnt.edcca_flag = (u8)(g & 1);
	dm->dm_ccx_info.clm_ratio = (u8)(g + 20);
	dm->dm_ccx_info.clm_result = (u16)(g * 100 + 21);
	dm->dm_ccx_info.clm_period = (u16)(g * 100 + 22);
	dm->dm_ccx_info.clm_rpt_stamp = (u8)(g + 23);
	for (i = 0; i < RTW_TELE_CFO_PATHS; i++)
		dm->dm_cfo_track.CFO_tail[i] = (s32)(g == 1 ? -(int)(g * 1000 + i) : (int)(g * 1000 + i));
	dm->dm_cfo_track.packet_count = g * 1000 + 30;
	for (i = 0; i < RTW_TELE_CFO_PATHS; i++)
		dm->dm_cfo_track.CFO_cnt[i] = g * 1000 + 50 + (u32)i;
	for (i = 0; i < RTW_TELE_NHM_BINS; i++)
		dm->dm_ccx_info.nhm_result[i] = (u8)(g * 3 + i);
	for (i = 0; i < RTW_TELE_NHM_THS; i++)
		dm->dm_ccx_info.nhm_th[i] = (u8)(g * 5 + i);
	dm->dm_ccx_info.nhm_period = (u16)(g * 100 + 40);
	dm->dm_ccx_info.nhm_igi = (u8)(g + 41);
	dm->dm_ccx_info.nhm_ratio = (u8)(g + 42);
	dm->dm_ccx_info.nhm_rpt_sum = (u8)(g + 43);
	dm->dm_ccx_info.nhm_rpt_stamp = (u8)(g + 44);
	dm->dm_ccx_info.nhm_include_cca = (u8)(g & 1);
	dm->dm_ccx_info.nhm_include_txon = (u8)(1 - (g & 1));
	dm->dm_ccx_info.nhm_divider_opt = (u8)(g % 3);
}

static void check_copy_of(struct rtw_phydm_tele_read *out, struct dm_struct *dm, u32 g)
{
	int i;

	CHECK(out->fa_cck == g * 1000 + 1, "tick %u: fa_cck is %u", g, out->fa_cck);
	CHECK(out->fa_ofdm == g * 1000 + 2, "tick %u: fa_ofdm is %u", g, out->fa_ofdm);
	CHECK(out->cca_cck == g * 1000 + 3, "tick %u: cca_cck is %u", g, out->cca_cck);
	CHECK(out->cca_ofdm == g * 1000 + 4, "tick %u: cca_ofdm is %u", g, out->cca_ofdm);
	CHECK(out->crc_ok_cck == g * 1000 + 5, "tick %u: crc_ok_cck is %u", g, out->crc_ok_cck);
	CHECK(out->crc_err_cck == g * 1000 + 6, "tick %u: crc_err_cck is %u", g, out->crc_err_cck);
	CHECK(out->crc_ok_ofdm == g * 1000 + 7, "tick %u: crc_ok_ofdm is %u", g, out->crc_ok_ofdm);
	CHECK(out->crc_err_ofdm == g * 1000 + 8, "tick %u: crc_err_ofdm is %u", g, out->crc_err_ofdm);
	CHECK(out->crc_ok_ht == g * 1000 + 9, "tick %u: crc_ok_ht is %u", g, out->crc_ok_ht);
	CHECK(out->crc_err_ht == g * 1000 + 10, "tick %u: crc_err_ht is %u", g, out->crc_err_ht);
	CHECK(out->crc_ok_ht_agg == g * 1000 + 11, "tick %u: crc_ok_ht_agg is %u", g, out->crc_ok_ht_agg);
	CHECK(out->crc_err_ht_agg == g * 1000 + 12, "tick %u: crc_err_ht_agg is %u", g, out->crc_err_ht_agg);
	CHECK(out->crc_ok_vht == g * 1000 + 13, "tick %u: crc_ok_vht is %u", g, out->crc_ok_vht);
	CHECK(out->crc_err_vht == g * 1000 + 14, "tick %u: crc_err_vht is %u", g, out->crc_err_vht);
	CHECK(out->crc_ok_all == g * 1000 + 15, "tick %u: crc_ok_all is %u", g, out->crc_ok_all);
	CHECK(out->crc_err_all == g * 1000 + 16, "tick %u: crc_err_all is %u", g, out->crc_err_all);
	CHECK(out->edcca == (g & 1), "tick %u: edcca is %u", g, out->edcca);
	CHECK(out->clm_ratio == g + 20, "tick %u: clm_ratio is %u", g, out->clm_ratio);
	CHECK(out->clm_result == g * 100 + 21, "tick %u: clm_result is %u", g, out->clm_result);
	CHECK(out->clm_period == g * 100 + 22, "tick %u: clm_period is %u", g, out->clm_period);
	CHECK(out->clm_stamp == g + 23, "tick %u: clm_stamp is %u", g, out->clm_stamp);
	for (i = 0; i < RTW_TELE_CFO_PATHS; i++)
		CHECK(out->cfo[i] == dm->dm_cfo_track.CFO_tail[i], "tick %u: cfo[%d] is %d, not %d",
		      g, i, out->cfo[i], dm->dm_cfo_track.CFO_tail[i]);
	CHECK(out->cfo_frames == g * 1000 + 30, "tick %u: cfo_frames is %u", g, out->cfo_frames);
	for (i = 0; i < RTW_TELE_CFO_PATHS; i++)
		CHECK(out->cfo_cnt[i] == g * 1000 + 50 + (u32)i, "tick %u: cfo_cnt[%d] is %u", g, i, out->cfo_cnt[i]);
	for (i = 0; i < RTW_TELE_NHM_BINS; i++)
		CHECK(out->nhm_bin[i] == (u8)(g * 3 + i), "tick %u: nhm_bin[%d] is %u", g, i, out->nhm_bin[i]);
	for (i = 0; i < RTW_TELE_NHM_THS; i++)
		CHECK(out->nhm_th[i] == (u8)(g * 5 + i), "tick %u: nhm_th[%d] is %u", g, i, out->nhm_th[i]);
	CHECK(out->nhm_period == g * 100 + 40, "tick %u: nhm_period is %u", g, out->nhm_period);
	CHECK(out->nhm_igi == g + 41, "tick %u: nhm_igi is %u", g, out->nhm_igi);
	CHECK(out->nhm_ratio == g + 42, "tick %u: nhm_ratio is %u", g, out->nhm_ratio);
	CHECK(out->nhm_sum == g + 43, "tick %u: nhm_sum is %u", g, out->nhm_sum);
	CHECK(out->nhm_stamp == g + 44, "tick %u: nhm_stamp is %u", g, out->nhm_stamp);
	CHECK(out->nhm_incl_cca == (g & 1), "tick %u: nhm_incl_cca is %u", g, out->nhm_incl_cca);
	CHECK(out->nhm_incl_txon == (u8)(1 - (g & 1)), "tick %u: nhm_incl_txon is %u", g, out->nhm_incl_txon);
	CHECK(out->nhm_divider == g % 3, "tick %u: nhm_divider is %u", g, out->nhm_divider);
}

static void test_fill_copy(void)
{
	struct rtw_phydm_tele rec;
	struct dm_struct dm;
	struct rtw_phydm_tele_read out;

	rtw_phydm_tele_init(&rec);
	rtw_phydm_tele_copy(&rec, &out);
	CHECK(out.tick == 0 && out.tick_ms == 0, "a fresh record reads tick %llu at %llu",
	      (unsigned long long)out.tick, (unsigned long long)out.tick_ms);

	/* the tick is counted and timed, and the values are the last tick's */
	atomic_store(&shim_jiffies, 2000);
	set_dm(&dm, 7);
	rtw_phydm_tele_fill(&rec, &dm);
	rtw_phydm_tele_copy(&rec, &out);
	CHECK(out.tick == 1, "one fill leaves tick %llu", (unsigned long long)out.tick);
	CHECK(out.tick_ms == 2000, "one fill at jiffies 2000 leaves tick_ms %llu",
	      (unsigned long long)out.tick_ms);
	check_copy_of(&out, &dm, 7);

	atomic_store(&shim_jiffies, 4000);
	set_dm(&dm, 9);
	rtw_phydm_tele_fill(&rec, &dm);
	rtw_phydm_tele_copy(&rec, &out);
	CHECK(out.tick == 2, "a second fill leaves tick %llu", (unsigned long long)out.tick);
	CHECK(out.tick_ms == 4000, "the second fill leaves tick_ms %llu", (unsigned long long)out.tick_ms);
	check_copy_of(&out, &dm, 9);

	/* a negative CFO comes back signed */
	set_dm(&dm, 1);
	rtw_phydm_tele_fill(&rec, &dm);
	rtw_phydm_tele_copy(&rec, &out);
	check_copy_of(&out, &dm, 1);
	CHECK(out.cfo[0] == -1000 && out.cfo[3] == -1003, "generation 1 keeps the sign: %d %d",
	      out.cfo[0], out.cfo[3]);

	/* init starts the record over with phydm */
	rtw_phydm_tele_init(&rec);
	rtw_phydm_tele_copy(&rec, &out);
	CHECK(out.tick == 0 && out.tick_ms == 0 && out.fa_cck == 0 && out.cfo[0] == 0 &&
	      out.nhm_stamp == 0 && out.clm_stamp == 0 && out.nhm_bin[5] == 0 && out.nhm_th[2] == 0,
	      "init left a record that is not fresh");
	/* the seq section is not left open by init */
	CHECK((read_seqcount_begin(&rec.env_seq) & 1) == 0, "init leaves the seq section open");
}

/*
 * The deterministic torn-read model: a writer demonstrably inside the seq
 * section holds a set whose bins and stamp disagree; a reader that starts
 * there must come out with a whole, agreeing set (it waits for the writer,
 * the way the kernel's reader waits), not the half-written one.
 */
struct win_ctx {
	struct rtw_phydm_tele *rec;
	_Atomic int started;
	_Atomic int done;
	_Atomic int bad;
	_Atomic int reads;
};

static void *win_writer(void *arg)
{
	struct win_ctx *c = arg;
	int round;

	for (round = 0; round < 20; round++) {
		int i;

		write_seqcount_begin(&c->rec->env_seq);
		for (i = 0; i < RTW_TELE_NHM_BINS; i++)
			c->rec->nhm_bin[i] = 9;
		c->rec->nhm_stamp = 7;	/* disagrees with the bins: the set inside the window is a lie */
		atomic_store(&c->started, 1);
		usleep(3000);
		c->rec->nhm_stamp = 9;	/* the set as the tick would have left it */
		write_seqcount_end(&c->rec->env_seq);
		usleep(500);
	}
	atomic_store(&c->done, 1);
	return NULL;
}

static void *win_reader(void *arg)
{
	struct win_ctx *c = arg;
	struct rtw_phydm_tele_read out;
	int i, pass;

	for (pass = 0; pass < 30; pass++) {
		rtw_phydm_tele_copy(c->rec, &out);
		atomic_fetch_add(&c->reads, 1);
		for (i = 0; i < RTW_TELE_NHM_BINS; i++) {
			if (out.nhm_bin[i] != out.nhm_stamp) {
				atomic_fetch_add(&c->bad, 1);
				break;
			}
		}
	}
	return NULL;
}

static void test_window(void)
{
	struct rtw_phydm_tele rec;
	struct win_ctx c = { .rec = &rec };
	pthread_t w, r;

	rtw_phydm_tele_init(&rec);
	if (pthread_create(&w, NULL, win_writer, &c) != 0) {
		CHECK(0, "no thread");
		return;
	}
	while (!atomic_load(&c.started))
		sched_yield();
	if (pthread_create(&r, NULL, win_reader, &c) != 0) {
		CHECK(0, "no thread");
		return;
	}
	pthread_join(r, NULL);
	pthread_join(w, NULL);
	CHECK(atomic_load(&c.reads) == 30, "%d reads ran, not 30", atomic_load(&c.reads));
	CHECK(atomic_load(&c.bad) == 0, "%d reads took a half-written NHM set", atomic_load(&c.bad));
}

/*
 * The stress model: fill and copy race without pause. Every value a reader
 * sees is a whole generation's (the writer only ever fills generations 1
 * and 2), the tick never goes backwards, and time never runs back.
 */
struct race_ctx {
	struct rtw_phydm_tele *rec;
	_Atomic int stop;
	_Atomic int bad;
	_Atomic int reads;
};

static void *race_writer(void *arg)
{
	struct race_ctx *c = arg;
	struct dm_struct dm;
	unsigned long long j = 100000;
	int i = 0;

	while (!atomic_load(&c->stop)) {
		u32 g = (i++ & 1) ? 2u : 1u;

		set_dm(&dm, g);
		atomic_store(&shim_jiffies, j += 2);
		rtw_phydm_tele_fill(c->rec, &dm);
	}
	return NULL;
}

static void *race_reader(void *arg)
{
	struct race_ctx *c = arg;
	struct rtw_phydm_tele_read out, prev;
	int have_prev = 0, i;

	for (i = 0; !atomic_load(&c->stop); i++) {
		rtw_phydm_tele_copy(c->rec, &out);
		atomic_fetch_add(&c->reads, 1);
		if (have_prev && (out.tick < prev.tick || out.tick_ms < prev.tick_ms)) {
			fprintf(stderr, "BAD mono t=%llu/%llu ms=%llu/%llu\n", (unsigned long long)prev.tick,
				(unsigned long long)out.tick, (unsigned long long)prev.tick_ms,
				(unsigned long long)out.tick_ms);
			atomic_fetch_add(&c->bad, 1);
		}
		prev = out;
		have_prev = 1;
		/* a scalar is always one tick's value: never written, or one of the two generations */
		if (out.fa_cck != 0 && out.fa_cck != 1001 && out.fa_cck != 2001) {
			fprintf(stderr, "BAD fa=%llu\n", (unsigned long long)out.fa_cck);
			atomic_fetch_add(&c->bad, 1);
		}
		/*
		 * The NHM set is taken whole: it is either the fresh one or one fill's, bins,
		 * thresholds and configuration agreeing with the stamp. The scalars may be a
		 * tick ahead of it (fill writes them before the seq section) and that is the
		 * design; a set mixed across fills is the bug.
		 */
		if (out.nhm_stamp == 0) {
			int k;

			if (out.nhm_period != 0 || out.nhm_igi != 0) {
				fprintf(stderr, "BAD stamp0 per=%u igi=%u\n", out.nhm_period, out.nhm_igi);
				atomic_fetch_add(&c->bad, 1);
			}
			for (k = 0; k < RTW_TELE_NHM_BINS; k++)
				if (out.nhm_bin[k] != 0) {
					fprintf(stderr, "BAD stamp0bin k=%d v=%u\n", k, out.nhm_bin[k]);
					atomic_fetch_add(&c->bad, 1);
					break;
				}
		} else if (out.nhm_stamp != 45 && out.nhm_stamp != 46) {
			fprintf(stderr, "BAD stamp=%u per=%u b0=%u b11=%u\n", out.nhm_stamp, out.nhm_period,
				out.nhm_bin[0], out.nhm_bin[11]);
			atomic_fetch_add(&c->bad, 1);
		} else {
			u32 g = out.nhm_stamp - 44;
			int k;

			if (out.nhm_period != g * 100 + 40) {
				fprintf(stderr, "BAD period g=%u per=%u\n", g, out.nhm_period);
				atomic_fetch_add(&c->bad, 1);
			}
			for (k = 0; k < RTW_TELE_NHM_BINS; k++) {
				if (out.nhm_bin[k] != (u8)(g * 3 + k)) {
					fprintf(stderr, "BAD bins g=%u k=%d v=%u\n", g, k, out.nhm_bin[k]);
					atomic_fetch_add(&c->bad, 1);
					break;
				}
			}
		}
		if ((i & 1023) == 0)
			usleep(100);
	}
	return NULL;
}

static void test_race(void)
{
	struct rtw_phydm_tele rec;
	struct race_ctx c = { .rec = &rec };
	pthread_t w, r;

	rtw_phydm_tele_init(&rec);
	if (pthread_create(&w, NULL, race_writer, &c) != 0 || pthread_create(&r, NULL, race_reader, &c) != 0) {
		CHECK(0, "no thread");
		return;
	}
	usleep(300000);
	atomic_store(&c.stop, 1);
	pthread_join(w, NULL);
	pthread_join(r, NULL);
	CHECK(atomic_load(&c.reads) > 1000, "the race ran only %d reads", atomic_load(&c.reads));
	CHECK(atomic_load(&c.bad) == 0, "%d racy reads saw a torn or foreign value", atomic_load(&c.bad));
	printf("phydm-tele: the race read the record %d times while the tick filled it\n",
	       atomic_load(&c.reads));
}

int main(void)
{
	test_rows();
	test_fill_copy();
	test_window();
	test_race();
	if (failures) {
		printf("phydm-tele-test: %d FAILURES\n", failures);
		return 1;
	}
	printf("phydm-tele-test: the copy is exact, the rows read it field for field, and a reader "
	       "never sees a torn value\n");
	return 0;
}
