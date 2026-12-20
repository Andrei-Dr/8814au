/* SPDX-License-Identifier: GPL-2.0 */
/*
 * What tele_extract.h needs from the driver and from phydm: the types of
 * the record, a fake dm_struct carrying the same fields under the same
 * names (the Makefile checks those names and the constants against the
 * phydm headers on every build), a CLOCK_BOOTTIME the test can move, and
 * the tick's period as the driver names it. The seqlock here is the same
 * shape as the kernel's: an odd count says a writer is inside the section,
 * writers serialize and a reader retries on that; it does not spin the
 * reader the way the kernel's reader does, which only changes how long a
 * racing reader waits, not what it can see.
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

typedef u8 boolean;
#define true 1
#define false 0

/* enough of a kernel for the fill's boottime helper: the branch the module
 * takes on any host this builds against today (the Makefile checks it) */
#define KERNEL_VERSION(a, b, c) (((a) << 16) + ((b) << 8) + (c))
#define LINUX_VERSION_CODE KERNEL_VERSION(6, 6, 0)

/* CLOCK_BOOTTIME of the model, in ns; the test moves it as it fills */
extern _Atomic unsigned long long shim_boottime;
typedef unsigned long long ktime_t;
static inline ktime_t ktime_get_boottime(void)
{
	return (ktime_t)atomic_load(&shim_boottime);
}
static inline u64 ktime_to_ns(ktime_t k)
{
	return (u64)k;
}

/* the tick's period, as the driver names it (the Makefile checks include/rtw_mlme.h) */
#define RTW_DYNAMIC_CHECK_MS 2000

/* the ability bit whose off state makes phydm's statistics return untouched
 * (the Makefile checks phydm.h and phydm_dig.c say this bit at this place) */
#define ODM_BB_FA_CNT (1ULL << 3)

/* the phydm constants the record sizes itself by (the Makefile checks them) */
#define NHM_RPT_NUM 12
#define NHM_TH_NUM 11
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
	boolean is_adjust;
	u8 crystal_cap;
	s32 CFO_ave_pre;
};

struct dm_struct {
	u8 disable_phydm_watchdog;
	u64 support_ability;
	struct phydm_fa_struct false_alm_cnt;
	struct ccx_info dm_ccx_info;
	struct phydm_cfo_track_struct dm_cfo_track;
};

#endif /* __TELE_SHIM_H__ */
