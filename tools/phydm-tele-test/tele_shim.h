/* SPDX-License-Identifier: GPL-2.0 */
/*
 * What tele_extract.h needs from the driver and from phydm: the types and
 * atomics of the record, a fake dm_struct carrying the same fields under
 * the same names (the Makefile checks those names and the constants
 * against the phydm headers on every build), and a jiffies the test can
 * move. The seqcount here is the same shape as the kernel's: an odd count
 * says a writer is inside the section, and a reader retries on that; it
 * does not spin the reader the way the kernel's read_seqcount_begin does,
 * which only changes how long a racing reader waits, not what it can see.
 */
#ifndef __TELE_SHIM_H__
#define __TELE_SHIM_H__

#include <stdatomic.h>
#include <stdint.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "linux/atomic.h"
#include "linux/seqlock.h"

#define BUILD_BUG_ON(e) ((void)sizeof(char[1 - 2 * !!(e)]))

/* jiffies, in the model one tick of the clock per millisecond */
extern _Atomic unsigned long long shim_jiffies;
#define jiffies ((unsigned long long)atomic_load(&shim_jiffies))
static inline u64 jiffies_to_msecs(unsigned long long j)
{
	return (u64)j;
}

/* the phydm constants the record sizes itself by (the Makefile checks them) */
#define NHM_RPT_NUM 12
#define NHM_TH_NUM 11
#define PHYDM_MAX_RF_PATH 4
#define NHM_SUPPORT
#define CLM_SUPPORT

/* the fields rtw_phydm_tele_fill() reads, under the names it reads them */
struct phydm_fa_struct {
	u32 cnt_cck_fail;
	u32 cnt_ofdm_fail;
	u32 cnt_cck_cca;
	u32 cnt_ofdm_cca;
	u32 cnt_cck_crc32_ok;
	u32 cnt_cck_crc32_error;
	u32 cnt_ofdm_crc32_ok;
	u32 cnt_ofdm_crc32_error;
	u32 cnt_ht_crc32_ok;
	u32 cnt_ht_crc32_error;
	u32 cnt_ht_crc32_ok_agg;
	u32 cnt_ht_crc32_error_agg;
	u32 cnt_vht_crc32_ok;
	u32 cnt_vht_crc32_error;
	u32 cnt_crc32_ok_all;
	u32 cnt_crc32_error_all;
	u8 edcca_flag;
};

struct ccx_info {
	u8 nhm_result[NHM_RPT_NUM];
	u8 nhm_th[NHM_TH_NUM];
	u16 nhm_period;
	u8 nhm_igi;
	u8 nhm_ratio;
	u8 nhm_rpt_sum;
	u8 nhm_rpt_stamp;
	u8 nhm_include_cca;
	u8 nhm_include_txon;
	u8 nhm_divider_opt;
	u8 clm_ratio;
	u16 clm_result;
	u16 clm_period;
	u8 clm_rpt_stamp;
};

struct phydm_cfo_track_struct {
	s32 CFO_tail[PHYDM_MAX_RF_PATH];
	u32 CFO_cnt[PHYDM_MAX_RF_PATH];
	u32 packet_count;
};

struct dm_struct {
	struct phydm_fa_struct false_alm_cnt;
	struct ccx_info dm_ccx_info;
	struct phydm_cfo_track_struct dm_cfo_track;
};

#endif /* __TELE_SHIM_H__ */
