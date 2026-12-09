/* SPDX-License-Identifier: GPL-2.0 */
/*
 * What the two scan functions and the channel plan command need of the driver
 * to compile on the host (scan_test.c): the types and calls they name, as far
 * as they matter to what the functions decide. The functions themselves are
 * cut out of core/rtw_mlme_ext.c and core/rtw_cmd.c whole (see the Makefile),
 * not copied.
 *
 * Configuration of the build as the Makefile sets it, where it changes what
 * a scan step decides: CONFIG_P2P and CONFIG_IOCTL_CFG80211. Left out, because
 * they only add branches this test does not look at: CONFIG_DFS,
 * CONFIG_SCAN_BACKOP, the ACS debug and the fixed channel debug.
 */
#ifndef SCAN_SHIM_H
#define SCAN_SHIM_H

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#define CONFIG_P2P 1
#define CONFIG_IOCTL_CFG80211 1

typedef unsigned char u8;
typedef unsigned int u32;
typedef int s32;

#define _TRUE 1
#define _FALSE 0
#define _SUCCESS 1
#define _FAIL 0
#define H2C_SUCCESS 0
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define __func__ __func__

typedef enum { SCAN_PASSIVE = 0, SCAN_ACTIVE } RT_SCAN_TYPE;
enum { SCAN_PROCESS = 1, SCAN_COMPLETE, SCAN_TO_P2P_LISTEN, SCAN_BACKING_OP, SCAN_SW_ANTDIV_BL };

#define RTW_IEEE80211_CHAN_PASSIVE_SCAN 0x2
#define RTW_SSID_SCAN_AMOUNT 2
#define RTW_CHANNEL_SCAN_AMOUNT 8
#define HAL_PRIME_CHNL_OFFSET_DONT_CARE 0
#define CHANNEL_WIDTH_20 0
#define MAX_CHANNEL_NUM 8

struct rtw_ieee80211_channel {
	u32 hw_value;
	u32 flags;
};

typedef struct { u32 SsidLength; u8 Ssid[32]; } NDIS_802_11_SSID;

typedef struct { u8 ChannelNum; RT_SCAN_TYPE ScanType; } RT_CHANNEL_INFO;

struct rf_ctl_t { RT_CHANNEL_INFO channel_set[MAX_CHANNEL_NUM]; int chplan_mutex; };

struct ss_res {
	int channel_idx;
	int ch_num;
	struct rtw_ieee80211_channel ch[RTW_CHANNEL_SCAN_AMOUNT];
	int ssid_num;
	NDIS_802_11_SSID ssid[RTW_SSID_SCAN_AMOUNT];
	int scan_mode;
	int dfs_ch_ssid_scan;
};

struct mlme_ext_priv { struct ss_res sitesurvey_res; };

struct wifidirect_info {
	struct { int scan_op_ch_only; u8 operation_ch[4]; } rx_invitereq_info;
	struct { int scan_op_ch_only; u8 operation_ch[4]; } p2p_info;
	u8 social_chan[4];
	int findphase_social;
};

struct registry_priv { int wifi_spec; };
struct cmd_priv { int sctx_mutex; };

typedef struct _ADAPTER {
	struct mlme_ext_priv mlmeextpriv;
	struct rf_ctl_t rfctl;
	struct wifidirect_info wdinfo;
	struct registry_priv registrypriv;
	struct cmd_priv cmdpriv;
	int is_p2p_scan;
} _adapter;

#define adapter_to_rfctl(a) (&(a)->rfctl)
#define rtw_p2p_findphase_ex_is_social(wd) ((wd)->findphase_social)
#define rtw_p2p_findphase_ex_is_needed(wd) 0
#define rtw_warn_on(x) (warn_on_count += (x) ? 1 : 0)

int rtw_chset_search_ch(RT_CHANNEL_INFO *ch_set, const u32 ch);

extern int warn_on_count;
void scan_abort_hdl(_adapter *a);
void set_channel_bwmode(_adapter *a, u8 ch, int off, int bw);
bool rtw_cfg80211_is_p2p_scan(_adapter *a);
void issue_probereq_p2p(_adapter *a, NDIS_802_11_SSID *ssid);
void issue_probereq(_adapter *a, NDIS_802_11_SSID *ssid, u8 *da);
void issue_probereq_ex(_adapter *a, NDIS_802_11_SSID *ssid, u8 *da, u8 ch, bool append_wps, int try_cnt, int wait_ms);

/* ---- the channel plan command ---- */
#define RTW_CMDF_DIRECTLY 0x1
#define RTW_CMDF_WAIT_ACK 0x2
#define _SetChannelPlan_CMD_ 1
enum { RTW_SCTX_SUBMITTED = -1, RTW_SCTX_DONE_SUCCESS = 0, RTW_SCTX_DONE_UNKNOWN = 1 };

struct submit_ctx { int status; };
struct country_chplan { u8 chplan; };
struct SetChannelPlan_param { const struct country_chplan *country_ent; u8 channel_plan; };
struct cmd_obj { struct submit_ctx *sctx; void *parmbuf; int cmdcode; };

#define GEN_CMD_CODE(cmd) cmd ## _CMD_
#define init_h2fwcmd_w_parm_no_rsp(pcmd, pparm, code) \
	do { (pcmd)->parmbuf = (u8 *)(pparm); (pcmd)->cmdcode = (code); } while (0)
#define rtw_zmalloc(sz) calloc(1, (sz))
#define rtw_mfree(p, sz) free(p)
#define _enter_critical_mutex_lock(m, x) ((void)(m))
#define _exit_critical_mutex(m, x) ((void)(m))

u8 rtw_hal_is_disable_sw_channel_plan(_adapter *a);
bool rtw_is_channel_plan_valid(u8 chplan);
void rtw_sctx_init(struct submit_ctx *sctx, int timeout_ms);
u8 rtw_enqueue_cmd(struct cmd_priv *pcmdpriv, struct cmd_obj *cmdobj);
void rtw_sctx_wait(struct submit_ctx *sctx, const char *msg);
u8 set_chplan_hdl(_adapter *a, u8 *pbuf);
/* the plan change made here, under chplan_mutex, when no command thread runs */
u8 set_chplan_locked(_adapter *a, u8 *pbuf);
bool rtw_cmd_thread_runs(_adapter *a);
#include "rtw_cmd_rules.h"
enum rtw_cmd_next rtw_cmd_wait(_adapter *a, struct cmd_obj *obj, struct submit_ctx *sctx, bool *taken_back);
#define RTW_WARN(...) do { } while (0)

#endif
