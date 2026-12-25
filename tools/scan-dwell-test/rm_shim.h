/* SPDX-License-Identifier: GPL-2.0 */
/*
 * What rm_sitesurvey() (core/rtw_rm.c) and rtw_sitesurvey_cmd()
 * (core/rtw_cmd.c), both cut out whole by the Makefile, need around them on
 * the build host: the types they name, with the fields they use, and nothing
 * of the driver. Configuration: none of CONFIG_LPS, CONFIG_P2P_PS.
 */
#ifndef RM_SHIM_H
#define RM_SHIM_H

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int sint;
typedef u32 systime;
typedef int _irqL;

#define _TRUE 1
#define _FALSE 0
#define _SUCCESS 1
#define _FAIL 0
#define RTW_INFO(...) do { } while (0)
#define _rtw_memset(p, v, n) memset((p), (v), (n))
#define _rtw_memcpy(d, s, n) memcpy((d), (s), (n))
#define rtw_zmalloc(sz) calloc(1, (sz))
#define rtw_mfree(p, sz) free(p)

#define MAX_OP_CHANNEL_SET_NUM 11
#define RTW_SSID_SCAN_AMOUNT 9
#define RTW_CHANNEL_SCAN_AMOUNT (14 + 37)
#define _FW_UNDER_SURVEY 0x0800
#define LED_CTL_SITE_SURVEY 1

typedef struct {
	u32 SsidLength;
	u8 Ssid[32];
} NDIS_802_11_SSID;

struct rtw_ieee80211_channel {
	u16 hw_value;
	u32 flags;
};

/* the request of a survey: the fields of include/rtw_cmd.h that a caller sets */
struct sitesurvey_parm {
	sint scan_mode;
	u8 ssid_num;
	u8 ch_num;
	NDIS_802_11_SSID ssid[RTW_SSID_SCAN_AMOUNT];
	struct rtw_ieee80211_channel ch[RTW_CHANNEL_SCAN_AMOUNT];
	u32 token;
	u16 duration;		/* the dwell per channel a user's request named: the channel timer */
	u16 meas_duration;	/* the duration a measurement request named */
	u8 igi;
	u8 bw;
};

struct cmd_obj {
	int cmdcode;
	u8 *parmbuf;
};

struct cmd_priv { int unused; };

/* the lock is a count of its holders: one at most */
struct mlme_priv {
	u32 fw_state;
	sint scan_mode;
	systime scan_start_time;
	int lock;
};

typedef struct _adapter {
	struct mlme_priv mlmepriv;
	struct {
		u8 cur_channel;
		u8 scan_abort;
		u8 scan_aborted;
		u32 survey_seq;
	} mlmeextpriv;
	struct cmd_priv cmdpriv;
} _adapter;

struct sta_info {
	_adapter *padapter;
};

struct rm_obj {
	u32 rmid;
	struct sta_info *psta;
	struct {
		u8 op_class;
		u8 ch_num;
		u8 m_mode;
		u16 meas_dur;
		u8 ch_set_ch_amount;
		struct rtw_ieee80211_channel ch_set[MAX_OP_CHANNEL_SET_NUM];
		struct {
			struct {
				NDIS_802_11_SSID ssid;
			} bcn;
		} opt;
	} q;
};

#define _enter_critical_bh(l, irql) do { (void)(irql); if ((*(l))++) abort(); } while (0)
#define _exit_critical_bh(l, irql) do { (void)(irql); if (--(*(l))) abort(); } while (0)

#define check_fwstate(m, s) (((m)->fw_state & (s)) ? _TRUE : _FALSE)
#define set_fwstate(m, s) ((m)->fw_state |= (s))
#define _clr_fwstate_(m, s) ((m)->fw_state &= ~(u32)(s))

#define _SiteSurvey_CMD_ 1
#define GEN_CMD_CODE(cmd) cmd ## _CMD_
#define init_h2fwcmd_w_parm_no_rsp(pcmd, pparm, code) \
	do { (pcmd)->parmbuf = (u8 *)(pparm); (pcmd)->cmdcode = (code); } while (0)
#define mlme_set_scan_to_timer(mlme, ms) ((void)(mlme), (void)(ms))

u8 rm_get_oper_class_via_ch(u8 ch);
int rm_get_ch_set(struct rtw_ieee80211_channel *pch_set, u8 op_class, u8 ch_num);
u8 rtw_sitesurvey_cmd(_adapter *padapter, struct sitesurvey_parm *pparm);
u8 rtw_enqueue_cmd(struct cmd_priv *pcmdpriv, struct cmd_obj *cmd);
void rtw_free_network_queue(_adapter *padapter, u8 isfreeall);
u32 rtw_scan_timeout_decision(_adapter *padapter, u16 duration);
void rtw_led_control(_adapter *padapter, int action);
systime rtw_get_current_time(void);

#endif /* RM_SHIM_H */
