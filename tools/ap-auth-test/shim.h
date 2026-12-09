/* SPDX-License-Identifier: GPL-2.0 */
/*
 * What the functions extract.h cuts out of the driver need, for running them
 * in user space: the members of the adapter, the station table and a station
 * entry they touch, the list primitives with the kernel's semantics, and the
 * calls they make into the rest of the driver as recorders. The values of the
 * constants are checked against the driver's headers (Makefile).
 */
#ifndef __AP_AUTH_SHIM_H__
#define __AP_AUTH_SHIM_H__

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int8_t s8;
typedef int32_t s32;
typedef int sint;
typedef unsigned int uint;
typedef unsigned long SIZE_PTR;
typedef int _irqL;
typedef int _lock;
typedef int _timer;

#define CONFIG_AP_MODE 1
#define CONFIG_IEEE80211W
#define CONFIG_IOCTL_CFG80211
#define CONFIG_NATIVEAP_MLME
#define CONFIG_TX_MCAST2UNI
#define CONFIG_RTW_MACADDR_ACL 1

#define GFP_KERNEL 0
#define GFP_ATOMIC 1
typedef int gfp_t;
#define _TRUE 1
#define _FALSE 0
#define _SUCCESS 1
#define _FAIL 0
#define ETH_ALEN 6
#define NUM_STA 8
#define TID_NUM 16
#define WLAN_HDR_A3_LEN 24

/* rtw_mlme.h, rtw_mlme_ext.h */
#define WIFI_ASOC_STATE 0x00000001
#define WIFI_AP_STATE 0x00000010
#define _FW_LINKED WIFI_ASOC_STATE
#define _HW_STATE_AP_ 0x03
#define WIFI_FW_AP_STATE _HW_STATE_AP_
#define WIFI_FW_PRE_LINK 0x00000800
#define WIFI_FW_AUTH_NULL 0x00000100
#define WIFI_FW_AUTH_STATE 0x00000200
#define WIFI_FW_AUTH_SUCCESS 0x00000400
#define WIFI_FW_ASSOC_STATE 0x00002000
#define WIFI_FW_ASSOC_SUCCESS 0x00004000
enum dot11AuthAlgrthmNum {
	dot11AuthAlgrthm_Open = 0,
	dot11AuthAlgrthm_Shared,
	dot11AuthAlgrthm_8021X,
	dot11AuthAlgrthm_Auto,
};
/* ieee80211.h, wifi.h, rtw_security.h */
#define WLAN_STA_MFP (1 << 10)
#define WLAN_AUTH_SAE 3
#define _WEP40_ 0x1
#define _AES_ 0x4
#define _WEP104_ 0x5
#define IEEE80211W_RIGHT_KEY 0x0
#define _STATS_SUCCESSFUL_ 0
#define _STATS_NO_SUPP_ALG_ 13
#define _STATS_OUT_OF_AUTH_SEQ_ 14
#define _STATS_CHALLENGE_FAIL_ 15
#define _STATS_UNABLE_HANDLE_STA_ 17
#define IEEE80211_STYPE_AUTH 0x00B0

/* lists: the kernel's list_head */
typedef struct list_head {
	struct list_head *next, *prev;
} _list;
typedef struct {
	_list queue;
	_lock lock;
} _queue;

static inline void _rtw_init_listhead(_list *l) { l->next = l; l->prev = l; }
static inline void rtw_list_insert_tail(_list *n, _list *head)
{
	n->prev = head->prev;
	n->next = head;
	head->prev->next = n;
	head->prev = n;
}
static inline void rtw_list_delete(_list *n)
{
	n->next->prev = n->prev;
	n->prev->next = n->next;
	_rtw_init_listhead(n);
}
static inline u32 rtw_is_list_empty(_list *l) { return l->next == l; }
static inline _list *get_next(_list *l) { return l->next; }
static inline _list *get_list_head(_queue *q) { return &q->queue; }
static inline int rtw_end_of_queue_search(_list *head, _list *p) { return head == p; }
static inline u32 _rtw_queue_empty(_queue *q) { return rtw_is_list_empty(&q->queue); }
#define LIST_CONTAINOR(ptr, type, member) ((type *)((char *)(ptr) - offsetof(type, member)))
#include <stddef.h>

/* locks: one thread; a lock taken twice or let go untaken is a test failure */
extern int shim_lock_errors;
#define _enter_critical_bh(l, i) do { if ((*(l))++) shim_lock_errors++; (void)(i); } while (0)
#define _exit_critical_bh(l, i) do { if (!(*(l))--) shim_lock_errors++; (void)(i); } while (0)
#define _rtw_spinlock_free(l) do { (void)(l); } while (0)

#define WRITE_ONCE(x, v) ((x) = (v))
#define READ_ONCE(x) (x)
#define le16_to_cpu(x) (x)
#define IS_MCAST(a) ((a)[0] & 0x01)
#define _rtw_memcpy(d, s, n) memcpy((d), (s), (n))
#define _rtw_memset(d, c, n) memset((d), (c), (n))
#define _rtw_memcmp(a, b, n) (memcmp((a), (b), (n)) == 0)
#define MacAddr_isBcst(a) (memcmp((a), "\xff\xff\xff\xff\xff\xff", 6) == 0)
#define RTW_INFO(...) do { } while (0)
#define printk(...) do { } while (0)
#define MAC_FMT "%02x:%02x:%02x:%02x:%02x:%02x"
#define MAC_ARG(x) (x)[0], (x)[1], (x)[2], (x)[3], (x)[4], (x)[5]
#define FUNC_ADPT_FMT "%s"
#define FUNC_ADPT_ARG(a) ""
#define rtw_warn_on(c) do { (void)(c); } while (0)
#define rtw_clear_bit(n, a) do { (void)(n); (void)(a); } while (0)
#define RTW_RECV_ACK_OR_TIMEOUT 0
#define RX_AMPDU_SIZE_INVALID 0xff
#define HAL_ODM_STA_INFO 0
#define RTW_RX_SKIP_DECRYPT 0

#include "rtw_pmf.h"
#include "rtw_rx_trust.h"
#include "rtw_sta_session.h"	/* the module's own session numbers: live, ended, same */

struct sta_xmit_q {
	_queue sta_pending;
	_list tx_pending;
	int qcnt;
};
struct recv_reorder_ctrl {
	void *padapter;
	u8 tid;
	u8 enable;
	u16 indicate_seq;
	u8 started;
	u16 plain_seq;
	u16 trusted_seq;
	u16 bar_reach;
	u16 wend_b;
	u8 wsize_b;
	u8 ampdu_size;
	_queue pending_recvframe_queue;
	unsigned long rec_abba_rsp_ack;
	_timer reordering_ctrl_timer;
};
struct sta_info {
	void *padapter;
	u32 session;
	_lock lock;
	_list list;
	_list hash_list;
	_list asoc_list;
	_list auth_list;
	u32 state;
	u32 flags;
	u8 bpairwise_key_installed;
	unsigned int auth_seq;
	int expire_to;
	int authalg;
	u8 chg_txt[128];
	struct {
		u8 mac_addr[ETH_ALEN];
		u16 aid;
		struct { s8 rssi, rssi_cck, rssi_ofdm; } rssi_stat;
	} cmn;
	struct { u64 val; } dot11txpn;
	struct {
		struct { struct rtw_rx_dup tid_rxseq[16]; } rxcache;
		struct rtw_rx_dup bmc_tid_rxseq[16];
		struct rtw_rx_dup nonqos_rxseq;
		struct rtw_rx_dup nonqos_bmc_rxseq;
		_queue defrag_q;
	} sta_recvpriv;
	struct sta_xmit_priv {
		struct sta_xmit_q vo_q, vi_q, be_q, bk_q;
	} sta_xmitpriv;
	_queue tx_queue;
	_queue sleep_q;
	int sleepq_len;
	struct recv_reorder_ctrl recvreorder_ctrl[16];
	u16 RxMgmtFrameSeqNum;
	u8 tx_q_enable;
	_timer dot11w_expire_timer;
	_timer addba_retry_timer;
	u8 sleepq_ac_len, qos_info, max_sp_len, uapsd_bk, uapsd_be, uapsd_vi, uapsd_vo, has_legacy_ac;
	u8 under_exist_checking;
	int st_ctl;
	struct rtw_sa_query sa_query;
	u32 sa_query_session;
	u16 capability;
	u32 wpa_pairwise_cipher, wpa2_pairwise_cipher;
	u8 *pauth_frame;
	u32 auth_len;
	u64 auth_cookie;
	u8 *passoc_req;
	u32 assoc_req_len;
};
struct _ADAPTER;
struct sta_priv {
	struct _ADAPTER *padapter;
	_list sta_hash[NUM_STA];
	_lock sta_hash_lock;
	u32 sta_hash_gen;
	_queue free_sta_queue;
	int asoc_sta_count;
	u64 tx_pn_floor;
	u32 session_last;
	struct sta_info *bcmc_entry;	_list asoc_list;
	_lock asoc_list_lock;
	int asoc_list_cnt;
	_list auth_list;
	_lock auth_list_lock;
	int auth_list_cnt;
	int auth_to, assoc_to, expire_to;
	u8 sta_dz_bitmap[8], tim_bitmap[8];
	struct sta_info *sta_aid[NUM_STA];
};
struct hw_xmit { int accnt; };
struct security_priv { u32 dot11AuthAlgrthm, dot11PrivacyAlgrthm; };
typedef struct { struct { u32 SsidLength; u8 Ssid[32]; } Ssid; } WLAN_BSSID_EX;
struct mlme_ext_info { u32 state; WLAN_BSSID_EX network; };
struct mlme_ext_priv { struct mlme_ext_info mlmext_info; };
struct mlme_priv { u32 fw_state; };
struct xmit_priv { struct hw_xmit hwxmits[4]; _lock lock; };
struct recv_priv { _queue free_recv_queue; };
struct wireless_dev { int unused; };
typedef struct _ADAPTER {
	struct sta_priv stapriv;
	struct security_priv securitypriv;
	struct mlme_ext_priv mlmeextpriv;
	struct mlme_priv mlmepriv;
	struct xmit_priv xmitpriv;
	struct recv_priv recvpriv;
	struct { u32 report_mgmt; } wdev_data;
	struct wireless_dev *rtw_wdev;
} _adapter, *PADAPTER;
struct rx_pkt_attrib {
	u8 hdrlen, encrypt, key_index, iv_len, icv_len;
	u16 pkt_len;
};
struct recv_frame_hdr {
	_list list;
	u8 *rx_data;
	uint len;
	struct rx_pkt_attrib attrib;
	struct sta_info *psta;
};
union recv_frame {
	union {
		_list list;
		struct recv_frame_hdr hdr;
	} u;
};

#define MLME_IS_ASOC(a) (((a)->mlmepriv.fw_state & WIFI_ASOC_STATE) != 0)
#define adapter_wdev_data(a) (&(a)->wdev_data)
#define GET_CFG80211_REPORT_MGMT(w, t) (((w)->report_mgmt & (1u << ((t) >> 4))) > 0)
#define GetPrivacy(f) (((f)[1] & 0x40) != 0)
#define get_addr2_ptr(f) ((f) + 10)

static inline u32 wifi_mac_hash(const u8 *mac) { return mac[5] & (NUM_STA - 1); }
static inline u64 rtw_tx_key_pn_floor(u64 a, u64 b) { return a > b ? a : b; }
static inline u64 rtw_tx_key_sta_end(struct sta_info *p) { return p->dot11txpn.val; }
static inline int rtw_sta_timer_due(struct sta_info *p, u32 s) { (void)p; (void)s; return 1; }

/* the rest of the driver: recorders (main.c) */
struct sta_info *rtw_alloc_stainfo(struct sta_priv *pstapriv, const u8 *hwaddr);
void _rtw_init_stainfo(struct sta_info *psta);
u32 rtw_free_stainfo(_adapter *padapter, struct sta_info *psta);
struct sta_info *rtw_get_stainfo_locked(struct sta_priv *pstapriv, const u8 *hwaddr);
struct sta_info *rtw_get_stainfo(struct sta_priv *pstapriv, const u8 *hwaddr);
struct sta_info *rtw_get_stainfo_session(struct sta_priv *pstapriv, const u8 *hwaddr, u32 *session);
unsigned int OnAuth(_adapter *padapter, union recv_frame *precv_frame);
unsigned int OnAction_sa_query(_adapter *padapter, union recv_frame *precv_frame);

void issue_auth(_adapter *padapter, struct sta_info *psta, unsigned short status);
void rtw_sa_query_start(_adapter *padapter, struct sta_info *psta);
void issue_action_SA_Query(_adapter *padapter, unsigned char *raddr, unsigned char action, unsigned short tid, u8 key_type);
void rtw_cfg80211_rx_mframe(_adapter *adapter, union recv_frame *rframe, const char *msg);
int rtw_wep_decrypt(_adapter *padapter, u8 *precvframe);
u8 rtw_access_ctrl(_adapter *adapter, const u8 *mac_addr);
u16 rtw_ap_linking_test_force_auth_fail(void);
void get_random_bytes(void *buf, int n);
void rtw_rx_drop(void *recvpriv, int reason);
u8 rtw_is_pre_link_sta(struct sta_priv *stapriv, u8 *addr);

#define rtw_mi_update_iface_status(m, s) do { (void)(m); (void)(s); } while (0)
#define rtw_sta_session_restart(a, p) do { (void)(a); (void)(p); } while (0)
#define rtw_free_xmitframe_queue(x, q) do { (void)(x); (void)(q); } while (0)
#define _rtw_deinit_queue(q) do { (void)(q); } while (0)
#define rtw_os_wake_queue_at_free_stainfo(a, c) do { (void)(a); (void)(c); } while (0)
#define rtw_rx_park_drop_sta(a, p) do { (void)(a); (void)(p); } while (0)
#define rtw_free_recvframe(f, q) do { (void)(f); (void)(q); } while (0)
#define _cancel_timer_nowait(t) do { (void)(t); } while (0)
#define _cancel_timer_ex(t) do { (void)(t); } while (0)
#define rtw_rx_reorder_end_drop(a, c) do { (void)(a); (void)(c); } while (0)
#define rtw_hal_set_odm_var(a, v, p, s) do { (void)(a); (void)(p); } while (0)
#define rtw_release_macid(a, p) do { (void)(a); (void)(p); } while (0)
#define rtw_alloc_macid(a, p) do { (void)(a); (void)(p); } while (0)
#define rtw_tim_map_clear(a, m, id) do { (void)(a); (void)(m); (void)(id); } while (0)
#define rtw_st_ctl_deinit(c) do { (void)(c); } while (0)
#define rtw_st_ctl_init(c) do { (void)(c); } while (0)
#define rtw_sta_stats_reset(a, p) do { (void)(a); (void)(p); } while (0)
#define rtw_stainfo_zero(p) memset((p), 0, sizeof(*(p)))
/* the queues an entry's free walks or unlinks, as the driver's own init leaves them */
#define _rtw_init_sta_xmit_priv(x) do { \
		_rtw_init_listhead(&(x)->vo_q.tx_pending); _rtw_init_listhead(&(x)->vo_q.sta_pending.queue); \
		_rtw_init_listhead(&(x)->vi_q.tx_pending); _rtw_init_listhead(&(x)->vi_q.sta_pending.queue); \
		_rtw_init_listhead(&(x)->be_q.tx_pending); _rtw_init_listhead(&(x)->be_q.sta_pending.queue); \
		_rtw_init_listhead(&(x)->bk_q.tx_pending); _rtw_init_listhead(&(x)->bk_q.sta_pending.queue); \
	} while (0)
#define _rtw_init_sta_recv_priv(r) _rtw_init_listhead(&(r)->defrag_q.queue)


/* OnAssocReq(): the frame types and fields it reads, and what it calls */
#define WIFI_ASSOCREQ 0x00
#define WIFI_ASSOCRSP 0x10
#define WIFI_REASSOCREQ 0x20
#define WIFI_REASSOCRSP 0x30
#define get_frame_sub_type(p) ((p)[0] & 0xfc)
#define _ASOCREQ_IE_OFFSET_ 4
#define _REASOCREQ_IE_OFFSET_ 10
#define IEEE80211_3ADDR_LEN 24
#define _RSON_CLS2_ 6
#define _STATS_FAILURE_ 1
#define _STATS_REFUSED_TEMPORARILY_ 30
#define WLAN_STATUS_AP_UNABLE_TO_HANDLE_NEW_STA 17
#define WLAN_STA_HT (1 << 11)
#define WLAN_STA_VHT (1 << 14)
#define WPA_CIPHER_TKIP (1 << 3)
#define RTW_GET_LE16(a) ((u16) (((a)[1] << 8) | (a)[0]))
typedef enum { ParseOK = 0, ParseUnknown = 1, ParseFailed = -1 } ParseRes;
struct rtw_ieee802_11_elems { u8 *ssid; u8 ssid_len; };
ParseRes rtw_ieee802_11_parse_elems(u8 *start, uint len, struct rtw_ieee802_11_elems *elems, int show_errors);
u16 rtw_ap_linking_test_force_asoc_fail(void);
void rtw_ap_parse_sta_capability(_adapter *adapter, struct sta_info *sta, u8 *cap);
u16 rtw_ap_parse_sta_supported_rates(_adapter *adapter, struct sta_info *sta, u8 *tlv_ies, u16 tlv_ies_len);
u16 rtw_ap_parse_sta_security_ie(_adapter *adapter, struct sta_info *sta, struct rtw_ieee802_11_elems *elems);
void rtw_ap_parse_sta_wmm_ie(_adapter *adapter, struct sta_info *sta, u8 *tlv_ies, u16 tlv_ies_len);
void rtw_ap_parse_sta_ht_ie(_adapter *adapter, struct sta_info *sta, struct rtw_ieee802_11_elems *elems);
void rtw_ap_parse_sta_vht_ie(_adapter *adapter, struct sta_info *sta, struct rtw_ieee802_11_elems *elems);
u16 rtw_aid_alloc(_adapter *adapter, struct sta_info *sta);
void bss_cap_update_on_sta_join(_adapter *padapter, struct sta_info *psta);
void sta_info_update(_adapter *padapter, struct sta_info *psta);
void issue_asocrsp(_adapter *padapter, unsigned short status, struct sta_info *pstat, int pkt_type);
int issue_deauth(_adapter *padapter, unsigned char *da, unsigned short reason);
void report_add_sta_event(_adapter *padapter, unsigned char *MacAddr);
void *rtw_zmalloc(u32 sz);
void rtw_mfree(void *pbuf, u32 sz);
unsigned int OnAssocReq(_adapter *padapter, union recv_frame *precv_frame);

/* rtw_sae_preprocess(): the header of a frame user space hands over to be sent */
struct rtw_ieee80211_hdr_3addr {
	u16 frame_ctl;
	u16 duration_id;
	u8 addr1[ETH_ALEN];
	u8 addr2[ETH_ALEN];
	u8 addr3[ETH_ALEN];
	u16 seq_ctl;
} __attribute__((packed));
#define GetAddr1Ptr(f) ((u8 *)(f) + 4)
int rtw_sae_preprocess(_adapter *adapter, const u8 *buf, u32 len, u8 tx, u64 cookie);

/* rtw_cfg80211_mgmt_tx_verdict(): the TX status of a held frame, recorded */
struct shim_verdict { u64 cookie; u32 len; bool ack; gfp_t gfp; };
extern struct shim_verdict shim_verdicts[16];
extern int shim_verdict_n;
void rtw_cfg80211_mgmt_tx_verdict(struct wireless_dev *wdev, u64 cookie, const u8 *buf, size_t len, bool ack, gfp_t gfp);

#endif /* __AP_AUTH_SHIM_H__ */
