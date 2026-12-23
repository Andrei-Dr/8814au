/* SPDX-License-Identifier: GPL-2.0 */
/*
 * What the TDLS channel switch request handler of core/rtw_tdls.c needs to
 * compile and run in user space: the types it touches, cut down to the
 * members it touches; the constants, as the driver's headers have them (the
 * Makefile looks each one up); and the rest of the driver as recorders. The
 * helper it walks a frame's elements with is cut out beside it.
 */
#ifndef __TDLS_CHSW_SHIM_H__
#define __TDLS_CHSW_SHIM_H__

#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include "rxparse_host.h"
#include "rtw_chplan_rules.h"

typedef int sint;
typedef unsigned int uint;

#define _FAIL		0
#define _SUCCESS	1
#define _TRUE		1
#define _FALSE		0
#define ETH_ALEN	6
#define BIT(x)		(1u << (x))

#define LLC_HEADER_SIZE		6
#define ETH_TYPE_LEN		2
#define PAYLOAD_TYPE_LEN	1
#define TDLS_CH_SWITCH_TIME	15
#define TDLS_CH_SWITCH_TIMEOUT	30

#define HAL_PRIME_CHNL_OFFSET_DONT_CARE	0
#define HAL_PRIME_CHNL_OFFSET_LOWER	1
#define HAL_PRIME_CHNL_OFFSET_UPPER	2
enum { EXTCHNL_OFFSET_NO_EXT = 0, EXTCHNL_OFFSET_UPPER = 1, EXTCHNL_OFFSET_LOWER = 3 };
enum { CHANNEL_WIDTH_20 = 0, CHANNEL_WIDTH_40 = 1 };
enum { BAND_ON_2_4G = 0, BAND_ON_5G = 1 };
#define EID_SecondaryChnlOffset	62
#define _LINK_ID_IE_		101
#define _CH_SWITCH_TIMING_	104

#define TDLS_CH_SWITCH_PREPARE_STATE	BIT(15)
#define TDLS_CH_SW_INITIATOR_STATE	BIT(18)
enum TDLS_option {
	TDLS_ESTABLISHED = 1,
	TDLS_ISSUE_PTI,
	TDLS_CH_SW_RESP,
	TDLS_CH_SW_PREPARE,
	TDLS_CH_SW_START,
	TDLS_CH_SW_TO_OFF_CHNL,
	TDLS_CH_SW_TO_BASE_CHNL_UNSOLICITED,
	TDLS_CH_SW_TO_BASE_CHNL,
	TDLS_CH_SW_END_TO_BASE_CHNL,
	TDLS_CH_SW_END,
};
/* a tag: the recorder below does not look at it */
#define HW_VAR_CH_SW_NEED_TO_TAKE_CARE_IQK_INFO	1

#define RTW_GET_LE16(a) ((u16) (((a)[1] << 8) | (a)[0]))

typedef struct { int counter; } ATOMIC_T;
#define ATOMIC_READ(v)	((v)->counter)
typedef struct { int armed; } _timer;

/* the element header the handler walks with */
typedef struct _NDIS_802_11_VARIABLE_IEs {
	u8  ElementID;
	u8  Length;
	u8  data[];
} NDIS_802_11_VARIABLE_IEs, *PNDIS_802_11_VARIABLE_IEs;

struct tdls_ch_switch {
	u32	ch_sw_state;
	ATOMIC_T	chsw_on;
	u8	addr[ETH_ALEN];
	u8	off_ch_num;
	u8	ch_offset;
	u32	cur_time;
	u8	delay_switch_back;
};
struct tdls_info { struct tdls_ch_switch chsw_info; };
struct sta_priv { int unused; };
struct mlme_ext_priv { u8 cur_channel; u8 cur_bwmode; u8 cur_ch_offset; };
struct rf_ctl_t { int unused; };
typedef struct _ADAPTER {
	struct tdls_info tdlsinfo;
	struct sta_priv stapriv;
	struct mlme_ext_priv mlmeextpriv;
	struct rf_ctl_t rfctl;
} _adapter;
#define adapter_to_rfctl(adapter)	(&(adapter)->rfctl)

struct rx_pkt_attrib { u8 hdrlen; u8 iv_len; u8 icv_len; };
struct recv_frame_hdr { u8 *rx_data; uint len; struct rx_pkt_attrib attrib; };
union recv_frame { union { struct recv_frame_hdr hdr; } u; };

struct sta_info {
	struct { u8 mac_addr[ETH_ALEN]; } cmn;
	u16	ch_switch_time;
	u16	ch_switch_timeout;
	_timer	ch_sw_monitor_timer;
};

/* what the test sets up, and what the handler did */
#define SHIM_MAX	8
static struct {
	bool chsw_allowed, band_5g, take_care_iqk, iqk_known;
	/*
	 * the channel set in force: every channel, width and side it has; whether
	 * the set scans it passively, and whether it needs radar detection. The
	 * recorder of rtw_rfctl_chset_can_beacon() asks the driver's own rule
	 * about them (rtw_chset_ch_rule(), below); detects_radar: the build
	 * does radar detection itself and knows its DFS region.
	 */
	struct { u8 ch, bw, offset; bool passive, radar; } has[SHIM_MAX];
	int n_has;
	bool detects_radar;
	/* what it was asked about */
	struct { u8 ch, bw, offset; } asked[SHIM_MAX];
	int n_asked;
	u8 cmd[SHIM_MAX];
	int n_cmd;
} shim;

/* log lines are not printed, but written: their arguments are read, as the driver reads them */
static char shim_logbuf[512];
#define RTW_INFO(...)	snprintf(shim_logbuf, sizeof(shim_logbuf), __VA_ARGS__)

static u8 rtw_tdls_is_chsw_allowed(_adapter *padapter)
{
	return shim.chsw_allowed;
}

static bool hal_is_band_support(_adapter *adapter, u8 band)
{
	return band == BAND_ON_5G ? shim.band_5g : true;
}

static u8 rtw_rfctl_chset_is_chbw_valid(struct rf_ctl_t *rfctl, u8 ch, u8 bw, u8 offset)
{
	int i;

	if (shim.n_asked < SHIM_MAX) {
		shim.asked[shim.n_asked].ch = ch;
		shim.asked[shim.n_asked].bw = bw;
		shim.asked[shim.n_asked].offset = offset;
	}
	shim.n_asked++;
	for (i = 0; i < shim.n_has; i++)
		if (shim.has[i].ch == ch && shim.has[i].bw == bw && shim.has[i].offset == offset)
			return 1;
	return 0;
}

/*
 * The rule of the set is the driver's own text (rtw_chset_ch_rule(), cut out
 * of core/rtw_mlme_ext.c whole into rule_extract.h), as a build with DFS
 * master support compiles it: where a case says the build detects radar it
 * knows its DFS region, and where not it answers as the default build does.
 */
struct dvobj_priv;
static bool shim_rule_radar;	/* what the rule is asked about is a radar channel */

static bool rtw_is_dfs_ch(u8 ch)
{
	return shim_rule_radar;
}

static bool rtw_odm_dfs_domain_unknown(struct dvobj_priv *dvobj)
{
	return !shim.detects_radar;
}

#define CONFIG_DFS 1
#define CONFIG_DFS_MASTER 1
#include "rule_extract.h"
#undef CONFIG_DFS_MASTER
#undef CONFIG_DFS

static bool rtw_rfctl_chset_can_beacon(struct rf_ctl_t *rfctl, u8 ch, u8 bw, u8 offset)
{
	int i;

	for (i = 0; i < shim.n_has; i++)
		if (shim.has[i].ch == ch && shim.has[i].bw == bw && shim.has[i].offset == offset) {
			shim_rule_radar = shim.has[i].radar;
			return !(rtw_chset_ch_rule(NULL, ch, true, shim.has[i].passive) & (RTW_REGD_CH_DISABLED | RTW_REGD_CH_NO_IR));
		}
	return false;
}

static u8 rtw_is_dfs_chbw(u8 ch, u8 bw, u8 offset)
{
	int i;

	for (i = 0; i < shim.n_has; i++)
		if (shim.has[i].ch == ch && shim.has[i].bw == bw && shim.has[i].offset == offset)
			return shim.has[i].radar;
	return 0;
}

static void rtw_hal_get_hwreg(_adapter *padapter, u8 variable, u8 *val)
{
	*val = shim.take_care_iqk;
}

static u8 rtw_get_center_ch(u8 ch, u8 bw, u8 offset)
{
	return ch;
}

static s8 rtw_hal_ch_sw_iqk_info_search(_adapter *padapter, u8 central_chnl, u8 bw_mode)
{
	return shim.iqk_known ? 0 : -1;
}

static u8 rtw_tdls_cmd(_adapter *padapter, u8 *addr, u8 option)
{
	if (shim.n_cmd < SHIM_MAX)
		shim.cmd[shim.n_cmd] = option;
	shim.n_cmd++;
	return _SUCCESS;
}

static void _cancel_timer_ex(_timer *ptimer)
{
	ptimer->armed = 0;
}

/* the driver's compare answers _TRUE for equal */
static int _rtw_memcmp(const void *dst, const void *src, u32 sz)
{
	return !memcmp(dst, src, sz);
}
#define _rtw_memcpy(dst, src, sz)	memcpy((dst), (src), (sz))

#endif /* __TDLS_CHSW_SHIM_H__ */
