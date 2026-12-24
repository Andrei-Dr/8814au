/* SPDX-License-Identifier: GPL-2.0 */
/*
 * The smallest stand-in for what the cut functions (ru_funcs.h) read around
 * them. The station row is the driver's own (include/cmn_info/rtw_sta_info.h,
 * compiled whole); phydm's state, the adapter and the HAL data hold only the
 * fields the functions name. The firmware commands are recorded, not sent.
 */
#ifndef RU_SHIM_H
#define RU_SHIM_H

#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int8_t s8;
typedef int16_t s16;
typedef int32_t s32;
typedef u8 boolean;
#define BIT(x)	(1u << (x))

/* the default build: CONFIG_BEAMFORMING (include/autoconf.h), a CE driver of an 11ac chip, no 8188E */
#define CONFIG_BEAMFORMING
#define ODM_WIN				0x08
#define ODM_CE				0x04
#define DM_ODM_SUPPORT_TYPE		ODM_CE
#define ODM_IC_11AC_SERIES_SUPPORT	1
#define RTL8188E_SUPPORT		0
#define RATE_ADAPTIVE_SUPPORT		0
#define ODM_RTL8188E			BIT(0)
#include "cmn_info/rtw_sta_info.h"

/* hal/phydm/phydm_pre_define.h: the size of the table is the test's */
#define ODM_ASSOCIATE_ENTRY_NUM	8
/* hal/phydm/phydm_rainfo.h, hal/phydm/phydm_interface.h */
#define H2C_MAX_LENGTH		7
#define ODM_H2C_RSSI_REPORT	0x42

struct ra_table {
	u8 ra_th_ofst;
	u8 ra_ofst_direc;
	void (*record_ra_info)(void *dm_void, u8 macid, struct cmn_sta_info *sta, u64 ra_mask);
};
struct dm_struct {
	u32 support_ic_type;
	boolean is_linked;
	u8 rssi_min;
	u8 rssi_min_macid;
	u8 pre_rssi_min;
	u8 rssi_max;
	u8 rssi_max_macid;
	u8 number_linked_client;
	boolean noisy_decision;
	struct ra_table dm_ra_table;
	struct cmn_sta_info *phydm_sta_info[ODM_ASSOCIATE_ENTRY_NUM];
};

/* the debug lines are formatted, so every byte they name is read */
#define DBG_RA_MASK	BIT(1)
#define DBG_RSSI_MNTR	BIT(2)
static inline void t_print(const char *fmt, ...)
{
	char buf[512];
	va_list ap;

	va_start(ap, fmt);
	vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
}
#define PHYDM_DBG(dm, comp, fmt, ...)	t_print(fmt, ##__VA_ARGS__)

/* what the functions hand on: each call is recorded */
struct t_ra_h2c {
	unsigned int calls;
	u8 sta_idx, init_ra_lv;
};
struct t_rssi_h2c {
	unsigned int calls;
	u8 cmd;
	u8 last[H2C_MAX_LENGTH];
	bool saw_unknown;	/* an RSSI byte of 0xff ((u8)-1) was sent */
};
extern struct t_ra_h2c t_ra_h2c;
extern struct t_rssi_h2c t_rssi_h2c;

static inline u8 phydm_get_rate_id(void *dm, u8 sta_idx)
{
	return 9;
}
static inline u64 phydm_get_bb_mod_ra_mask(void *dm, u8 sta_idx)
{
	return 0xfffff;
}
static inline void phydm_ra_h2c(void *dm, u8 sta_idx, u8 dis_ra, u8 dis_pt, u8 mode, u8 init_ra_lv, u64 mask)
{
	t_ra_h2c.calls++;
	t_ra_h2c.sta_idx = sta_idx;
	t_ra_h2c.init_ra_lv = init_ra_lv;
}
static inline void odm_fill_h2c_cmd(void *dm, u8 cmd, u32 len, u8 *buf)
{
	t_rssi_h2c.calls++;
	t_rssi_h2c.cmd = cmd;
	memcpy(t_rssi_h2c.last, buf, len < H2C_MAX_LENGTH ? len : H2C_MAX_LENGTH);
	if (buf[2] == 0xff)
		t_rssi_h2c.saw_unknown = true;
}

/* hal/hal_dm.c's side: the adapter, its HAL data and the driver's station */
typedef int ATOMIC_T;
#define ATOMIC_INC(v)		(++*(v))
#define ATOMIC_READ(v)		(*(v))
typedef struct t_hal_data {
	struct dm_struct odmpriv;
	ATOMIC_T ra_reg_rssi_unknown;
} HAL_DATA_TYPE;
typedef struct t_adapter {
	HAL_DATA_TYPE hal;
} _adapter;
struct sta_info {
	struct cmn_sta_info cmn;
};
#define GET_HAL_DATA(a)		(&(a)->hal)
#define FUNC_ADPT_FMT		"%s"
#define FUNC_ADPT_ARG(a)	__func__
#define RTW_ERR(...)		t_print(__VA_ARGS__)
extern unsigned int t_warnings;
#define rtw_warn_on(c)		do { if (c) t_warnings++; } while (0)
#define RTW_DBGDUMP		NULL
#define dump_sta_info(sel, sta)	do { (void)(sel); (void)(sta); } while (0)

#endif
