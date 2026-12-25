// SPDX-License-Identifier: GPL-2.0
/*
 * Host test of the phydm tick's copy (include/rtw_phydm_tele.h, the four
 * functions of hal/hal_dm.c that tele_extract.h cuts out). What it holds:
 *
 *   - fill and copy move every field, with the sign of the CFO kept;
 *   - the tick is counted and timed on CLOCK_BOOTTIME; setup opens the
 *     record and writes its period, reset re-zeroes the values keeping
 *     tick, stamp and period, and both show in inits and ticked; the fill
 *     publishes nothing when phydm skipped the tick;
 *   - the fill stays away when phydm skipped the tick;
 *   - the rows ethtool -S shows of the record are exactly the expected
 *     ones, with the expected kind, scope, unit, domain, signedness and the
 *     expected field of the reader struct as their value, and no two of
 *     them read the same field;
 *   - a reader racing the tick never sees a mix: the whole record is one
 *     seqlock generation, checked field against field against the
 *     generation it names - once while a writer demonstrably sits inside
 *     the section and once again as a fill/copy/reset race of a few
 *     million passes.
 *
 * The torn reads model here are what the Pi cannot show: a single-core,
 * non-SMP target cannot run the reader while the writer is halfway
 * through. The record's answer is one seqlock_t over everything
 * (rtw_phydm_tele.h); these tests fail if that protection goes.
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

_Atomic unsigned long long shim_boottime;

#include "tele_extract.h"

/* the table, stringified as tools read it; the signed rows keep that fact */
enum tele_stat {
#define RTW_STAT(name, kind, scope, unit, domain, value) TELE_STAT_##name,
#define RTW_STAT_SIGNED(name, kind, scope, unit, domain, value) TELE_STAT_##name,
#include "rtw_ethtool_stats.h"
	TELE_STAT_NUM
};

struct row {
	const char *name, *kind, *scope, *unit, *domain, *value;
	int signed_;
};

static const struct row rows[] = {
#define RTW_STAT(name, kind, scope, unit, domain, value) \
	[TELE_STAT_##name] = { #name, #kind, #scope, #unit, #domain, #value, 0 },
#define RTW_STAT_SIGNED(name, kind, scope, unit, domain, value) \
	[TELE_STAT_##name] = { #name, #kind, #scope, #unit, #domain, #value, 1 },
#include "rtw_ethtool_stats.h"
};

static int failures;

/* the driver gets its record zeroed: HAL_DATA_TYPE comes from rtw_zvmalloc (hal_intf.c),
 * and setup only opens the seq section on top of that */
static void setup_rec(struct rtw_phydm_tele *r)
{
	memset(r, 0, sizeof(*r));
	rtw_phydm_tele_setup(r);
}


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
	int signed_;
};

static const struct tele_case tele_cases[] = {
	{ "fa_cck", "gauge", "device", "events", "air", "tele.fa_cck", 0 },
	{ "fa_ofdm", "gauge", "device", "events", "air", "tele.fa_ofdm", 0 },
	{ "cca_cck", "gauge", "device", "events", "air", "tele.cca_cck", 0 },
	{ "cca_ofdm", "gauge", "device", "events", "air", "tele.cca_ofdm", 0 },
	{ "crc_ok_cck", "gauge", "device", "PPDUs", "air", "tele.crc_ok_cck", 0 },
	{ "crc_err_cck", "gauge", "device", "PPDUs", "air", "tele.crc_err_cck", 0 },
	{ "crc_ok_ofdm", "gauge", "device", "PPDUs", "air", "tele.crc_ok_ofdm", 0 },
	{ "crc_err_ofdm", "gauge", "device", "PPDUs", "air", "tele.crc_err_ofdm", 0 },
	{ "crc_ok_ht", "gauge", "device", "PPDUs", "air", "tele.crc_ok_ht", 0 },
	{ "crc_err_ht", "gauge", "device", "PPDUs", "air", "tele.crc_err_ht", 0 },
	{ "crc_ok_vht", "gauge", "device", "PPDUs", "air", "tele.crc_ok_vht", 0 },
	{ "crc_err_vht", "gauge", "device", "PPDUs", "air", "tele.crc_err_vht", 0 },
	{ "crc_ok_all", "gauge", "device", "PPDUs", "air", "tele.crc_ok_all", 0 },
	{ "crc_err_all", "gauge", "device", "PPDUs", "air", "tele.crc_err_all", 0 },
	{ "edcca_on", "gauge", "device", "flag", "policy", "tele.edcca", 0 },
	{ "nhm_ratio", "gauge", "device", "index", "air", "tele.nhm_ratio", 0 },
	{ "nhm_igi", "gauge", "device", "index", "policy", "tele.nhm_igi", 0 },
	{ "nhm_period", "gauge", "device", "index", "policy", "tele.nhm_period", 0 },
	{ "nhm_sum", "gauge", "device", "index", "air", "tele.nhm_sum", 0 },
	{ "nhm_stamp", "gauge", "device", "events", "air", "tele.nhm_stamp", 0 },
	{ "nhm_incl_cca", "gauge", "device", "flag", "policy", "tele.nhm_incl_cca", 0 },
	{ "nhm_incl_txon", "gauge", "device", "flag", "policy", "tele.nhm_incl_txon", 0 },
	{ "nhm_divider", "gauge", "device", "code", "policy", "tele.nhm_divider", 0 },
	{ "nhm_bin_00", "gauge", "device", "index", "air", "tele.nhm_bin[0]", 0 },
	{ "nhm_bin_01", "gauge", "device", "index", "air", "tele.nhm_bin[1]", 0 },
	{ "nhm_bin_02", "gauge", "device", "index", "air", "tele.nhm_bin[2]", 0 },
	{ "nhm_bin_03", "gauge", "device", "index", "air", "tele.nhm_bin[3]", 0 },
	{ "nhm_bin_04", "gauge", "device", "index", "air", "tele.nhm_bin[4]", 0 },
	{ "nhm_bin_05", "gauge", "device", "index", "air", "tele.nhm_bin[5]", 0 },
	{ "nhm_bin_06", "gauge", "device", "index", "air", "tele.nhm_bin[6]", 0 },
	{ "nhm_bin_07", "gauge", "device", "index", "air", "tele.nhm_bin[7]", 0 },
	{ "nhm_bin_08", "gauge", "device", "index", "air", "tele.nhm_bin[8]", 0 },
	{ "nhm_bin_09", "gauge", "device", "index", "air", "tele.nhm_bin[9]", 0 },
	{ "nhm_bin_10", "gauge", "device", "index", "air", "tele.nhm_bin[10]", 0 },
	{ "nhm_bin_11", "gauge", "device", "index", "air", "tele.nhm_bin[11]", 0 },
	{ "nhm_th_00", "threshold", "device", "index", "policy", "tele.nhm_th[0]", 0 },
	{ "nhm_th_01", "threshold", "device", "index", "policy", "tele.nhm_th[1]", 0 },
	{ "nhm_th_02", "threshold", "device", "index", "policy", "tele.nhm_th[2]", 0 },
	{ "nhm_th_03", "threshold", "device", "index", "policy", "tele.nhm_th[3]", 0 },
	{ "nhm_th_04", "threshold", "device", "index", "policy", "tele.nhm_th[4]", 0 },
	{ "nhm_th_05", "threshold", "device", "index", "policy", "tele.nhm_th[5]", 0 },
	{ "nhm_th_06", "threshold", "device", "index", "policy", "tele.nhm_th[6]", 0 },
	{ "nhm_th_07", "threshold", "device", "index", "policy", "tele.nhm_th[7]", 0 },
	{ "nhm_th_08", "threshold", "device", "index", "policy", "tele.nhm_th[8]", 0 },
	{ "nhm_th_09", "threshold", "device", "index", "policy", "tele.nhm_th[9]", 0 },
	{ "nhm_th_10", "threshold", "device", "index", "policy", "tele.nhm_th[10]", 0 },
	{ "clm_ratio", "gauge", "device", "index", "air", "tele.clm_ratio", 0 },
	{ "clm_result", "gauge", "device", "index", "air", "tele.clm_result", 0 },
	{ "clm_period", "gauge", "device", "index", "policy", "tele.clm_period", 0 },
	{ "clm_stamp", "gauge", "device", "events", "air", "tele.clm_stamp", 0 },
	{ "phydm_tick", "counter", "device", "events", "host", "tele.tick", 0 },
	{ "phydm_tick_ns", "gauge", "device", "ns", "host", "tele.tick_ns", 0 },
	{ "phydm_period_ms", "gauge", "device", "ms", "policy", "tele.period_ms", 0 },
	{ "phydm_inits", "counter", "device", "events", "host", "tele.inits", 0 },
	{ "phydm_ticked", "gauge", "device", "flag", "host", "tele.ticked", 0 },
	{ "phydm_fa_fresh", "gauge", "device", "flag", "host", "tele.fa_fresh", 0 },
	{ "cfo_khz", "gauge", "device", "khz", "air", "tele.cfo_khz", 1 },
	{ "cfo_crystal_cap", "gauge", "device", "index", "policy", "tele.cfo_crystal_cap", 0 },
	{ "cfo_adjusted", "gauge", "device", "flag", "policy", "tele.cfo_adjusted", 0 },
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

#define F(name) if (!strcmp(fname, #name) && idx < 0) return (u64)(t->name)
#define FS(name) if (!strcmp(fname, #name) && idx < 0) return (u64)(s64)(t->name) /* the row carries the sign extension */
#define FA(name, count) \
	if (!strcmp(fname, #name) && idx >= 0 && idx < (count)) return (u64)(t->name[idx] & 0xffffffffu)
	F(tick);
	F(tick_ns);
	F(period_ms);
	F(inits);
	F(ticked);
	F(fa_fresh);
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
	F(crc_ok_vht);
	F(crc_err_vht);
	F(crc_ok_all);
	F(crc_err_all);
	F(edcca);
	F(clm_ratio);
	F(clm_result);
	F(clm_period);
	F(clm_stamp);
	FS(cfo_khz);
	F(cfo_crystal_cap);
	F(cfo_adjusted);
	F(nhm_period);
	F(nhm_igi);
	F(nhm_ratio);
	F(nhm_sum);
	F(nhm_stamp);
	F(nhm_incl_cca);
	F(nhm_incl_txon);
	F(nhm_divider);
	FA(nhm_bin, RTW_TELE_NHM_BINS);
	FA(nhm_th, RTW_TELE_NHM_THS);
	return 0;
#undef F
#undef FS
#undef FA
}

/* every readable field of the record, in the order the cases name them */
struct sample {
	const char *value;
	u64 want;
};

static void mk_sample(struct rtw_phydm_tele_read *s, struct sample *map, size_t *nmap)
{
	static char names[RTW_TELE_NHM_BINS + RTW_TELE_NHM_THS][32];	/* the bin and threshold row names, alive for the whole run */
	size_t n = 0;
	int i;

	memset(s, 0, sizeof(*s));
#define PUT(v, expr) do { s->expr = (__typeof__(s->expr))(100 + 3 * (int)n); map[n].value = v; \
	map[n].want = (u64)s->expr; n++; } while (0)
	PUT("tele.tick", tick);
	PUT("tele.tick_ns", tick_ns);
	PUT("tele.period_ms", period_ms);
	PUT("tele.inits", inits);
	PUT("tele.ticked", ticked);
	PUT("tele.fa_fresh", fa_fresh);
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
	PUT("tele.crc_ok_vht", crc_ok_vht);
	PUT("tele.crc_err_vht", crc_err_vht);
	PUT("tele.crc_ok_all", crc_ok_all);
	PUT("tele.crc_err_all", crc_err_all);
	PUT("tele.edcca", edcca);
	PUT("tele.clm_ratio", clm_ratio);
	PUT("tele.clm_result", clm_result);
	PUT("tele.clm_period", clm_period);
	PUT("tele.clm_stamp", clm_stamp);
	s->cfo_khz = -(s32)(100 + 3 * (int)n);	/* negative: the row carries the sign, in two's complement */
	map[n].value = "tele.cfo_khz";
	map[n].want = (u64)(s64)s->cfo_khz;
	n++;
	PUT("tele.cfo_crystal_cap", cfo_crystal_cap);
	PUT("tele.cfo_adjusted", cfo_adjusted);
	PUT("tele.nhm_period", nhm_period);
	PUT("tele.nhm_igi", nhm_igi);
	PUT("tele.nhm_ratio", nhm_ratio);
	PUT("tele.nhm_sum", nhm_sum);
	PUT("tele.nhm_stamp", nhm_stamp);
	PUT("tele.nhm_incl_cca", nhm_incl_cca);
	PUT("tele.nhm_incl_txon", nhm_incl_txon);
	PUT("tele.nhm_divider", nhm_divider);
	for (i = 0; i < RTW_TELE_NHM_BINS; i++) {
		char *buf = names[i];

		snprintf(buf, sizeof(names[i]), "tele.nhm_bin[%d]", i);
		s->nhm_bin[i] = (u8)(100 + 3 * (int)n);
		map[n].value = buf;
		map[n].want = s->nhm_bin[i];
		n++;
	}
	for (i = 0; i < RTW_TELE_NHM_THS; i++) {
		char *buf = names[RTW_TELE_NHM_BINS + i];

		snprintf(buf, sizeof(names[0]), "tele.nhm_th[%d]", i);
		s->nhm_th[i] = (u8)(100 + 3 * (int)n);
		map[n].value = buf;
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
		      !strcmp(r->value, c->value) && r->signed_ == c->signed_,
		      "%s is [%s, %s, %s, %s, %s, signed=%d], not [%s, %s, %s, %s, %s, signed=%d]", c->name,
		      r->kind, r->scope, r->unit, r->domain, r->value, r->signed_,
		      c->kind, c->scope, c->unit, c->domain, c->value, c->signed_);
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

/*
 * One coherent generation of the fake phydm state: every value a formula
 * of g, so a reader that names a generation can be checked field against
 * field against it. g == 1 makes the CFO negative.
 */
static void set_dm(struct dm_struct *dm, u32 g)
{
	int i;

	memset(dm, 0, sizeof(*dm));
	dm->support_ability = ODM_BB_FA_CNT; /* the gate of phydm_false_alarm_counter_statistics: on */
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
	dm->false_alm_cnt.cnt_vht_crc32_ok = g * 1000 + 13;
	dm->false_alm_cnt.cnt_vht_crc32_error = g * 1000 + 14;
	dm->false_alm_cnt.cnt_crc32_ok_all = g * 1000 + 15;
	dm->false_alm_cnt.cnt_crc32_error_all = g * 1000 + 16;
	dm->false_alm_cnt.edcca_flag = (u8)(g % 3); /* odd and even generations share g & 1; % 3 tells 1 from 9 */
	dm->dm_ccx_info.clm_ratio = (u8)(g + 20);
	dm->dm_ccx_info.clm_result = (u16)(g * 100 + 21);
	dm->dm_ccx_info.clm_period = (u16)(g * 100 + 22);
	dm->dm_ccx_info.clm_rpt_stamp = (u8)(g + 23);
	dm->dm_cfo_track.CFO_ave_pre = (g == 1) ? -(int)(g * 1000 + 27) : (int)(g * 1000 + 27);
	dm->dm_cfo_track.crystal_cap = (u8)(g + 31);
	dm->dm_cfo_track.is_adjust = (u8)(g & 1);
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

/* the rows the FA_CNT ability gates - fourteen counts and the dbg-port energy-detect
 * flag, whose read runs only inside the gated function - by their generation formula */
static void check_counts_of(struct rtw_phydm_tele_read *out, u32 g)
{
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
	CHECK(out->crc_ok_vht == g * 1000 + 13, "tick %u: crc_ok_vht is %u", g, out->crc_ok_vht);
	CHECK(out->crc_err_vht == g * 1000 + 14, "tick %u: crc_err_vht is %u", g, out->crc_err_vht);
	CHECK(out->crc_ok_all == g * 1000 + 15, "tick %u: crc_ok_all is %u", g, out->crc_ok_all);
	CHECK(out->crc_err_all == g * 1000 + 16, "tick %u: crc_err_all is %u", g, out->crc_err_all);
	CHECK(out->edcca == (u8)(g % 3), "tick %u: edcca is %u", g, out->edcca);
}

/* every row the ability mask does not gate, checked by its generation formula */
static void check_rest_of(struct rtw_phydm_tele_read *out, u32 g)
{
	int i;

	CHECK(out->clm_ratio == g + 20, "tick %u: clm_ratio is %u", g, out->clm_ratio);
	CHECK(out->clm_result == g * 100 + 21, "tick %u: clm_result is %u", g, out->clm_result);
	CHECK(out->clm_period == g * 100 + 22, "tick %u: clm_period is %u", g, out->clm_period);
	CHECK(out->clm_stamp == g + 23, "tick %u: clm_stamp is %u", g, out->clm_stamp);
	CHECK(out->cfo_khz == ((g == 1) ? -(int)(g * 1000 + 27) : (int)(g * 1000 + 27)),
	      "tick %u: cfo_khz is %d", g, out->cfo_khz);
	CHECK(out->cfo_crystal_cap == g + 31, "tick %u: cfo_crystal_cap is %u", g, out->cfo_crystal_cap);
	CHECK(out->cfo_adjusted == (g & 1), "tick %u: cfo_adjusted is %u", g, out->cfo_adjusted);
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

/* every field of the reading the fill left from generation g, checked by its formula */
static void check_copy_of(struct rtw_phydm_tele_read *out, u32 g)
{
	CHECK(out->period_ms == RTW_DYNAMIC_CHECK_MS, "tick %u: period_ms is %u", g, out->period_ms);
	CHECK(out->ticked == 1, "tick %u: a filled record reads ticked %u", g, out->ticked);
	CHECK(out->fa_fresh == 1, "tick %u: a fill with the ability on reads fa_fresh %u", g, out->fa_fresh);
	check_counts_of(out, g);
	check_rest_of(out, g);
}

/*
 * Every value of the reading zero but the ones a reset keeps or writes:
 * tick and tick_ns carry over, period_ms is setup's, inits counts the
 * reset, ticked is 0 until the next fill.
 */
static int zero_after_reset(const struct rtw_phydm_tele_read *out)
{
	struct rtw_phydm_tele_read z;

	memset(&z, 0, sizeof(z));
	z.tick = out->tick;
	z.tick_ns = out->tick_ns;
	z.period_ms = out->period_ms;
	z.inits = out->inits;
	return memcmp(out, &z, sizeof(z)) == 0;
}

static void test_fill_copy(void)
{
	struct rtw_phydm_tele rec;
	struct dm_struct dm;
	struct rtw_phydm_tele_read out = {0};

	setup_rec(&rec);
	rtw_phydm_tele_copy(&rec, &out);
	CHECK(out.tick == 0 && out.tick_ns == 0 && out.inits == 0 && out.ticked == 0 && out.fa_fresh == 0,
	      "a set-up record reads tick %llu at %llu inits %llu ticked %u fresh %u",
	      (unsigned long long)out.tick, (unsigned long long)out.tick_ns,
	      (unsigned long long)out.inits, out.ticked, out.fa_fresh);
	/* the period is setup's, not the fill's: a record before any tick already carries it */
	CHECK(out.period_ms == RTW_DYNAMIC_CHECK_MS, "a set-up record reads period %u", out.period_ms);
	CHECK((read_seqbegin(&rec.seq) & 1) == 0, "setup leaves the seq section open");

	/* the tick is counted and timed on CLOCK_BOOTTIME, and stamps its period */
	atomic_store(&shim_boottime, 2000000000ULL);
	set_dm(&dm, 7);
	rtw_phydm_tele_fill(&rec, &dm);
	rtw_phydm_tele_copy(&rec, &out);
	CHECK(out.tick == 1, "one fill leaves tick %llu", (unsigned long long)out.tick);
	CHECK(out.tick_ns == 2000000000ULL, "one fill at boottime 2 s leaves tick_ns %llu",
	      (unsigned long long)out.tick_ns);
	check_copy_of(&out, 7);

	atomic_store(&shim_boottime, 4000000000ULL);
	set_dm(&dm, 9);
	rtw_phydm_tele_fill(&rec, &dm);
	rtw_phydm_tele_copy(&rec, &out);
	CHECK(out.tick == 2, "a second fill leaves tick %llu", (unsigned long long)out.tick);
	CHECK(out.tick_ns == 4000000000ULL, "the second fill leaves tick_ns %llu",
	      (unsigned long long)out.tick_ns);
	check_copy_of(&out, 9);

	/* the average phydm averaged comes back signed */
	set_dm(&dm, 1);
	rtw_phydm_tele_fill(&rec, &dm);
	rtw_phydm_tele_copy(&rec, &out);
	check_copy_of(&out, 1);
	CHECK(out.cfo_khz == -1027, "generation 1 keeps the sign: %d", out.cfo_khz);

	/* phydm skipped this tick (watchdog off): the fill says nothing and the record keeps its age */
	set_dm(&dm, 9);
	dm.disable_phydm_watchdog = 1;
	atomic_store(&shim_boottime, 6000000000ULL);
	rtw_phydm_tele_fill(&rec, &dm);
	rtw_phydm_tele_copy(&rec, &out);
	CHECK(out.tick == 3 && out.tick_ns == 4000000000ULL, "a skipped tick advanced tick to %llu at %llu",
	      (unsigned long long)out.tick, (unsigned long long)out.tick_ns);
	check_copy_of(&out, 1);

	/* phydm skipped the counts this tick: the false-alarm statistics are off in the
	 * ability mask. The tick still runs - NHM, CLM and CFO are other functions' work -
	 * but it freezes exactly what the mask gates - the counts and the
	 * dbg-port EDCCA flag - flagged fa_fresh 0: they hold the last fresh
	 * fill's numbers (generation 1) while everything else is this tick's
	 * (generation 9) */
	set_dm(&dm, 9);
	dm.support_ability = 0;
	atomic_store(&shim_boottime, 8000000000ULL);
	rtw_phydm_tele_fill(&rec, &dm);
	rtw_phydm_tele_copy(&rec, &out);
	CHECK(out.tick == 4 && out.tick_ns == 8000000000ULL && out.ticked == 1,
	      "a tick with the statistics off left tick %llu at %llu ticked %u",
	      (unsigned long long)out.tick, (unsigned long long)out.tick_ns, out.ticked);
	CHECK(out.fa_fresh == 0, "a tick with the statistics off claimed fresh counts");
	check_counts_of(&out, 1);
	check_rest_of(&out, 9);

	/* reset re-zeroes the values for a fresh phydm: it keeps tick, stamp and period,
	 * counts itself in inits, and clears ticked and fa_fresh until the next fill */
	rtw_phydm_tele_reset(&rec);
	rtw_phydm_tele_copy(&rec, &out);
	CHECK(out.tick == 4, "reset started the tick over: %llu", (unsigned long long)out.tick);
	CHECK(out.tick_ns == 8000000000ULL, "reset dropped the stamp: %llu", (unsigned long long)out.tick_ns);
	CHECK(out.period_ms == RTW_DYNAMIC_CHECK_MS, "reset zeroed the period: %u", out.period_ms);
	CHECK(out.inits == 1 && out.ticked == 0 && out.fa_fresh == 0, "reset left inits %llu ticked %u fresh %u",
	      (unsigned long long)out.inits, out.ticked, out.fa_fresh);
	CHECK(zero_after_reset(&out), "reset left a record that is not fresh");
	/* the seq section is not left open by reset */
	CHECK((read_seqbegin(&rec.seq) & 1) == 0, "reset leaves the seq section open");

	/* the first fill after a reset says the values are a tick's numbers again; inits keeps counting */
	set_dm(&dm, 5);
	atomic_store(&shim_boottime, 10000000000ULL);
	rtw_phydm_tele_fill(&rec, &dm);
	rtw_phydm_tele_copy(&rec, &out);
	CHECK(out.tick == 5 && out.tick_ns == 10000000000ULL, "the fill after reset left tick %llu at %llu",
	      (unsigned long long)out.tick, (unsigned long long)out.tick_ns);
	CHECK(out.inits == 1, "a fill changed inits: %llu", (unsigned long long)out.inits);
	check_copy_of(&out, 5);
}

/*
 * The deterministic torn-read model: a writer demonstrably inside the seq
 * section holds a record whose fields disagree; a reader that starts there
 * must come out with a whole, agreeing record (it waits for the writer,
 * the way the kernel's reader effectively does), not the half-written one.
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

		write_seqlock(&c->rec->seq);
		for (i = 0; i < RTW_TELE_NHM_BINS; i++)
			c->rec->nhm_bin[i] = 9;
		c->rec->nhm_stamp = 7;	/* disagrees with the bins: the record inside the window is a lie */
		c->rec->fa_cck = 999999;	/* a scalar disagrees too: the window covers the whole record now */
		atomic_store(&c->started, 1);
		usleep(3000);
		c->rec->nhm_stamp = 9;	/* the record as the tick would have left it */
		c->rec->fa_cck = 9;
		c->rec->fa_ofdm = 10;
		write_sequnlock(&c->rec->seq);
		usleep(500);
	}
	atomic_store(&c->done, 1);
	return NULL;
}

static void *win_reader(void *arg)
{
	struct win_ctx *c = arg;
	struct rtw_phydm_tele_read out = {0};
	int i, pass, bad = 0;

	for (pass = 0; pass < 30; pass++) {
		rtw_phydm_tele_copy(c->rec, &out);
		atomic_fetch_add(&c->reads, 1);
		/* the record is the fresh one (all zero but the post-state fields) or the post one */
		if (out.nhm_stamp == 7)
			bad++;	/* the lie inside the window */
		for (i = 0; i < RTW_TELE_NHM_BINS; i++)
			if (out.nhm_bin[i] != 9)
				bad++;
		if (out.fa_cck == 999999)
			bad++;	/* the disagreeing scalar of the window */
		if (out.fa_cck == 9 && out.fa_ofdm != 10)
			bad++;	/* one half of the post-state scalar pair */
	}
	if (bad)
		atomic_fetch_add(&c->bad, bad);
	return NULL;
}

static void test_window(void)
{
	struct rtw_phydm_tele rec;
	struct win_ctx c = { .rec = &rec };
	pthread_t w, r;

	setup_rec(&rec);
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
	CHECK(atomic_load(&c.bad) == 0, "%d reads took a half-written record", atomic_load(&c.bad));
}

/*
 * The stress model: fill and reset race the readers without pause (the two
 * writers of the driver: the tick on the command thread, a phydm init from
 * process context). Every value a reader sees is a whole record: the zero
 * one, or a generation it can name - and then every field of it is that
 * generation's formula, checked field against field - and the tick never
 * goes backwards.
 */
#define RACE_MIN_MS	300	/* the race runs this long on any host */
#define RACE_MIN_READS	1000	/* and until the reader has made more reads than this */
#define RACE_MAX_MS	30000	/* or this long, when the reads do not come */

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
	unsigned long long bt = 1000000;
	int i = 0;

	while (!atomic_load(&c->stop)) {
		u32 g = (i++ & 1) ? 2u : 1u;

		set_dm(&dm, g);
		atomic_store(&shim_boottime, bt += 2000000);
		rtw_phydm_tele_fill(c->rec, &dm);
		if ((i & 4095) == 0) {	/* a phydm init meets the tick: the second writer */
			struct dm_struct z;

			set_dm(&z, 3);
			rtw_phydm_tele_fill(c->rec, &z);
			rtw_phydm_tele_reset(c->rec);
		}
	}
	return NULL;
}

/* the record of a generation the writer ever fills, named by its fa_cck; -1 for none */
static u32 gen_of(const struct rtw_phydm_tele_read *out)
{
	if (out->fa_cck == 1001)
		return 1;
	if (out->fa_cck == 2001)
		return 2;
	if (out->fa_cck == 3001)	/* the third fill of the init moment, before the reset lands */
		return 3;
	return 0;
}

static void *race_reader(void *arg)
{
	struct race_ctx *c = arg;
	struct rtw_phydm_tele_read out = {0}, prev = {0};
	int have_prev = 0, i, bad = 0;

	for (i = 0; !atomic_load(&c->stop); i++) {
		rtw_phydm_tele_copy(c->rec, &out);
		atomic_fetch_add(&c->reads, 1);
		if (have_prev && (out.tick < prev.tick || out.inits < prev.inits ||
				  out.tick_ns < prev.tick_ns)) {
			fprintf(stderr, "BAD mono t=%llu/%llu i=%llu/%llu ns=%llu/%llu\n",
				(unsigned long long)prev.tick, (unsigned long long)out.tick,
				(unsigned long long)prev.inits, (unsigned long long)out.inits,
				(unsigned long long)prev.tick_ns, (unsigned long long)out.tick_ns);
			bad++;
		}
		prev = out;
		have_prev = 1;
		if (out.period_ms != RTW_DYNAMIC_CHECK_MS) {
			fprintf(stderr, "BAD period=%u\n", out.period_ms);
			bad++;
		}
		/*
		 * The whole record is one state: ticked 0 means setup or a
		 * reset the reader caught whole, and every value field is
		 * then zero; ticked 1 means a generation the reader can name,
		 * and every field is that generation's formula - thresholds,
		 * configuration and stamps included.
		 */
		{
			struct rtw_phydm_tele_read z;
			u32 g = gen_of(&out);

			if (!out.ticked) {
				memset(&z, 0, sizeof(z));
				z.tick = out.tick;
				z.tick_ns = out.tick_ns;
				z.period_ms = out.period_ms;
				z.inits = out.inits;
				if (memcmp(&out, &z, sizeof(z)) != 0) {
					fprintf(stderr, "BAD halfreset fa=%u stamp=%u per=%u\n", out.fa_cck,
						out.nhm_stamp, out.nhm_period);
					bad++;
				}
			} else if (g) {
				struct rtw_phydm_tele_read chk = out;

				check_copy_of(&chk, g);
				if (failures) {
					failures = 0;	/* a torn record is one race failure, not 60 */
					bad++;
				}
			} else if (out.fa_cck != 0) {
				fprintf(stderr, "BAD fa=%u\n", out.fa_cck);
				bad++;
			}
		}
		if ((i & 1023) == 0)
			usleep(100);
	}
	if (bad)
		atomic_fetch_add(&c->bad, bad);
	return NULL;
}

static void test_race(void)
{
	struct rtw_phydm_tele rec;
	struct race_ctx c = { .rec = &rec };
	pthread_t w, r;
	int ms;

	setup_rec(&rec);
	if (pthread_create(&w, NULL, race_writer, &c) != 0 || pthread_create(&r, NULL, race_reader, &c) != 0) {
		CHECK(0, "no thread");
		return;
	}
	/*
	 * 300 ms of race at least. A loaded host gives the reader a small share
	 * of that time, so the race goes on until the reads the check below
	 * wants are in; the ceiling ends the wait for a reader that makes none.
	 */
	for (ms = 0; ms < RACE_MIN_MS || (atomic_load(&c.reads) <= RACE_MIN_READS && ms < RACE_MAX_MS); ms += 10)
		usleep(10000);
	atomic_store(&c.stop, 1);
	pthread_join(w, NULL);
	pthread_join(r, NULL);
	CHECK(atomic_load(&c.reads) > RACE_MIN_READS, "the race ran only %d reads", atomic_load(&c.reads));
	CHECK(atomic_load(&c.bad) == 0, "%d racy reads saw a torn or foreign record", atomic_load(&c.bad));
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
	       "never sees a torn record\n");
	return 0;
}
