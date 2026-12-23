/* SPDX-License-Identifier: GPL-2.0 */
/*
 * What the channel an AP interface picks for itself needs of the driver to
 * compile on the host (appick_test.c): the types and calls it names, as far
 * as they matter to the channel and the width it picks. The functions
 * themselves are cut out of core/rtw_ap.c and core/rtw_mlme_ext.c, and the
 * RTW_CHF_ flags out of include/rtw_mlme_ext.h, whole (see the Makefile), not
 * copied.
 *
 * Configuration as the default build has it: CONFIG_DFS, no
 * CONFIG_DFS_MASTER (no channel waits, no radar detection of our own). The
 * widths are a model of this file, not the driver's tables: 20 MHz, and
 * 40 MHz on the pairs of 5 GHz, which is enough to ask whether a width that
 * covers a passive channel is picked.
 */
#ifndef APPICK_SHIM_H
#define APPICK_SHIM_H

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "rtw_chplan_rules.h"

#define CONFIG_DFS 1

typedef unsigned char u8;
typedef unsigned int u32;
typedef short s16;
typedef unsigned long _irqL;

#define _TRUE 1
#define _FALSE 0
#define BIT0 0x01
#define BIT1 0x02
#define BIT2 0x04
#define BIT3 0x08
#define BIT4 0x10
#define BIT5 0x20
#define BIT6 0x40
#define BIT7 0x80

#define MAX_CHANNEL_NUM 16
#define CHANNEL_WIDTH_20 0
#define CHANNEL_WIDTH_40 1
#define HAL_PRIME_CHNL_OFFSET_DONT_CARE 0
#define HAL_PRIME_CHNL_OFFSET_LOWER 1
#define HAL_PRIME_CHNL_OFFSET_UPPER 2

typedef enum { SCAN_PASSIVE = 0, SCAN_ACTIVE } RT_SCAN_TYPE;
typedef struct { u8 ChannelNum; RT_SCAN_TYPE ScanType; } RT_CHANNEL_INFO;

struct rf_ctl_t {
	RT_CHANNEL_INFO channel_set[MAX_CHANNEL_NUM];
	RT_CHANNEL_INFO choose_chset[MAX_CHANNEL_NUM];
	int chset_lock;
	int choose_chset_mutex;
	u8 ch_sel_same_band_prefer;
};

struct registry_priv { u8 unused; };

struct dvobj_priv {
	struct rf_ctl_t rfctl;	/* first: rfctl_to_dvobj() */
	struct registry_priv regsty;
};

/* one interface, and the device is all the choice reads of it */
typedef struct dvobj_priv _adapter;

#define adapter_to_dvobj(a) (a)
#define adapter_to_rfctl(a) (&(a)->rfctl)
#define dvobj_to_rfctl(d) (&(d)->rfctl)
#define rfctl_to_dvobj(r) ((struct dvobj_priv *)(r))
#define dvobj_to_regsty(d) (&(d)->regsty)
#define dvobj_get_primary_adapter(d) ((void *)(d))
#define REGSTY_BW_2G(regsty) CHANNEL_WIDTH_20
#define REGSTY_BW_5G(regsty) CHANNEL_WIDTH_40

#define _enter_critical_bh(l, i) ((void)(l), (void)(i))
#define _exit_critical_bh(l, i) ((void)(l), (void)(i))
#define _enter_critical_mutex_lock(m, x) ((void)(m))
#define _exit_critical_mutex(m, x) ((void)(m))
#define RTW_INFO(...) ((void)0)
#define RTW_WARN(...) ((void)0)
#define rtw_warn_on(x) ((void)(x))

static inline bool hal_is_bw_support(void *adapter, u8 bw)
{
	(void)adapter;
	return bw <= CHANNEL_WIDTH_40;
}

/* the lower channel of the 40 MHz pair @ch is in, 0 where this model has none (2.4 GHz, 165) */
static inline u8 pair_lower(u8 ch)
{
	u8 base;

	if (ch >= 36 && ch <= 64)
		base = 36;
	else if (ch >= 100 && ch <= 144)
		base = 100;
	else if (ch >= 149 && ch <= 161)
		base = 149;
	else
		return 0;
	return ch - (ch - base) % 8;
}

static inline bool rtw_get_offset_by_chbw(u8 ch, u8 bw, u8 *offset)
{
	if (bw == CHANNEL_WIDTH_20) {
		*offset = HAL_PRIME_CHNL_OFFSET_DONT_CARE;
		return true;
	}
	if (bw != CHANNEL_WIDTH_40 || !pair_lower(ch))
		return false;
	*offset = ch == pair_lower(ch) ? HAL_PRIME_CHNL_OFFSET_LOWER : HAL_PRIME_CHNL_OFFSET_UPPER;
	return true;
}

static inline u8 rtw_get_center_ch(u8 ch, u8 bw, u8 offset)
{
	if (bw != CHANNEL_WIDTH_40)
		return ch;
	return offset == HAL_PRIME_CHNL_OFFSET_LOWER ? ch + 2 : ch - 2;
}

static u8 op_ch_buf[2];
static inline bool rtw_get_op_chs_by_cch_bw(u8 cch, u8 bw, u8 **op_chs, u8 *op_ch_num)
{
	if (bw == CHANNEL_WIDTH_20) {
		op_ch_buf[0] = cch;
		*op_ch_num = 1;
	} else if (bw == CHANNEL_WIDTH_40) {
		op_ch_buf[0] = cch - 2;
		op_ch_buf[1] = cch + 2;
		*op_ch_num = 2;
	} else {
		return false;
	}
	*op_chs = op_ch_buf;
	return true;
}

static inline bool rtw_is_dfs_ch(u8 ch)
{
	return ch >= 52 && ch <= 144;
}

static inline bool rtw_is_dfs_chbw(u8 ch, u8 bw, u8 offset)
{
	u8 cch = rtw_get_center_ch(ch, bw, offset);

	if (bw == CHANNEL_WIDTH_40)
		return rtw_is_dfs_ch(cch - 2) || rtw_is_dfs_ch(cch + 2);
	return rtw_is_dfs_ch(ch);
}

static inline bool rtw_is_long_cac_ch(u8 ch, u8 bw, u8 offset, u8 domain)
{
	(void)ch;
	(void)bw;
	(void)offset;
	(void)domain;
	return false;
}

#define rtw_odm_get_dfs_domain(d) 0
#define rtw_chset_is_chbw_non_ocp(ch_set, ch, bw, offset) _FALSE

static inline bool rtw_is_same_band(u8 a, u8 b)
{
	return (a <= 14) == (b <= 14);
}

int rtw_chset_search_ch(RT_CHANNEL_INFO *ch_set, const u32 ch);
unsigned int rtw_chset_ch_rule(struct dvobj_priv *dvobj, u8 ch, bool in_set, bool passive);
bool rtw_rfctl_chset_can_beacon(struct rf_ctl_t *rfctl, u8 ch, u8 bw, u8 offset);

/* the set has every channel the width covers */
static inline u8 rtw_chset_is_chbw_valid(RT_CHANNEL_INFO *chset, u8 ch, u8 bw, u8 offset)
{
	u8 cch = rtw_get_center_ch(ch, bw, offset);

	if (bw == CHANNEL_WIDTH_40)
		return rtw_chset_search_ch(chset, cch - 2) >= 0 && rtw_chset_search_ch(chset, cch + 2) >= 0;
	return rtw_chset_search_ch(chset, ch) >= 0;
}

static inline u8 rtw_rfctl_chset_snapshot(struct rf_ctl_t *rfctl, RT_CHANNEL_INFO *out)
{
	u8 n = 0;

	memcpy(out, rfctl->channel_set, sizeof(rfctl->channel_set));
	while (n < MAX_CHANNEL_NUM && out[n].ChannelNum)
		n++;
	return n;
}

#endif
