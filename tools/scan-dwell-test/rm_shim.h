/* SPDX-License-Identifier: GPL-2.0 */
/*
 * What rm_sitesurvey() (core/rtw_rm.c, cut out whole by the Makefile) needs
 * around it on the build host: the types it names, with the fields it uses,
 * and nothing of the driver.
 */
#ifndef RM_SHIM_H
#define RM_SHIM_H

#include <stdint.h>
#include <string.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int sint;

#define _SUCCESS 1
#define _FAIL 0
#define RTW_INFO(...) do { } while (0)
#define _rtw_memset(p, v, n) memset((p), (v), (n))
#define _rtw_memcpy(d, s, n) memcpy((d), (s), (n))

#define MAX_OP_CHANNEL_SET_NUM 11
#define RTW_SSID_SCAN_AMOUNT 9
#define RTW_CHANNEL_SCAN_AMOUNT (14 + 37)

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
	u16 meas_duration;	/* the duration a measurement request named: the timeout estimate only */
	u8 igi;
	u8 bw;
};

typedef struct _adapter {
	struct {
		u8 cur_channel;
	} mlmeextpriv;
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

u8 rm_get_oper_class_via_ch(u8 ch);
int rm_get_ch_set(struct rtw_ieee80211_channel *pch_set, u8 op_class, u8 ch_num);
u8 rtw_sitesurvey_cmd(_adapter *padapter, struct sitesurvey_parm *pparm);

#endif /* RM_SHIM_H */
