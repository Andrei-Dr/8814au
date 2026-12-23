/* SPDX-License-Identifier: GPL-2.0 */
/*
 * What the functions of extract.h need from the driver's headers, cut down
 * to the fields they read. The names are the driver's; the values of the
 * state bits and of the scan states only have to differ from one another,
 * since both the functions and the tests use them by name.
 */
#ifndef RX_ANSWER_SHIM_H
#define RX_ANSWER_SHIM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int sint;
typedef int32_t s32;
typedef unsigned long systime;

/* the SA Query procedure's own steps: the driver's header as it is */
#include "rtw_pmf.h"

#define _TRUE 1
#define _FALSE 0
#define _SUCCESS 1
#define _FAIL 0
#define RTW_RX_HANDLED 2
#define ETH_ALEN 6
#define BIT(x) (1U << (x))
#define BUILD_BUG_ON(cond)	_Static_assert(!(cond), #cond)

#define WIFI_ASOC_STATE 0x00000001
#define _FW_LINKED WIFI_ASOC_STATE
#define WIFI_STATION_STATE 0x00000008
#define WIFI_AP_STATE 0x00000010
#define WIFI_ADHOC_STATE 0x00000020
#define _FW_UNDER_LINKING 0x00000080
#define WIFI_SLEEP_STATE 0x00000004
#define WIFI_MP_STATE 0x00010000

#define OFFCHS_NONE 0
#define OFFCHS_LEAVING_OP 1
#define OFFCHS_LEAVE_OP 2
#define OFFCHS_BACKING_OP 3

enum SCAN_STATE {
	SCAN_DISABLE = 0, SCAN_START, SCAN_PS_ANNC_WAIT, SCAN_ENTER, SCAN_PROCESS,
	SCAN_BACKING_OP, SCAN_BACK_OP, SCAN_LEAVING_OP, SCAN_LEAVE_OP,
	SCAN_SW_ANTDIV_BL, SCAN_TO_P2P_LISTEN, SCAN_P2P_LISTEN, SCAN_COMPLETE,
	SCAN_STATE_MAX,
};
#define SS_BACKOP_TX_RESUME BIT(5)

#define WIFI_QOS_DATA_TYPE 0x0080
#define WLAN_REASON_CLASS2_FRAME_FROM_NONAUTH_STA 6
#define WLAN_REASON_CLASS3_FRAME_FROM_NONASSOC_STA 7

typedef struct { int v; } atomic_t;
#define atomic_read(a) ((a)->v)
#define READ_ONCE(x) (x)
#define cmpxchg(ptr, old, new) ({ __typeof__(*(ptr)) o_ = *(ptr); if (o_ == (old)) *(ptr) = (new); o_; })

/* the build with the radar and channel-switch holds, so that the tests can set them */
#define CONFIG_DFS
struct rf_ctl_t { u8 offch_state; atomic_t tx_key_drain; u8 radar_detected; u8 csa_ch; systime opch_back_time; };
#define IS_RADAR_DETECTED(rfctl) ((rfctl)->radar_detected)

struct ss_res { u8 state; u8 backop_flags; };
/* the beacon interval the AP's SA Query wait reads (rtw_sa_query_wait_ms()) */
struct mlme_ext_info { struct { struct { u32 BeaconPeriod; } Configuration; } network; };
struct mlme_ext_priv { struct ss_res sitesurvey_res; u8 cur_channel; struct mlme_ext_info mlmext_info; u16 sa_query_seq; };
#define mlmeext_scan_state(mlmeext) ((mlmeext)->sitesurvey_res.state)
#define mlmeext_chk_scan_backop_flags(mlmeext, flags) ((mlmeext)->sitesurvey_res.backop_flags & (flags))

struct mlme_priv { u32 fw_state; u8 bssid[ETH_ALEN]; };
struct recv_priv { unsigned long class3_answer_time; };
typedef int _irqL;
typedef int _lock;
typedef struct list_head { struct list_head *next, *prev; } _list;
#define get_next(plist) ((plist)->next)
#define rtw_end_of_queue_search(head, plist) ((head) == (plist))
#define LIST_CONTAINOR(ptr, type, member) ((type *)((char *)(ptr) - offsetof(type, member)))
#define NUM_STA 4
typedef struct { int armed; u32 ms; } _timer;
struct sta_cmn { u8 mac_addr[ETH_ALEN]; u16 aid; };
struct _ADAPTER;
struct sta_info {
	int associated;
	u32 state;
	struct _ADAPTER *padapter;
	struct sta_cmn cmn;
	_lock lock;
	u32 session;
	_timer dot11w_expire_timer;
	u32 sa_query_session;
	struct rtw_sa_query sa_query;
	systime sa_query_since;
	u16 listen_interval;
	_list hash_list;
};
struct sta_priv { _lock sta_hash_lock; _list sta_hash[NUM_STA]; u8 tim_bitmap[8]; };
struct xmit_priv { _lock lock; };
#define rtw_ap_sta_associated(psta) ((psta)->associated)

struct dvobj_priv;
typedef struct _ADAPTER {
	struct dvobj_priv *dvobj;
	struct mlme_priv mlmepriv;
	struct mlme_ext_priv mlmeextpriv;
	struct recv_priv recvpriv;
	struct sta_priv stapriv;
	struct xmit_priv xmitpriv;
	u8 mac_addr[ETH_ALEN];
} _adapter;
struct dvobj_priv { struct rf_ctl_t rf_ctl; int iface_nums; _adapter *padapters[2]; u8 oper_channel; };
#define adapter_to_dvobj(a) ((a)->dvobj)
#define adapter_to_rfctl(a) (&(a)->dvobj->rf_ctl)
#define adapter_mac_addr(a) ((a)->mac_addr)
#define get_bssid(pmlmepriv) ((pmlmepriv)->bssid)
#define get_fwstate(pmlmepriv) ((pmlmepriv)->fw_state)
#define check_fwstate(pmlmepriv, state) (((pmlmepriv)->fw_state & (state)) ? _TRUE : _FALSE)
#define MLME_IS_ASOC(a) (((a)->mlmepriv.fw_state & WIFI_ASOC_STATE) != 0)
#define MLME_IS_AP(a) (((a)->mlmepriv.fw_state & WIFI_AP_STATE) != 0)
#define rtw_get_oper_ch(a) ((a)->dvobj->oper_channel)

struct rx_pkt_attrib { u8 dst[ETH_ALEN], src[ETH_ALEN], ta[ETH_ALEN], ra[ETH_ALEN], bssid[ETH_ALEN]; };
struct recv_frame_hdr { u8 *rx_data; struct rx_pkt_attrib attrib; u32 sta_session; };
union recv_frame { struct { struct recv_frame_hdr hdr; } u; };

#define IS_MCAST(a) ((a)[0] & 0x01)
#define _rtw_memcmp(a, b, n) (memcmp((a), (b), (n)) == 0)
#define _rtw_memcpy(d, s, n) memcpy((d), (s), (n))
#define get_frame_sub_type(p) ((void)(p), 0)
#define GetAddr1Ptr(p) ((p) + 4)
#define get_addr2_ptr(p) ((p) + 10)
#define GetAddr3Ptr(p) ((p) + 16)
#define RTW_INFO(...) do { } while (0)

int issue_deauth(_adapter *padapter, unsigned char *da, unsigned short reason);
systime rtw_get_current_time(void);
u32 rtw_get_passing_time_ms(systime start);
struct sta_info *recv_get_stainfo(_adapter *adapter, const u8 *addr, u32 *session);
struct sta_info *rtw_get_stainfo_session(struct sta_priv *pstapriv, const u8 *addr, u32 *session);
void count_rx_stats(_adapter *adapter, union recv_frame *prframe, struct sta_info *sta);
void process_pwrbit_data(_adapter *adapter, union recv_frame *prframe, struct sta_info *sta);
void process_wmmps_data(_adapter *adapter, union recv_frame *prframe, struct sta_info *sta);
bool rtw_rx_may_answer(_adapter *adapter);
bool rtw_radio_on_oper_ch(_adapter *adapter);
void rtw_rx_answer_deauth(_adapter *adapter, u8 *da, u16 reason);

/* the SA Query procedure's retry timer (sa_query_timer_hdl()) */
#define IEEE80211W_RIGHT_KEY 1
#define WLAN_REASON_PREV_AUTH_NOT_VALID 2
#define rtw_sta_timer_due(psta, armed_for) ((psta)->session == (armed_for))
void _enter_critical_bh(_lock *plock, _irqL *pirqL);
void _exit_critical_bh(_lock *plock, _irqL *pirqL);
void issue_action_SA_Query(_adapter *padapter, unsigned char *raddr, unsigned char action, unsigned short tid, u8 key_type);
bool rtw_sta_set_timer(_adapter *padapter, struct sta_info *psta, const u8 *addr, _timer *timer, u32 *session, u32 ms);
bool rtw_sta_rearm_timer(_adapter *padapter, struct sta_info *psta, const u8 *addr, _timer *timer, u32 session, u32 ms);
void _set_timer(_timer *ptimer, u32 delay_time);
void clnt_sa_query_timeout(_adapter *padapter);
void report_sta_timeout_event(_adapter *padapter, u8 *MacAddr, unsigned short reason, u32 session);

/* an AP's request owed to a dozing station (rtw_sa_query_owed(), rtw_sa_query_release()) */
#define CONFIG_AP_MODE
#define _TIM_IE_ 5
static inline bool rtw_tim_map_is_set(_adapter *a, const u8 *map, u8 id) { (void)a; return (map[id >> 3] >> (id & 7)) & 1; }
static inline void rtw_tim_map_set(_adapter *a, u8 *map, u8 id) { (void)a; map[id >> 3] |= 1 << (id & 7); }
void update_beacon(_adapter *padapter, u8 ie_id, u8 *oui, u8 tx, u8 flags);
struct sta_info *rtw_get_stainfo(struct sta_priv *pstapriv, const u8 *hwaddr);

#endif
