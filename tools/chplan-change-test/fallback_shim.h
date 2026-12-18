/* SPDX-License-Identifier: GPL-2.0 */
/*
 * What the fallback channel of a channel switch needs of the driver to
 * compile on the host (fallback_test.c): the types and calls it names, as far
 * as they matter to the channel it picks. The functions themselves are cut
 * out of core/rtw_mlme_ext.c, core/rtw_cmd.c and the RTW_CHF_ flags out of
 * include/rtw_mlme_ext.h whole (see the Makefile), not copied.
 *
 * Configuration as the default build has it: CONFIG_DFS, no
 * CONFIG_DFS_MASTER (no channel waits, no radar detection of our own), and
 * 20 MHz only, the width the fallback asks for.
 */
#ifndef FALLBACK_SHIM_H
#define FALLBACK_SHIM_H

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
#define HAL_PRIME_CHNL_OFFSET_DONT_CARE 0
#define SUPPORTED_24G_NETTYPE_MSK 0x0f
#define WIRELESS_11BG_24N 0x0b
#define WIRELESS_11_5AC 0x40
#define IsSupported24G(NetType) ((NetType) & SUPPORTED_24G_NETTYPE_MSK ? _TRUE : _FALSE)

typedef enum { SCAN_PASSIVE = 0, SCAN_ACTIVE } RT_SCAN_TYPE;
typedef struct { u8 ChannelNum; RT_SCAN_TYPE ScanType; } RT_CHANNEL_INFO;

struct rf_ctl_t {
	RT_CHANNEL_INFO channel_set[MAX_CHANNEL_NUM];
	RT_CHANNEL_INFO choose_chset[MAX_CHANNEL_NUM];
	int chset_lock;
	int choose_chset_mutex;
	u8 non_ocp[MAX_CHANNEL_NUM];	/* by index of channel_set: in its non-occupancy time */
};

struct registry_priv { u8 wireless_mode; };

struct dvobj_priv {
	struct rf_ctl_t rfctl;	/* first: rfctl_to_dvobj() */
	struct registry_priv regsty;
};

#define dvobj_to_rfctl(d) (&(d)->rfctl)
#define rfctl_to_dvobj(r) ((struct dvobj_priv *)(r))
#define dvobj_to_regsty(d) (&(d)->regsty)
#define dvobj_get_primary_adapter(d) ((void *)(d))
#define REGSTY_BW_2G(regsty) CHANNEL_WIDTH_20
#define REGSTY_BW_5G(regsty) CHANNEL_WIDTH_20

#define _enter_critical_bh(l, i) ((void)(l), (void)(i))
#define _exit_critical_bh(l, i) ((void)(l), (void)(i))
#define _enter_critical_mutex_lock(m, x) ((void)(m))
#define _exit_critical_mutex(m, x) ((void)(m))
#define RTW_INFO(...) ((void)0)
#define rtw_warn_on(x) ((void)(x))

static inline bool hal_is_bw_support(void *adapter, u8 bw)
{
	(void)adapter;
	return bw == CHANNEL_WIDTH_20;
}

static inline bool rtw_get_offset_by_chbw(u8 ch, u8 bw, u8 *offset)
{
	(void)ch;
	(void)bw;
	*offset = HAL_PRIME_CHNL_OFFSET_DONT_CARE;
	return true;
}

static inline u8 rtw_get_center_ch(u8 ch, u8 bw, u8 offset)
{
	(void)bw;
	(void)offset;
	return ch;
}

static u8 op_ch_buf;
static inline bool rtw_get_op_chs_by_cch_bw(u8 cch, u8 bw, u8 **op_chs, u8 *op_ch_num)
{
	if (bw != CHANNEL_WIDTH_20)
		return false;
	op_ch_buf = cch;
	*op_chs = &op_ch_buf;
	*op_ch_num = 1;
	return true;
}

static inline bool rtw_is_dfs_ch(u8 ch)
{
	return ch >= 52 && ch <= 144;
}

static inline bool rtw_is_dfs_chbw(u8 ch, u8 bw, u8 offset)
{
	(void)bw;
	(void)offset;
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

static inline bool rtw_is_same_band(u8 a, u8 b)
{
	return (a <= 14) == (b <= 14);
}

int rtw_chset_search_ch(RT_CHANNEL_INFO *ch_set, const u32 ch);
unsigned int rtw_chset_ch_rule(struct dvobj_priv *dvobj, u8 ch, bool in_set, bool passive);
bool rtw_rfctl_chset_can_beacon(struct rf_ctl_t *rfctl, u8 ch, u8 bw, u8 offset);

static inline u8 rtw_chset_is_chbw_valid(RT_CHANNEL_INFO *chset, u8 ch, u8 bw, u8 offset)
{
	(void)bw;
	(void)offset;
	return rtw_chset_search_ch(chset, ch) >= 0;
}

/* the test's rfctl: the non-occupancy marks go by channel number, whichever copy of the set is asked */
extern struct dvobj_priv *test_dvobj;
static inline bool rtw_chset_is_chbw_non_ocp(RT_CHANNEL_INFO *chset, u8 ch, u8 bw, u8 offset)
{
	int i = rtw_chset_search_ch(test_dvobj->rfctl.channel_set, ch);

	(void)chset;
	(void)bw;
	(void)offset;
	return i >= 0 && test_dvobj->rfctl.non_ocp[i];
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
