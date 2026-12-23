/* SPDX-License-Identifier: GPL-2.0 */
/*
 * The smallest stand-in for what the cut functions of
 * hal/phydm/phydm_beamforming.c read around them. The station row is the
 * driver's own (include/cmn_info/rtw_sta_info.h, compiled whole); the
 * beamforming types are cut out of phydm_beamforming.h (bf_types.h).
 */
#ifndef BF_SHIM_H
#define BF_SHIM_H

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

/* the default build: CONFIG_BEAMFORMING (include/autoconf.h), a CE driver of an 11ac chip */
#define CONFIG_BEAMFORMING
#define ODM_WIN				0x08
#define ODM_CE				0x04
#define DM_ODM_SUPPORT_TYPE		ODM_CE
#define ODM_IC_11AC_SERIES_SUPPORT	1
#include "cmn_info/rtw_sta_info.h"

#include "bf_types.h"

/* hal/phydm/phydm.h: the size of the table is the test's (any row the caller names exists) */
#define T_ROWS	32
struct _RT_BEAMFORMING_INFO {
	struct _RT_BEAMFORM_STAINFO beamform_sta_info;
};
typedef struct t_adapter ADAPTER;
struct dm_struct {
	ADAPTER *adapter;
	struct cmn_sta_info *phydm_sta_info[T_ROWS];
	struct _RT_BEAMFORMING_INFO beamforming_info;
};

extern unsigned int t_warnings;
#define rtw_warn_on(c)	do { if (c) t_warnings++; } while (0)

/* the debug lines are formatted, so every byte they name is read */
#define DBG_TXBF	BIT(23)
static inline void t_print(const char *fmt, ...)
{
	char buf[512];
	va_list ap;

	va_start(ap, fmt);
	vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
}
#define PHYDM_DBG(dm, comp, fmt, ...)	t_print(fmt, ##__VA_ARGS__)
#define odm_move_memory(dm, d, s, n)	memcpy((d), (s), (n))

/* the entry tables (not cut): each call is counted, and the test sets what they answer */
struct t_calls {
	unsigned int get_bfer, add_bfer, get_bfee, add_bfee, update;
};
extern struct t_calls t_calls;
extern bool t_acting_ap;
extern struct _RT_BEAMFORMEE_ENTRY t_bfee, *t_bfee_found;
extern struct _RT_BEAMFORMER_ENTRY t_bfer, *t_bfer_found;
extern u8 t_bfee_idx, t_bfer_idx;

static inline boolean phydm_acting_determine(void *dm, enum phydm_acting_type type)
{
	return type == phydm_acting_as_ap ? t_acting_ap : !t_acting_ap;
}

static inline struct _RT_BEAMFORMER_ENTRY *
phydm_beamforming_get_bfer_entry_by_addr(void *dm, u8 *ra, u8 *idx)
{
	t_calls.get_bfer++;
	if (t_bfer_found)
		*idx = t_bfer_idx;
	return t_bfer_found;
}

static inline struct _RT_BEAMFORMER_ENTRY *
beamforming_add_bfer_entry(void *dm, struct _RT_BEAMFORM_STAINFO *sta, enum beamforming_cap cap, u8 dim, u8 *idx)
{
	t_calls.add_bfer++;
	*idx = t_bfer_idx;
	return &t_bfer;
}

static inline struct _RT_BEAMFORMEE_ENTRY *
phydm_beamforming_get_bfee_entry_by_addr(void *dm, u8 *ra, u8 *idx)
{
	t_calls.get_bfee++;
	if (t_bfee_found)
		*idx = t_bfee_idx;
	return t_bfee_found;
}

static inline struct _RT_BEAMFORMEE_ENTRY *
beamforming_add_bfee_entry(void *dm, struct _RT_BEAMFORM_STAINFO *sta, enum beamforming_cap cap, u8 dim, u8 bfer_num,
			   u8 *idx)
{
	t_calls.add_bfee++;
	*idx = t_bfee_idx;
	return &t_bfee;
}

static inline void phydm_sta_info_update(void *dm, u16 sta_idx, struct _RT_BEAMFORMEE_ENTRY *entry)
{
	t_calls.update++;
}

#endif
