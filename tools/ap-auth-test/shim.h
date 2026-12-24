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
/* a work item: queued or not, and what runs it (the table's reap, a station's queue work) */
typedef struct shim_work { void (*func)(struct shim_work *); int pending; } _workitem;
#define _set_workitem(w) ((w)->pending = 1)
#define _cancel_workitem_sync(w) ((w)->pending = 0)
#define synchronize_rcu() do { } while (0)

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
	dot11AuthAlgrthm_WAPI,
};
/* ieee80211.h, wifi.h, rtw_security.h */
#define WLAN_STA_MFP (1 << 10)
#define WLAN_AUTH_SAE 3
#define _NO_PRIVACY_ 0x0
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
static inline void shim_list_splice(_list *list, _list *prev, _list *next)
{
	_list *first = list->next, *last = list->prev;

	first->prev = prev;
	prev->next = first;
	last->next = next;
	next->prev = last;
}
static inline void rtw_list_splice_init(_list *list, _list *head)
{
	if (list->next != list) {
		shim_list_splice(list, head, head->next);
		list->next = list->prev = list;
	}
}
static inline void rtw_list_splice_tail(_list *list, _list *head)
{
	if (list->next != list)
		shim_list_splice(list, head->prev, head);
}
static inline _list *get_next(_list *l) { return l->next; }
static inline _list *get_list_head(_queue *q) { return &q->queue; }
static inline int rtw_end_of_queue_search(_list *head, _list *p) { return head == p; }
static inline u32 _rtw_queue_empty(_queue *q) { return rtw_is_list_empty(&q->queue); }
#define LIST_CONTAINOR(ptr, type, member) ((type *)((char *)(ptr) - offsetof(type, member)))
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#include <stddef.h>

/* locks: one thread; a lock taken twice or let go untaken is a test failure */
extern int shim_lock_errors;
/*
 * What happens to the station while a caller of rtw_get_stainfo_session()
 * is between its lookup and its entry into the critical section over the
 * entry: run enter_hook once, at entering this lock, before taking it.
 * Same one-shot discipline as alloc_hook.
 */
extern void (*enter_hook)(void);
extern _lock *enter_hook_at;
#define _enter_critical_bh(l, i) do { \
	if (enter_hook_at && (l) == enter_hook_at) { \
		void (*hook)(void) = enter_hook; \
		enter_hook_at = NULL; \
		enter_hook = NULL; \
		if (hook) \
			hook(); \
	} \
	if ((*(l))++) \
		shim_lock_errors++; \
	(void)(i); \
} while (0)
#define _exit_critical_bh(l, i) do { if (!(*(l))--) shim_lock_errors++; (void)(i); } while (0)
#define _rtw_spinlock_free(l) do { (void)(l); } while (0)
/* a plain spinlock (the port of an entry is written under one), counted as the others are */
#define spin_lock(l) do { if ((*(l))++) shim_lock_errors++; } while (0)
#define spin_unlock(l) do { if (!(*(l))--) shim_lock_errors++; } while (0)
#define spin_lock_bh(l) spin_lock(l)
#define spin_unlock_bh(l) spin_unlock(l)
#define spin_lock_irqsave(l, f) do { (void)(f); spin_lock(l); } while (0)
#define spin_unlock_irqrestore(l, f) do { (void)(f); spin_unlock(l); } while (0)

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
#define rtw_warn_on_once(c) rtw_warn_on(c)
#define rtw_clear_bit(n, a) do { (void)(n); (void)(a); } while (0)
#define RTW_RECV_ACK_OR_TIMEOUT 0
#define RX_AMPDU_SIZE_INVALID 0xff
#define HAL_ODM_STA_INFO 0
#define RTW_RX_SKIP_DECRYPT 0

#include "rtw_pmf.h"
#include "rtw_rx_trust.h"
#include "rtw_rx_msdu.h"	/* the delivery gate, and what key a frame is expected under */
#include "rtw_sta_session.h"	/* the module's own session numbers: live, ended, same */
#include "rtw_sta_evict.h"	/* which entry of a full table gives way to a station that comes new */

/* the driver's clock (jiffies): a case sets it, so that each entry is handed out at a time the case knows */
typedef unsigned long systime;
extern unsigned long shim_now;
#define rtw_get_current_time() (shim_now)
/* in milliseconds: 4 of them a tick */
#define rtw_get_passing_time_ms(start) ((u32)((shim_now - (start)) * 4))
/* 250 ticks of it a second: a time in milliseconds is not a time on the clock */
#define rtw_ms_to_systime(ms) ((systime)(ms) / 4)
#define rtw_time_after(a, b) ((long)((b) - (a)) < 0)
/* the period of the expiry (include/rtw_mlme.h; the Makefile checks the value) */
#define RTW_DYNAMIC_CHECK_MS 2000

struct tx_servq {
	_queue sta_pending;
	_list tx_pending;
	int qcnt;
};
/* the answer a peer's ADDBA request waits for and its three functions, the command that sends it: the driver's own */
#include "extract_ba.h"

struct recv_reorder_ctrl {
	void *padapter;
	u8 tid;
	u8 enable;
	u16 indicate_seq;
	u8 started;
	u16 plain_seq;
	u16 trusted_seq;
	u16 bar_reach;
	u32 ba_gen;
	u16 wend_b;
	u8 wsize_b;
	u8 ampdu_size;
	struct rtw_addba_answer addba_rsp;
	u8 bReorderWaiting;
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
	u32 ieee8021x_blocked;
	/* the ciphers of an entry, and whether its association is bound to them (never so for an AP's station) */
	u32 dot118021XPrivacy;
	u8 sec_bound, sec_auth_algo, sec_grp_privacy;
	u8 bpairwise_key_installed;
	/* what the station's association request named: 0 none, 1 a pre-shared key, 2 802.1X */
	int dot8021xalg;
	/* when the entry was handed out */
	systime first_seen;
	/* when an association was last accepted in it */
	systime asoc_seen;
	u8 owed;
	u8 owed_to[ETH_ALEN];
	systime owed_until;
	unsigned int auth_seq;
	int expire_to;
	int authalg;
	u8 chg_txt[128];
	struct {
		u8 mac_addr[ETH_ALEN];
		u16 aid;
		struct { s8 rssi, rssi_cck, rssi_ofdm; } rssi_stat;
		struct { u8 curr_tx_rate_valid; } ra_info;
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
		struct tx_servq vo_q, vi_q, be_q, bk_q;
		_lock tx_key_lock;
		u8 tx_key_gen;
	} sta_xmitpriv;
	u8 pairwise_key_in_hw;
	_queue tx_queue;
	_queue sleep_q;
	int sleepq_len;
	struct recv_reorder_ctrl recvreorder_ctrl[16];
	u16 RxMgmtFrameSeqNum;
	u8 tx_q_enable;
	/* the widths of the driver's struct ht_priv: a class above 7 has no bit; one token per class (RTW_ADDBA_TIDS) */
	struct ht_priv { u8 ht_option, ampdu_enable; u8 agg_enable_bitmap, candidate_tid_bitmap; u8 tx_amsdu_enable; u8 addba_req_token[8]; } htpriv;
	u8 ht_40mhz_intolerant;
	/* what an associated station's 20/40 coexistence report asked of the BSS */
	u8 ht_20mhz_width_req, ht_intolerant_ch_report;
	/* the station's other marks in the BSS's counts, given back when it leaves */
	u8 no_short_preamble_set, nonerp_set, no_short_slot_time_set, no_ht_gf_set, no_ht_set, ht_20mhz_set;
	_timer dot11w_expire_timer;
	_timer addba_retry_timer;
	u32 addba_session;
	u8 sleepq_ac_len, qos_info, max_sp_len, uapsd_bk, uapsd_be, uapsd_vi, uapsd_vo, has_legacy_ac;
	u8 under_exist_checking;
	int st_ctl;
	struct rtw_sa_query sa_query;
	u32 sa_query_session;
	u16 capability;
	u16 listen_interval;
	u32 wpa_pairwise_cipher, wpa2_pairwise_cipher;
	u8 *pauth_frame;
	u32 auth_len;
	u64 auth_cookie;
	u8 *passoc_req;
	u32 assoc_req_len;
	_workitem tx_q_work;
	/* between the free's halves */
	_list retire_list;
	u8 xmit_retired, tx_queue_retired;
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
	struct sta_info *bcmc_entry;
	_list sta_retired, sta_ripe;
	_workitem sta_reap_work;
	u8 sta_reap_stopped;
	_list asoc_list;
	_lock asoc_list_lock;
	int asoc_list_cnt;
	_list auth_list;
	_lock auth_list_lock;
	int auth_list_cnt;
	int auth_to, assoc_to, expire_to;
	u8 sta_dz_bitmap[8], tim_bitmap[8];
	/* the association ids of the table: 1..max_aid (the table and the maps of the shim are longer, so that a case can hold an id past it) */
	u16 max_aid;
	struct sta_info *sta_aid[NUM_STA];
};
struct hw_xmit { int accnt; };
struct security_priv {
	u32 dot11AuthAlgrthm, dot11PrivacyAlgrthm, dot118021XGrpPrivacy;
	/* what the join side of rtw_cfg80211_external_auth_status() stores */
	u8 extauth_bssid[ETH_ALEN];
	u16 extauth_status;
	u8 extauth_asked;
};
typedef struct { u8 MacAddress[ETH_ALEN]; struct { u32 SsidLength; u8 Ssid[32]; } Ssid; } WLAN_BSSID_EX;
/* the fixed fields of an ADDBA request, as include/wifi.h has them */
struct ADDBA_request {
	unsigned char dialog_token;
	unsigned short BA_para_set;
	unsigned short BA_timeout_value;
	unsigned short BA_starting_seqctrl;
} __attribute__((packed));
struct mlme_ext_info { u32 state; WLAN_BSSID_EX network; u8 HT_enable; struct ADDBA_request ADDBA_req; };
struct mlme_ext_priv { struct mlme_ext_info mlmext_info; u8 cur_channel; u8 ap_stopping; u8 cur_wireless_mode; };
typedef struct { int counter; } ATOMIC_T;
#define ATOMIC_READ(v) ((v)->counter)
#define ATOMIC_SET(v, i) ((v)->counter = (i))
struct mlme_priv {
	u32 fw_state; u8 bssid[ETH_ALEN];
	/* the BSS's counts of the stations that left their mark (bss_cap_update_on_sta_join(), the coexistence report) */
	int num_sta_40mhz_intolerant, num_sta_20mhz_width_req, num_sta_intolerant_ch_report;
	int num_sta_no_short_preamble, num_sta_non_erp, num_sta_no_short_slot_time, num_sta_ht_no_gf, num_sta_no_ht, num_sta_ht_20mhz;
	/* an overlapping legacy BSS (rtw_ap_check_scan()) */
	ATOMIC_T olbc;
	struct { u32 NumTxOkInPeriod; } LinkDetectInfo;
};
struct xmit_priv { struct hw_xmit hwxmits[4]; _lock lock; };
struct recv_priv { _queue free_recv_queue; unsigned long class3_answer_time; };
struct wireless_dev { struct wiphy *wiphy; };
struct wiphy { int unused; };
struct net_device { void *padapter; };
struct dvobj_priv { struct _ADAPTER *padapters[1]; u8 iface_nums; u8 sta_tables; };
typedef struct _ADAPTER {
	struct dvobj_priv *dvobj;
	u8 iface_id;
	struct sta_priv stapriv;
	struct security_priv securitypriv;
	struct mlme_ext_priv mlmeextpriv;
	struct mlme_priv mlmepriv;
	struct xmit_priv xmitpriv;
	struct recv_priv recvpriv;
	u8 mac_addr[ETH_ALEN];
	struct { u32 report_mgmt; } wdev_data;
	struct registry_priv { u8 tx_ampdu_amsdu; } registrypriv;
	u8 fix_rx_ampdu_size;
	struct wireless_dev *rtw_wdev;
	struct net_device *pnetdev;
	_lock security_key_mutex;
} _adapter, *PADAPTER;
#define adapter_to_dvobj(a) ((a)->dvobj)
#define is_primary_adapter(a) ((a)->iface_id == 0)
#ifndef container_of
#define container_of(ptr, type, member) LIST_CONTAINOR(ptr, type, member)
#endif
/* the command thread's requests: recorded; a case runs the reap where the thread would (shim_reap()) */
enum rtw_cmd_req { RTW_CMD_REQ_MON_CRC_ERR, RTW_CMD_REQ_STA_REAP };
extern unsigned long shim_cmd_requests;
static inline void rtw_cmd_request(struct _ADAPTER *a, enum rtw_cmd_req req) { (void)a; shim_cmd_requests |= 1UL << req; }
void rtw_sta_reap_all(struct _ADAPTER *padapter, bool table_goes);
void rtw_sta_reap_ripe(struct _ADAPTER *padapter);
struct rx_pkt_attrib {
	u8 hdrlen, encrypt, key_index, iv_len, icv_len;
	u16 pkt_len;
	/* the addresses of a data frame, as validate_recv_data_frame() takes them out by the DS bits */
	u8 ra[ETH_ALEN], ta[ETH_ALEN], dst[ETH_ALEN], src[ETH_ALEN], bssid[ETH_ALEN];
};
struct recv_frame_hdr {
	_list list;
	u8 *rx_data;
	uint len;
	struct rx_pkt_attrib attrib;
	struct sta_info *psta;
	u32 sta_session;
};
union recv_frame {
	union {
		_list list;
		struct recv_frame_hdr hdr;
	} u;
};

#define MLME_IS_ASOC(a) (((a)->mlmepriv.fw_state & WIFI_ASOC_STATE) != 0)
#define MLME_IS_AP(a) (((a)->mlmepriv.fw_state & WIFI_AP_STATE) != 0)
/* rtw_ap_bss_keyed(), RTW_STA_AUTH_ALGO() and GET_ENCRY_ALGO() are the driver's own: the Makefile takes them out of include/rtw_security.h */
#define MLME_IS_MESH(a) 0
#define get_my_bssid(n) ((u8 *)(n)->MacAddress)
#define rtw_netdev_priv(d) ((d)->padapter)
#define adapter_to_wiphy(a) ((a)->rtw_wdev->wiphy)
#define adapter_wdev_data(a) (&(a)->wdev_data)
#define GET_CFG80211_REPORT_MGMT(w, t) (((w)->report_mgmt & (1u << ((t) >> 4))) > 0)
#define GetPrivacy(f) (((f)[1] & 0x40) != 0)
#define get_addr2_ptr(f) ((f) + 10)

static inline u32 wifi_mac_hash(const u8 *mac) { return mac[5] & (NUM_STA - 1); }
static inline u64 rtw_tx_key_pn_floor(u64 a, u64 b) { return a > b ? a : b; }
/* the end of a key hand-over counts the key's generation on: the frames of the test carry none */
static inline u8 rtw_tx_key_switch(u8 gen) { return gen + 1; }
static inline u64 rtw_tx_key_sta_end(struct sta_info *p) { return p->dot11txpn.val; }
static inline int rtw_sta_timer_due(struct sta_info *p, u32 s) { (void)p; (void)s; return 1; }

/* the rest of the driver: recorders (main.c) */
struct sta_info *rtw_alloc_stainfo(struct sta_priv *pstapriv, const u8 *hwaddr);
void _rtw_init_stainfo(struct sta_info *psta);
u32 rtw_free_stainfo(_adapter *padapter, struct sta_info *psta);
bool rtw_free_stainfo_session(_adapter *padapter, struct sta_info *psta, u32 session);
bool rtw_sta_owe(struct sta_priv *pstapriv, struct sta_info *psta, u32 session, const u8 *addr, u32 ms);
bool rtw_sta_owed_pending(struct sta_priv *pstapriv, const u8 *addr);
struct sta_info *rtw_get_stainfo_locked(struct sta_priv *pstapriv, const u8 *hwaddr);
struct sta_info *rtw_get_stainfo(struct sta_priv *pstapriv, const u8 *hwaddr);
struct sta_info *rtw_get_stainfo_session(struct sta_priv *pstapriv, const u8 *hwaddr, u32 *session);
unsigned int OnAuth(_adapter *padapter, union recv_frame *precv_frame);
unsigned int OnAction_sa_query(_adapter *padapter, union recv_frame *precv_frame);

void issue_auth(_adapter *padapter, struct sta_info *psta, unsigned short status);
void rtw_sa_query_start(_adapter *padapter, struct sta_info *psta);
void issue_action_SA_Query(_adapter *padapter, unsigned char *raddr, unsigned char action, unsigned short tid, u8 key_type);
bool rtw_radio_on_oper_ch(_adapter *adapter);
void rtw_cfg80211_rx_mframe(_adapter *adapter, union recv_frame *rframe, const char *msg);
int rtw_wep_decrypt(_adapter *padapter, u8 *precvframe);
u8 rtw_access_ctrl(_adapter *adapter, const u8 *mac_addr);
u16 rtw_ap_linking_test_force_auth_fail(void);
void get_random_bytes(void *buf, int n);
void rtw_rx_drop(void *recvpriv, int reason);
/*
 * rtw_rx_frame_trust() and rtw_rx_gate() (core/rtw_recv.c): what the link's key
 * says about a data frame, and the gate its MSDU passes. The drop reasons are
 * names only here: the recorder (main.c) tells them apart.
 */
enum { RTW_RX_DROP_EAPOL_DA = 1, RTW_RX_DROP_PORT, RTW_RX_DROP_PLAINTEXT, RTW_RX_DROP_ASSOC_END };
int rtw_rx_frame_stale(const union recv_frame *prframe);
u8 rtw_is_pre_link_sta(struct sta_priv *stapriv, u8 *addr);

#define rtw_mi_update_iface_status(m, s) do { (void)(m); (void)(s); } while (0)
void rtw_sta_session_restart(_adapter *padapter, struct sta_info *psta, bool asoc);
#define rtw_rx_defrag_flush(a, p) do { (void)(a); (void)(p); } while (0)
#define rtw_free_xmitframe_queue(x, q) do { (void)(x); (void)(q); } while (0)
#define _rtw_deinit_queue(q) do { (void)(q); } while (0)
#define rtw_os_wake_queue_at_free_stainfo(a, c) do { (void)(a); (void)(c); } while (0)
#define rtw_rx_park_drop_sta(a, p) do { (void)(a); (void)(p); } while (0)
#define rtw_free_recvframe(f, q) do { (void)(f); (void)(q); } while (0)
#define _cancel_timer_nowait(t) do { (void)(t); } while (0)
#define _cancel_timer_ex(t) do { (void)(t); } while (0)
/* the end of a TID's reordering is the driver's own (core/rtw_recv.c): no frame waits in the tests, the answer to an ADDBA request may */
void rtw_rx_reorder_end_drop(_adapter *adapter, struct recv_reorder_ctrl *preorder_ctrl);
#define smp_store_release(p, v) (*(p) = (v))
#define rtw_rx_drop_n(r, why, n) do { (void)(r); (void)(why); (void)(n); } while (0)
#define rtw_hal_set_odm_var(a, v, p, s) do { (void)(a); (void)(p); } while (0)
#define rtw_release_macid(a, p) do { (void)(a); (void)(p); } while (0)
#define rtw_macid_unlink(a, p) do { (void)(a); (void)(p); } while (0)
#define rtw_alloc_macid(a, p) do { (void)(a); (void)(p); } while (0)
/* rtw_tim_map_clear() (core/rtw_wlan_util.c): clears the bit, and says whether the transmit lock was held (main.c) */
void rtw_tim_map_clear(_adapter *padapter, u8 *map, u8 id);
#define rtw_st_ctl_deinit(c) do { (void)(c); } while (0)
#define rtw_st_ctl_clear_tracker_q(c) do { (void)(c); } while (0)
#define rtw_st_ctl_init(c) do { (void)(c); } while (0)
#define rtw_sta_stats_reset(a, p) do { (void)(a); (void)(p); } while (0)
#define rtw_stainfo_zero(p) memset((p), 0, sizeof(*(p)))
/* the restart's zero is the station table's own test's; here its drain */
#define rtw_stainfo_zero_in_place(p) ((void)(p))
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
struct sta_info *rtw_ap_assoc_req_sta_load(_adapter *adapter, const struct sta_info *sta);
void rtw_ap_assoc_req_sta_commit(struct sta_info *sta, const struct sta_info *req);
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

/*
 * rtw_cfg80211_external_auth_status() and rtw_set_external_auth_status():
 * the status of an external authentication, from nl80211 or from the
 * private command. The parameter struct and its constants, as the driver
 * has them (checked by the Makefile); the byte order macros as
 * osdep_service.h defines them; and the calls the two make, as recorders.
 */
#define WIFI_STATION_STATE 0x00000008
#define WLAN_STATUS_SUCCESS 0
#define WLAN_STATUS_UNSPECIFIED_FAILURE 1
#define PMKID_LEN 16
#define WLAN_SSID_MAXLEN 32
#define PS_DENY_MGNT_TX 6
#define RTW_CMDF_DIRECTLY 1
#define RTW_GET_BE16(a) ((u16) (((a)[0] << 8) | (a)[1]))
#define RTW_GET_BE32(a) ((((u32) (a)[0]) << 24) | (((u32) (a)[1]) << 16) | \
			 (((u32) (a)[2]) << 8) | ((u32) (a)[3]))
#define RTW_GET_BE64(a) ((((u64) (a)[0]) << 56) | (((u64) (a)[1]) << 48) | \
			 (((u64) (a)[2]) << 40) | (((u64) (a)[3]) << 32) | \
			 (((u64) (a)[4]) << 24) | (((u64) (a)[5]) << 16) | \
			 (((u64) (a)[6]) << 8) | ((u64) (a)[7]))
#define FUNC_NDEV_FMT "%s"
#define FUNC_NDEV_ARG(n) ""

struct cfg80211_ssid {
	u8 ssid_len;
	u8 ssid[WLAN_SSID_MAXLEN];
};

enum external_auth_action {
	EXTERNAL_AUTH_START,
	EXTERNAL_AUTH_ABORT,
};

struct rtw_external_auth_params {
	enum external_auth_action action;
	u8 bssid[ETH_ALEN]__attribute__((aligned(2)));
	struct cfg80211_ssid ssid;
	unsigned int key_mgmt_suite;
	u16 status;
	u8 pmkid[PMKID_LEN];
	bool has_pmkid;
};

void rtw_cfg80211_external_auth_status(struct wiphy *wiphy, struct net_device *dev,
	struct rtw_external_auth_params *params);
void rtw_set_external_auth_status(_adapter *padapter, const void *data, int len);
void rtw_ps_deny(_adapter *padapter, int reason);
void rtw_ps_deny_cancel(_adapter *padapter, int reason);
/* what rtw_pwr_wakeup() answers: _SUCCESS unless a case says otherwise */
extern u8 shim_pwr_wakeup_ret;
#define rtw_pwr_wakeup(a) (shim_pwr_wakeup_ret)
void rtw_mi_set_scan_deny(_adapter *adapter, u32 ms);
void rtw_mi_scan_abort(_adapter *adapter, bool bwait);
u8 rtw_mgnt_tx_cmd(_adapter *adapter, u8 tx_ch, u8 no_cck, const u8 *buf, size_t len, int wait_ack, u8 flags, u8 *outcome);
void _rtw_set_pmksa(struct net_device *ndev, u8 *bssid, u8 *pmkid);
void rtw_cfg80211_sae_assoc_when_done(_adapter *padapter);
void rtw_cfg80211_sae_fail_when_done(_adapter *padapter, u16 status);

/*
 * sta2ap_data_frame() and sta2sta_data_frame(): the two ways a data frame
 * finds its sender's entry on an AP. The states and values they read, as the
 * driver has them (checked by the Makefile); the adapter's own address and
 * the address of its BSS; and what they call with the entry they found, as
 * recorders (main.c).
 */
#define WIFI_ADHOC_STATE 0x00000020
#define WIFI_ADHOC_MASTER_STATE 0x00000040
#define WIFI_MP_STATE 0x00010000
#define RTW_RX_HANDLED 2
#define WLAN_REASON_CLASS3_FRAME_FROM_NONASSOC_STA 7
#define WIFI_QOS_DATA_TYPE 0x88
#define BIT(n) (1u << (n))
#define GetAddr3Ptr(f) ((u8 *)(f) + 16)
#define get_bssid(m) ((m)->bssid)
#define adapter_mac_addr(a) ((a)->mac_addr)
#define adapter_to_rfctl(a) (a)
#define IS_RADAR_DETECTED(r) ((void)(r), 0)
static inline sint check_fwstate(struct mlme_priv *pmlmepriv, sint state)
{
	return (pmlmepriv->fw_state & state) ? _TRUE : _FALSE;
}
void process_pwrbit_data(_adapter *padapter, union recv_frame *precv_frame, struct sta_info *psta);
void process_wmmps_data(_adapter *padapter, union recv_frame *precv_frame, struct sta_info *psta);
void count_rx_stats(_adapter *padapter, union recv_frame *prframe, struct sta_info *sta);
sint sta2sta_data_frame(_adapter *adapter, union recv_frame *precv_frame, struct sta_info **psta);
sint sta2ap_data_frame(_adapter *adapter, union recv_frame *precv_frame, struct sta_info **psta);
/*
 * The answer to a class 3 frame, without the test of where the radio is and
 * without the limit per interface: tools/rx-answer-test holds those. Here
 * every such frame is answered, so that the tests see which frames ask for it.
 */
static inline void recv_answer_class3(_adapter *adapter, u8 *da)
{
	issue_deauth(adapter, da, WLAN_REASON_CLASS3_FRAME_FROM_NONASSOC_STA);
}
/*
 * The limited answer itself (core/rtw_recv.c), with its limit per interface
 * and its test of the radio: the refusal of an association request of a
 * station that has not authenticated goes through it.
 */
void rtw_rx_answer_deauth(_adapter *adapter, u8 *da, u16 reason);
bool rtw_rx_may_answer(_adapter *adapter);
#define cmpxchg(ptr, old, new) ({ __typeof__(*(ptr)) o_ = *(ptr); if (o_ == (old)) *(ptr) = (new); o_; })

/*
 * OnAction_back() and rtw_process_public_act_bsscoex(): two action handlers
 * that go on with the entry of a frame's sender. The values
 * they read, as the driver has them (checked by the Makefile), and what they
 * call with the entry, as recorders (main.c).
 */
#define RTW_WLAN_CATEGORY_BACK 3
#define RTW_WLAN_ACTION_ADDBA_REQ 0
#define RTW_WLAN_ACTION_ADDBA_RESP 1
#define RTW_WLAN_ACTION_DELBA 2
#define WIFI_STA_ALIVE_CHK_STATE 0x00000400
#define EID_BSSCoexistence 72
#define EID_BSSIntolerantChlReport 73
#define RTW_WLAN_20_40_BSS_COEX_40MHZ_INTOL BIT(1)
#define RTW_WLAN_20_40_BSS_COEX_20MHZ_WIDTH_REQ BIT(2)
#define _HT_ADD_INFO_IE_ 61
#define STA_INFO_UPDATE_BW BIT(0)
/* what a station's leave gives back (bss_cap_update_on_sta_leave()), and the elements it refreshes */
#define _TIM_IE_ 5
#define _ERPINFO_IE_ 42
#define _HT_CAPABILITY_IE_ 45
#define WIRELESS_11B BIT(0)
bool rtw_tim_map_is_set(_adapter *padapter, const u8 *map, u8 id);
int rtw_ht_operation_update(_adapter *padapter);
u8 bss_cap_update_on_sta_leave(_adapter *padapter, struct sta_info *psta);
void process_addba_req(_adapter *padapter, u8 *paddba_req, u8 *addr);
/*
 * process_addba_req() and add_ba_rsp_hdl(): a peer's ADDBA request, from the
 * frame to its answer. The command queue between them, what the driver would
 * accept, the window and the answer's frame are recorders (main.c).
 */
#define H2C_SUCCESS 0x00
#define rtw_min(a, b) ((a > b) ? b : a)
u8 add_ba_rsp_hdl(_adapter *padapter, unsigned char *pbuf);
/* our own ADDBA request (add_ba_hdl()): its frame and its retry timer are recorders (main.c); ADDBA_TO as the driver has it */
#define ADDBA_TO (2000)
u8 add_ba_hdl(_adapter *padapter, unsigned char *pbuf);
void issue_addba_req(_adapter *adapter, unsigned char *ra, u8 tid);
bool rtw_sta_set_timer(_adapter *padapter, struct sta_info *psta, const u8 *addr, _timer *timer, u32 *session, u32 ms);
u8 rtw_addbarsp_cmd(_adapter *padapter, u8 *addr, u16 tid);
bool rtw_rx_ampdu_is_accept(_adapter *adapter);
u8 rtw_rx_ampdu_size(_adapter *adapter);
u8 rx_ampdu_size_sta_limit(_adapter *adapter, struct sta_info *sta);
void rtw_rx_reorder_begin(struct recv_reorder_ctrl *preorder_ctrl, u16 ssn);
int rtw_rx_reorder_stop_ba(_adapter *adapter, struct sta_info *sta, u8 tid, u32 session, u32 gen, int forget_size);
void issue_addba_rsp(_adapter *adapter, unsigned char *ra, u8 tid, struct rtw_addba_answer *ans);
u8 issue_addba_rsp_wait_ack(_adapter *adapter, unsigned char *ra, u8 tid, struct rtw_addba_answer *ans, int try_cnt, int wait_ms);
/* what the data path's request for aggregation reads of a frame going out (rtw_issue_addbareq_cmd()) */
struct pkt_attrib { u8 priority; u8 ra[ETH_ALEN]; struct sta_info *psta; };
struct xmit_frame { struct pkt_attrib attrib; };
u8 rtw_addbareq_cmd(_adapter *padapter, u8 tid, u8 *addr);
void rtw_rx_reorder_stop(_adapter *adapter, struct recv_reorder_ctrl *preorder_ctrl);
void update_beacon(_adapter *padapter, u8 ie_id, u8 *oui, u8 tx, u8 flags);
void associated_stainfo_update(_adapter *padapter, struct sta_info *psta, u32 sta_info_type);

/*
 * The end of an association that makes room in a full table: the driver's
 * own teardown (ap_free_sta_locked() and what follows it, core/rtw_ap.c), as
 * recorders (main.c). The reason's value as the driver has it (checked by
 * the Makefile); STA_INFO_UPDATE_ALL is a name only here.
 */
#define WLAN_REASON_DEAUTH_LEAVING 3
#define STA_INFO_UPDATE_ALL 0x3f
struct ap_sta_rx_end {
	struct sta_info *sta;
	u32 session;
	u16 tids;
};
u8 ap_free_sta_locked(_adapter *padapter, struct sta_info *psta, bool active, u16 reason, bool enqueue, struct ap_sta_rx_end *rx_end);
void ap_free_sta_rx_end(_adapter *padapter, struct ap_sta_rx_end *rx_end);
void associated_clients_update(_adapter *padapter, u8 updated, u32 sta_info_type);
struct sta_info *rtw_ap_sta_alloc(_adapter *padapter, const u8 *addr, bool *coming);
unsigned int OnAction_back(_adapter *padapter, union recv_frame *precv_frame);
void rtw_process_public_act_bsscoex(_adapter *padapter, u8 *pframe, uint frame_len);

/*
 * The daemon's removal of a station (cfg80211_rtw_del_station(),
 * os_dep/linux/ioctl_cfg80211.c), cut out whole. The kernel it is built for
 * here is one the module ships for, so the request comes as a parameter
 * block. A request without an address ends every station, which the handler
 * hands to the flush of the key table and of the station table: two
 * recorders (main.c). The values as the driver has them (checked by the
 * Makefile); an AP that is no mesh point has no peer link to drop.
 */
#include <errno.h>
#define KERNEL_VERSION(a, b, c) (((a) << 16) + ((b) << 8) + (c))
#define LINUX_VERSION_CODE KERNEL_VERSION(6, 1, 0)
struct station_del_parameters {
	const u8 *mac;
	u8 subtype;
	u16 reason_code;
};
#define WIFI_MESH_STATE 0x00000200
#define WLAN_REASON_PREV_AUTH_NOT_VALID 2
#define RTW_CMDF_WAIT_ACK 2
#define STA_SET_MESH_PLINK(sta, link) do { } while (0)
u8 rtw_flush_all_cam_cmd(_adapter *adapter, u8 flags);
int rtw_sta_flush(_adapter *padapter, bool enqueue);

#endif /* __AP_AUTH_SHIM_H__ */
