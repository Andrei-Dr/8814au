/* SPDX-License-Identifier: GPL-2.0 */
/*
 * The rest of the driver, for the station table functions cut out of the
 * source (extract.h): types, lists, locks, and recording models of what the
 * free reaches (the HAL id table, the TIM and sleep bitmaps, the queued
 * frames, the session trackers, timers and work), so that a case can say
 * what is left behind. Plus three things the module itself does not have:
 *
 *   - the pool's memory is poisoned for the address sanitizer while a slot
 *     is in the pool, so that a late holder's read or write of a station's
 *     member is a sanitizer report (shim_pool_poison());
 *   - a model of the read sections and of the grace period (shim_section_*,
 *     synchronize_rcu());
 *   - an allocation count, so that the leak verdict does not rest on the
 *     leak checker alone (it is gcc's on Linux only).
 */
#ifndef STA_LIFE_SHIM_H
#define STA_LIFE_SHIM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sanitizer/asan_interface.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int8_t s8;
typedef int32_t s32;
typedef int sint;
typedef unsigned int uint;
typedef int _irqL;
typedef int _lock;
typedef unsigned long SIZE_PTR;
typedef u32 systime;
#define rtw_time_after(a, b) ((s32)((b) - (a)) < 0)

#define _TRUE 1
#define _FALSE 0
#define _SUCCESS 1
#define _FAIL 0
#define ETH_ALEN 6
#define NUM_STA 32
#define TID_NUM 16
#define GFP_ATOMIC 0
typedef int gfp_t;

/* the default build (include/autoconf.h, include/drv_conf.h, the Makefile), as far as the functions cut out read it */
#define CONFIG_AP_MODE 1
#define CONFIG_NATIVEAP_MLME
#define CONFIG_IOCTL_CFG80211 1
#define CONFIG_IEEE80211W
#define CONFIG_TX_MCAST2UNI
#define CONFIG_RTW_PRE_LINK_STA 0
#define CONFIG_RTW_MACADDR_ACL 0
#define MEM_ALIGNMENT_OFFSET (sizeof(SIZE_PTR))

/* the values of the driver's headers; the GNUmakefile checks each against them */
#define WIFI_ASOC_STATE 0x00000001
#define WIFI_SLEEP_STATE 0x00000004
#define WIFI_AP_STATE 0x00000010
#define _FW_LINKED WIFI_ASOC_STATE
#define _HW_STATE_AP_ 0x03
#define WIFI_FW_PRE_LINK 0x00000800
#define HAL_ODM_STA_INFO 1
#define RX_AMPDU_SIZE_INVALID 0xFF

#define WRITE_ONCE(x, v) (*(volatile __typeof__(x) *)&(x) = (v))
#define READ_ONCE(x) (*(volatile __typeof__(x) *)&(x))
#define LIST_CONTAINOR(ptr, type, member) ((type *)((char *)(ptr) - offsetof(type, member)))
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define container_of(ptr, type, member) LIST_CONTAINOR(ptr, type, member)
#define IS_MCAST(a) ((a)[0] & 0x01)
static inline int MacAddr_isBcst(const u8 *a) { static const u8 b[ETH_ALEN] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff}; return !memcmp(a, b, ETH_ALEN); }
#define _rtw_memcpy(d, s, n) memcpy((d), (s), (n))
#define _rtw_memset(d, c, n) memset((d), (c), (n))
#define _rtw_memcmp(a, b, n) (memcmp((a), (b), (n)) == 0)
#define RTW_INFO(...) do { } while (0)
#define RTW_WARN(...) do { } while (0)
#define RTW_DBG(...) do { } while (0)
#define FUNC_ADPT_FMT "%s"
#define FUNC_ADPT_ARG(a) __func__
#define MAC_FMT "%02x"
#define MAC_ARG(a) (a)[0]
extern int shim_warnings;
#define rtw_warn_on(c) do { if (c) shim_warnings++; } while (0)

/* lists and queues; a queue's lock comes first, so that the sanitizer can keep it apart from its list */
typedef struct list_head { struct list_head *next, *prev; } _list;
typedef struct { _lock lock; _list queue; } _queue;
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
/* list's entries after head's (rtw_list_splice_init(): list empty again), or before them (rtw_list_splice_tail()) */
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
#define _rtw_deinit_queue(q) do { (void)(q); } while (0)

/*
 * Locks: one thread; a lock taken twice or let go untaken is a failure.
 * enter_hook runs once, at the entry to the lock enter_hook_at, before it is
 * taken: that is how a case puts a free between a holder's lookup and its use.
 */
extern int shim_lock_errors;
extern void (*enter_hook)(void);
extern _lock *enter_hook_at;
extern int enter_hook_skip;
#define _enter_critical_bh(l, i) do { \
	if (enter_hook_at && (void *)(l) == (void *)enter_hook_at && enter_hook_skip-- <= 0) { \
		void (*hook_)(void) = enter_hook; \
		enter_hook_at = NULL; \
		enter_hook = NULL; \
		if (hook_) \
			hook_(); \
	} \
	if ((*(l))++) \
		shim_lock_errors++; \
	(void)(i); \
} while (0)
#define _exit_critical_bh(l, i) do { if (!(*(l))--) shim_lock_errors++; (void)(i); } while (0)
#define _rtw_spinlock_free(l) do { (void)(l); } while (0)

/* timers and work: what was armed or queued, and what canceled or ran them */
typedef struct { void (*func)(void *); void *ctx; int armed; } _timer;
typedef struct shim_work { void (*func)(struct shim_work *); void *ctx; int pending; } _workitem;
#define _cancel_timer_nowait(t) ((t)->armed = 0)
#define _cancel_timer_ex(t) ((t)->armed = 0)
#define _shutdown_timer(t) ((t)->armed = 0)
#define _cancel_workitem_sync(w) ((w)->pending = 0)
#define _set_workitem(w) ((w)->pending = 1)
/* the work queue gets to a queued work: it runs once */
static inline void shim_work_run(_workitem *w) { if (w->pending) { w->pending = 0; w->func(w); } }

/* memory: counted, so that a case can say what one free left behind */
extern long shim_live_allocs;
static inline void *rtw_zmalloc(u32 n) { void *p = calloc(1, n ? n : 1); if (p) shim_live_allocs++; return p; }
static inline void rtw_mfree(void *p, u32 n) { (void)n; if (p) { shim_live_allocs--; free(p); } }
static inline void *rtw_zvmalloc(u32 n) { return rtw_zmalloc(n); }
static inline void rtw_vmfree(void *p, u32 n) { rtw_mfree(p, n); }

/* a frame on a station's queue: allocated, so that one lost at a reuse is a leak */
struct pkt_attrib { struct sta_info *psta; };
struct xmit_frame { _list list; struct pkt_attrib attrib; };
/* the HAL takes a frame: it is sent, and given back */
extern int shim_hal_xmits;
static inline int rtw_hal_xmit(void *a, struct xmit_frame *f)
{
	shim_hal_xmits++;
	rtw_mfree(f, sizeof(*f));
	return _TRUE;
}

struct tx_servq { _lock lock_pad; _queue sta_pending; _list tx_pending; int qcnt; };
struct recv_reorder_ctrl {
	void *padapter;			/* kept */
	_timer reordering_ctrl_timer;	/* kept */
	_queue pending_recvframe_queue;	/* its lock kept */
	u8 tid, enable, started, ampdu_size;
	u16 indicate_seq, plain_seq, trusted_seq, bar_reach, wend_b;
	u8 wsize_b;
};
struct rtw_rx_dup { u16 seq; u8 valid; };
static inline void rtw_rx_dup_init(struct rtw_rx_dup *d) { d->seq = 0xffff; d->valid = 0; }
/* a session tracker: allocated, so that one linked after the free is a leak at the reuse */
struct st_ctl_s { _queue tracker_q; int tracker_cnt; };

struct sta_info {
	/*
	 * Not poisoned in the pool: the node the pool links through, the
	 * members rtw_stainfo_zero() keeps for the slot (its timers, work,
	 * locks, session and adapter), and the two the free's claim reads of
	 * an entry before it can tell the entry is no longer its caller's
	 * (the address, for rtw_is_pre_link_sta(), and the hash node).
	 */
	struct _ADAPTER *padapter;
	u32 session;
	_lock lock;
	_list list;
	_list hash_list;
	_timer addba_retry_timer;
	_timer dot11w_expire_timer;
	_workitem tx_q_work;
	struct {
		u8 mac_addr[ETH_ALEN];
		u16 aid;
		u8 mac_id;
		u8 sm_ps;
		struct { s8 rssi, rssi_cck, rssi_ofdm; } rssi_stat;
	} __attribute__((aligned(8))) cmn;
	/* the rest is the station's: poisoned while the slot is in the pool */
	_list asoc_list;
	_list auth_list;
	u32 state;
	u32 flags;
	int wpa_pairwise_cipher, wpa2_pairwise_cipher;
	u16 listen_interval;
	struct { u64 rx_data_pkts, rx_ctrl_pkts, last_rx_data_pkts, last_rx_ctrl_pkts; } sta_stats;
	u8 keep_alive_trycnt;
	struct { u8 ht_option, ampdu_enable, agg_enable_bitmap, candidate_tid_bitmap; u8 addba_req_token[8]; } htpriv;
	int addba_session;
	int expire_to;
	unsigned int auth_seq;
	int authalg;
	u32 ieee8021x_blocked;
	u8 chg_txt[128];
	struct { u64 val; } dot11txpn;
	struct {
		_lock lock;
		struct { struct rtw_rx_dup tid_rxseq[16]; } rxcache;
		struct rtw_rx_dup bmc_tid_rxseq[16];
		struct rtw_rx_dup nonqos_rxseq, nonqos_bmc_rxseq;
		_queue defrag_q;
	} sta_recvpriv;
	struct sta_xmit_priv {
		_lock lock;
		_lock tx_key_lock;
		u8 tx_key_gen;
		struct tx_servq vo_q, vi_q, be_q, bk_q;
		_list legacy_dz, apsd;
	} sta_xmitpriv;
	_queue tx_queue;
	_queue sleep_q;
	int sleepq_len;
	struct recv_reorder_ctrl recvreorder_ctrl[TID_NUM];
	u16 RxMgmtFrameSeqNum;
	u8 tx_q_enable;
	u8 bpairwise_key_installed;
	u8 sleepq_ac_len, qos_info, max_sp_len, uapsd_bk, uapsd_be, uapsd_vi, uapsd_vo, has_legacy_ac;
	u8 under_exist_checking;
	struct st_ctl_s st_ctl;
	u8 *pauth_frame;
	u32 auth_len;
	u64 auth_cookie;
	u8 *passoc_req;
	u32 assoc_req_len;
	u32 first_seen, asoc_seen;
	u8 owed;
	u8 owed_to[ETH_ALEN];
	systime owed_until;
	/* between the free's halves: the node on the table's lists, and the marks the first half sets */
	_list retire_list;
	u8 xmit_retired;
	u8 tx_queue_retired;
};

struct _ADAPTER;
struct sta_priv {
	struct _ADAPTER *padapter;
	u8 *pallocated_stainfo_buf;
	u8 *pstainfo_buf;
	_list sta_hash[NUM_STA];
	_lock sta_hash_lock;
	u32 sta_hash_gen;
	_queue free_sta_queue;
	int asoc_sta_count;
	u64 tx_pn_floor;
	u32 session_last;
	struct sta_info *bcmc_entry;
	/* the retired entries, before and after their grace period, and the table's work that moves them */
	_list sta_retired;
	_list sta_ripe;
	_workitem sta_reap_work;
	u8 sta_reap_stopped;
	_list asoc_list;
	_lock asoc_list_lock;
	int asoc_list_cnt;
	_list auth_list;
	_lock auth_list_lock;
	int auth_list_cnt;
	int auth_to, assoc_to, expire_to;
	u16 max_num_sta, started_aid;
	u8 rr_aid;
	u16 max_aid;
	u8 aid_bmp_len;
	struct sta_info **sta_aid;
	u8 *sta_dz_bitmap;
	u8 *tim_bitmap;
};
struct hw_xmit { int accnt; };
struct xmit_priv { struct hw_xmit hwxmits[4]; _lock lock; uint free_xmitframe_cnt; };
struct recv_priv { _queue free_recv_queue; };
typedef struct { u32 SsidLength; u8 Ssid[32]; } NDIS_802_11_SSID;
typedef struct { u8 MacAddress[ETH_ALEN]; NDIS_802_11_SSID Ssid; } WLAN_BSSID_EX;
typedef unsigned char NDIS_802_11_MAC_ADDRESS[ETH_ALEN];
struct mlme_ext_info { u32 state; WLAN_BSSID_EX network; };
struct mlme_ext_priv { struct mlme_ext_info mlmext_info; u8 active_keep_alive_check; };
struct registry_priv { u8 wifi_spec; };
struct security_priv { u32 dot11AuthAlgrthm, dot11PrivacyAlgrthm; };
struct mlme_priv { u32 fw_state; };
struct wireless_dev { int unused; };
/* the HAL id table (macid_ctl): which ids are taken, and the entry each names */
#define SHIM_MACID_NUM 64
struct shim_macid_ctl { u8 used[SHIM_MACID_NUM]; struct sta_info *sta[SHIM_MACID_NUM]; };
/* the device: its interfaces, and which of them have a live station table (one interface here) */
struct dvobj_priv { struct _ADAPTER *padapters[1]; u8 iface_nums; u8 sta_tables; };
typedef struct _ADAPTER {
	struct dvobj_priv *dvobj;
	u8 iface_id;
	struct sta_priv stapriv;
	struct mlme_ext_priv mlmeextpriv;
	struct security_priv securitypriv;
	struct mlme_priv mlmepriv;
	struct xmit_priv xmitpriv;
	struct registry_priv registrypriv;
	struct recv_priv recvpriv;
	struct wireless_dev *rtw_wdev;
	struct shim_macid_ctl macid_ctl;
	/* phydm's station table: one row per HAL id, naming the entry's cmn */
	void *phydm_sta_info[SHIM_MACID_NUM];
	/* the command thread, as far as its stop and its requests read it */
	void *cmdThread;
	struct cmd_priv { int cmd_queue_sema; unsigned long requests; } cmdpriv;
} _adapter, *PADAPTER;

/*
 * The command thread's requests (rtw_cmd_request(), rtw_cmd_run_requests()):
 * one interface, so the primary is the adapter itself. A case runs the
 * requests where the thread would, before its next command.
 */
enum rtw_cmd_req { RTW_CMD_REQ_MON_CRC_ERR, RTW_CMD_REQ_STA_REAP };
#define GET_PRIMARY_ADAPTER(a) (a)
#define adapter_to_dvobj(a) ((a)->dvobj)
#define is_primary_adapter(a) ((a)->iface_id == 0)
#ifndef BIT
#define BIT(x) (1UL << (x))
#endif
static inline void rtw_set_bit(int nr, unsigned long *addr) { *addr |= 1UL << nr; }
static inline int rtw_test_and_clear_bit(int nr, unsigned long *addr)
{
	int was = (*addr >> nr) & 1;

	*addr &= ~(1UL << nr);
	return was;
}
#define rtw_hal_mon_crc_err_update(a) do { (void)(a); } while (0)

/*
 * Commands: what the makers queue, kept in order; a case runs them as the
 * command thread does (main.c, cmd_thread_run()), through the handler the
 * driver's dispatcher (rtw_drvextra_cmd_hdl()) calls for each id.
 */
struct cmd_obj { u32 cmdcode; u8 *parmbuf; u32 cmdsz; };
struct drvextra_cmd_parm { int ec_id; int type; int size; unsigned char *pbuf; };
struct ssmps_cmd_parm { struct sta_info *sta; u32 session; u8 smps; };
struct sta_media_status_rpt_cmd_parm { struct sta_info *sta; u32 session; bool connected; };
struct rtw_sta_cmd_ref { struct sta_info *sta; u32 session; };
enum { SSMPS_WK_CID = 1, DM_RA_MSK_WK_CID, STA_MSTATUS_RPT_WK_CID };
#define GEN_CMD_CODE(cmd) 0
#define init_h2fwcmd_w_parm_no_rsp(pcmd, pparm, code) do { \
	(pcmd)->cmdcode = (code); (pcmd)->parmbuf = (u8 *)(pparm); (pcmd)->cmdsz = sizeof(*(pparm)); \
} while (0)
#define SHIM_CMDS 8
extern struct cmd_obj *shim_cmdq[SHIM_CMDS];
extern int shim_cmdq_n;
static inline u8 rtw_enqueue_cmd(struct cmd_priv *p, struct cmd_obj *c) { (void)p; if (shim_cmdq_n >= SHIM_CMDS) return _FAIL; shim_cmdq[shim_cmdq_n++] = c; return _SUCCESS; }
/*
 * What the handlers reach on the HAL's side, each touching the entry as the
 * driver's function does first: rtw_ssmps_enter()/_leave() write the
 * station's SM power save, set_sta_rate() and rtw_sta_media_status_rpt()
 * read its HAL id before anything else.
 */
extern int shim_hal_calls;
static inline void rtw_ssmps_enter(_adapter *a, struct sta_info *sta) { (void)a; sta->cmn.sm_ps = 1; shim_hal_calls++; }
static inline void rtw_ssmps_leave(_adapter *a, struct sta_info *sta) { (void)a; sta->cmn.sm_ps = 3; shim_hal_calls++; }
static inline void set_sta_rate(_adapter *a, struct sta_info *sta) { (void)a; shim_hal_calls += sta->cmn.mac_id != 0xff; }
static inline void rtw_sta_media_status_rpt(_adapter *a, struct sta_info *sta, bool connected) { (void)a; (void)connected; shim_hal_calls += sta->cmn.mac_id != 0xff; }

struct rx_pkt_attrib { u8 hdrlen, encrypt, key_index, iv_len, icv_len; };
union recv_frame { struct { struct { _list list; u8 *rx_data; uint len; struct rx_pkt_attrib attrib; } hdr; } u; };

/*
 * What OnAuth() reads besides the table: an AP up and not stopping, open
 * system authentication, no protection of management frames on the entry.
 * The values are the driver's (the GNUmakefile checks them).
 */
#define WIFI_FW_AP_STATE _HW_STATE_AP_
#define WIFI_FW_AUTH_NULL 0x00000100
#define WIFI_FW_AUTH_STATE 0x00000200
#define WIFI_FW_AUTH_SUCCESS 0x00000400
#define WLAN_STA_MFP (1 << 10)
#define WLAN_AUTH_SAE 3
#define WLAN_HDR_A3_LEN 24
#define _WEP40_ 0x1
#define _WEP104_ 0x5
#define _STATS_SUCCESSFUL_ 0
#define _STATS_NO_SUPP_ALG_ 13
#define _STATS_OUT_OF_AUTH_SEQ_ 14
#define _STATS_CHALLENGE_FAIL_ 15
#define _STATS_UNABLE_HANDLE_STA_ 17
#define dot11AuthAlgrthm_8021X 2
#define IEEE80211_STYPE_AUTH 0x00B0
#define RTW_RX_SKIP_DECRYPT 0
#define le16_to_cpu(x) (x)
#define get_addr2_ptr(p) ((unsigned char *)((SIZE_PTR)(p) + 10))
#define GetPrivacy(p) (((p)[1] & 0x40) != 0)
#define MLME_IS_ASOC(a) (((a)->mlmepriv.fw_state & WIFI_ASOC_STATE) != 0)
#define rtw_ap_stopping(a) 0
#define rtw_ap_bss_keyed(a) 0
#define rtw_ap_linking_test_force_auth_fail() 0
#define GET_CFG80211_REPORT_MGMT(w, t) _FALSE
#define adapter_wdev_data(a) (a)
#define rtw_wep_decrypt(a, f) _FAIL
#define rtw_rx_drop(r, why) do { (void)(r); } while (0)
#define rtw_sa_query_start(a, p) do { (void)(a); (void)(p); } while (0)
#define rtw_cfg80211_rx_mframe(a, f, x) do { (void)(a); (void)(f); } while (0)
#define get_random_bytes(b, n) memset((b), 0x5a, (n))
static inline int rtw_auth_challenge_answered(int d, const u8 *b, u32 l, const u8 *t, u32 tl) { (void)d; (void)b; (void)l; (void)t; (void)tl; return 0; }
/*
 * What OnAssocReq() reads besides the table. The parsers of the request's
 * elements stand in as "accepted, nothing parsed": they write only the
 * scratch entry the request is parsed into, which is the interface's and
 * never a slot of the table (rtw_ap_assoc_req_sta_load()). A build without
 * P2P (the AP of the case is no group owner).
 */
#define WIFI_FW_ASSOC_SUCCESS 0x00004000
#define WLAN_STA_HT (1 << 11)
#define WLAN_STA_VHT (1 << 14)
#define WPA_CIPHER_TKIP (1 << 3)
#define WIFI_MGT_TYPE 0
#define WIFI_ASSOCREQ (0 | WIFI_MGT_TYPE)
#define WIFI_ASSOCRSP ((1 << 4) | WIFI_MGT_TYPE)
#define WIFI_REASSOCRSP ((1 << 5) | (1 << 4) | WIFI_MGT_TYPE)
#define _ASOCREQ_IE_OFFSET_ 4
#define _REASOCREQ_IE_OFFSET_ 10
#define IEEE80211_3ADDR_LEN 24
#define _RSON_CLS2_ 6
#define _STATS_FAILURE_ 1
#define _STATS_REFUSED_TEMPORARILY_ 30
#define WLAN_STATUS_AP_UNABLE_TO_HANDLE_NEW_STA 17
#define get_frame_sub_type(p) ((p)[0] & 0xfc)
#define RTW_GET_LE16(p) ((u16)((p)[0] | ((p)[1] << 8)))
#define rtw_ap_linking_test_force_asoc_fail() 0
typedef enum { ParseOK = 0, ParseUnknown = 1, ParseFailed = -1 } ParseRes;
struct rtw_ieee802_11_elems { u8 *ssid; u8 ssid_len; };
/* the element walk, for the one element OnAssocReq() checks itself: the SSID */
static inline ParseRes rtw_ieee802_11_parse_elems(u8 *s, uint l, struct rtw_ieee802_11_elems *e, int show)
{
	uint i = 0;

	(void)show;
	memset(e, 0, sizeof(*e));
	while (i + 2 <= l && i + 2 + s[i + 1] <= l) {
		if (s[i] == 0) {
			e->ssid = s + i + 2;
			e->ssid_len = s[i + 1];
		}
		i += 2 + s[i + 1];
	}
	return i == l ? ParseOK : ParseFailed;
}
extern struct sta_info shim_assoc_req_sta;
static inline struct sta_info *rtw_ap_assoc_req_sta_load(_adapter *a, const struct sta_info *sta)
{
	(void)a;
	memset(&shim_assoc_req_sta, 0, sizeof(shim_assoc_req_sta));
	memcpy(shim_assoc_req_sta.cmn.mac_addr, sta->cmn.mac_addr, ETH_ALEN);
	shim_assoc_req_sta.cmn.aid = sta->cmn.aid;
	return &shim_assoc_req_sta;
}
static inline void rtw_ap_assoc_req_sta_commit(struct sta_info *sta, const struct sta_info *req) { (void)sta; (void)req; }
#define rtw_ap_parse_sta_capability(a, s, p) do { (void)(s); } while (0)
#define rtw_ap_parse_sta_supported_rates(a, s, p, l) _STATS_SUCCESSFUL_
#define rtw_ap_parse_sta_security_ie(a, s, e) _STATS_SUCCESSFUL_
#define rtw_ap_parse_sta_wmm_ie(a, s, p, l) do { (void)(s); } while (0)
#define rtw_ap_parse_sta_ht_ie(a, s, e) do { (void)(s); } while (0)
#define rtw_ap_parse_sta_vht_ie(a, s, e) do { (void)(s); } while (0)
#define bss_cap_update_on_sta_join(a, s) do { (void)(s); } while (0)
#define sta_info_update(a, s) do { (void)(s); } while (0)
#define issue_deauth(a, d, r) do { (void)(d); } while (0)
extern int shim_asocrsp_sent, shim_add_events;
static inline void issue_asocrsp(_adapter *a, unsigned short status, struct sta_info *s, int t) { (void)a; (void)status; (void)s; (void)t; shim_asocrsp_sent++; }
static inline void report_add_sta_event(_adapter *a, u8 *addr) { (void)a; (void)addr; shim_add_events++; }

/*
 * What expire_timeout_chk() reads besides the table, for a station that has
 * gone quiet: no keep-alive check by frames (the driver's default), no
 * aggregation, not the Wi-Fi test mode. ap_free_sta() stands in by
 * recording whom it would deauthenticate and delete: it does that by the
 * address, and the delete event frees the entry at that address.
 */
#define WIFI_STA_ALIVE_CHK_STATE 0x00000400
/* the two counters chk_sta_is_alive() compares, of the many the driver's macro moves */
#define sta_update_last_rx_pkts(sta) do { (sta)->sta_stats.last_rx_data_pkts = (sta)->sta_stats.rx_data_pkts; (sta)->sta_stats.last_rx_ctrl_pkts = (sta)->sta_stats.rx_ctrl_pkts; } while (0)
#define NR_XMITFRAME 128
#define _TIM_IE_ 5
#define WLAN_REASON_DEAUTH_LEAVING 3
#define ADDBA_TO 2000
#define STA_SET_MESH_PLINK(sta, link) do { } while (0)
#define update_beacon(a, ie, oui, tx, flags) do { (void)(a); } while (0)
#define wakeup_sta_to_xmit(a, s) do { (void)(s); } while (0)
#define associated_clients_update(a, u, t) do { (void)(u); } while (0)
#define send_delba_tx(a, addr) do { (void)(addr); } while (0)
#define issue_addba_req(a, ra, tid) do { (void)(ra); } while (0)
#define rtw_sta_set_timer(a, s, addr, t, sess, ms) _TRUE
static inline void rtw_addba_req_queued(u8 *waiting, u8 *tokens, u8 tid) { (void)waiting; (void)tokens; (void)tid; }
extern int shim_del_events;
extern u8 shim_del_addr[ETH_ALEN];
static inline u8 ap_free_sta(_adapter *a, struct sta_info *psta, bool active, u16 reason, bool enqueue)
{
	(void)a; (void)active; (void)reason; (void)enqueue;
	shim_del_events++;
	memcpy(shim_del_addr, psta->cmn.mac_addr, ETH_ALEN);
	return _FALSE;
}

/* the answers sent: the status of the last, and to whom */
extern int shim_auth_sent, shim_auth_status;
static inline void issue_auth(_adapter *a, struct sta_info *psta, unsigned short status) { (void)a; (void)psta; shim_auth_sent++; shim_auth_status = status; }

/* the session numbers of the module itself */
#include "rtw_sta_session.h"
#include "rtw_zero_keep.h"

static inline u32 wifi_mac_hash(const u8 *mac) { return mac[5] & (NUM_STA - 1); }
/*
 * The transmit key's byte (bit 0 the hold, the rest a count) and the
 * packet number's floor: include/rtw_tx_key.h's own functions. The entry's
 * end of drawing, rtw_tx_key_sta_end(), is the driver's (extract.h); its
 * lock, taken with interrupts saved or bottom halves off, is a lock like
 * any other here.
 */
#include "extract_txkey.h"
#define spin_lock_irqsave(l, f) _enter_critical_bh(l, &(f))
#define spin_unlock_irqrestore(l, f) _exit_critical_bh(l, &(f))
#define spin_lock_bh(l) _enter_critical_bh(l, NULL)
#define spin_unlock_bh(l) _exit_critical_bh(l, NULL)
u64 rtw_tx_key_sta_end(struct sta_info *sta);
static inline bool rtw_is_pre_link_sta(struct sta_priv *s, u8 *a) { (void)s; (void)a; return false; }
#define rtw_mi_update_iface_status(m, s) do { (void)(m); (void)(s); } while (0)
#define rtw_sta_stats_reset(a, p) do { (void)(a); (void)(p); } while (0)
/* phydm's row of the entry's id, set by that id and cleared where it names the entry, as hal_dm.c does */
static inline void rtw_hal_set_odm_var(_adapter *a, int v, struct sta_info *psta, int set)
{
	if (v != HAL_ODM_STA_INFO || psta->cmn.mac_id >= SHIM_MACID_NUM)
		return;
	if (set)
		a->phydm_sta_info[psta->cmn.mac_id] = &psta->cmn;
	else if (a->phydm_sta_info[psta->cmn.mac_id] == &psta->cmn)
		a->phydm_sta_info[psta->cmn.mac_id] = NULL;
}
#define rtw_os_wake_queue_at_free_stainfo(a, c) do { (void)(a); (void)(c); } while (0)
#define rtw_rx_park_drop_sta(a, p) do { (void)(a); (void)(p); } while (0)
/* the defrag queue and its count are tools/rx-parser-test's */
#define rtw_rx_defrag_flush(a, p) do { (void)(a); (void)(p); } while (0)
#define rtw_rx_answer_deauth(a, d, r) do { (void)(a); (void)(d); (void)(r); } while (0)
#define rtw_radio_on_oper_ch(a) ((void)(a), _TRUE)
#define rtw_get_current_time() 0u
/* a full table's room is tools/ap-auth-test's: here the pool alone */
#define rtw_ap_sta_alloc(a, addr, coming) (*(coming) = false, rtw_alloc_stainfo(&(a)->stapriv, (addr)))
#define rtw_free_recvframe(f, q) do { (void)(f); (void)(q); } while (0)
#define _rtw_up_sema(s) ((*(s))++)
#define rtw_thread_stop(t) do { (void)(t); } while (0)
#define rtw_mfree_sta_priv_lock(p) do { (void)(p); } while (0)
#define rtw_cfg80211_mgmt_tx_verdict(w, c, b, l, a, g) do { (void)(w); (void)(c); } while (0)
static inline void rtw_rx_reorder_end_drop(_adapter *a, struct recv_reorder_ctrl *r) { (void)a; r->enable = _FALSE; }

#define _rtw_init_sta_xmit_priv(x) do { \
	_rtw_init_listhead(&(x)->vo_q.sta_pending.queue); _rtw_init_listhead(&(x)->vo_q.tx_pending); \
	_rtw_init_listhead(&(x)->vi_q.sta_pending.queue); _rtw_init_listhead(&(x)->vi_q.tx_pending); \
	_rtw_init_listhead(&(x)->be_q.sta_pending.queue); _rtw_init_listhead(&(x)->be_q.tx_pending); \
	_rtw_init_listhead(&(x)->bk_q.sta_pending.queue); _rtw_init_listhead(&(x)->bk_q.tx_pending); \
} while (0)
#define _rtw_init_sta_recv_priv(r) _rtw_init_listhead(&(r)->defrag_q.queue)
static inline void rtw_st_ctl_init(struct st_ctl_s *c) { _rtw_init_listhead(&c->tracker_q.queue); c->tracker_cnt = 0; }
/* the trackers go with the entry, as rtw_st_ctl_clear_tracker_q() frees them (and rtw_st_ctl_deinit() with it) */
static inline void rtw_st_ctl_clear_tracker_q(struct st_ctl_s *c)
{
	while (!rtw_is_list_empty(&c->tracker_q.queue)) {
		_list *n = get_next(&c->tracker_q.queue);

		rtw_list_delete(n);
		rtw_mfree(n, sizeof(*n));
	}
	c->tracker_cnt = 0;
}
static inline void rtw_st_ctl_deinit(struct st_ctl_s *c) { rtw_st_ctl_clear_tracker_q(c); }
/* the frames of a queue are given back, as rtw_free_xmitframe_queue() does */
static inline void rtw_free_xmitframe_queue(struct xmit_priv *x, _queue *q)
{
	(void)x;
	while (!rtw_is_list_empty(&q->queue)) {
		struct xmit_frame *f = LIST_CONTAINOR(get_next(&q->queue), struct xmit_frame, list);

		rtw_list_delete(&f->list);
		rtw_mfree(f, sizeof(*f));
	}
}
/* a station's frames move to its sleep queue, as dequeue_xmitframes_to_sleeping_queue() moves them */
static inline void dequeue_xmitframes_to_sleeping_queue(_adapter *a, struct sta_info *psta, _queue *q)
{
	(void)a;
	while (!rtw_is_list_empty(&q->queue)) {
		struct xmit_frame *f = LIST_CONTAINOR(get_next(&q->queue), struct xmit_frame, list);

		rtw_list_delete(&f->list);
		rtw_list_insert_tail(&f->list, &psta->sleep_q.queue);
		psta->sleepq_len++;
	}
}

/* the AID bitmaps (rtw_tim_map_*() over rtw_bmp_*()) */
static inline void rtw_tim_map_set(_adapter *a, u8 *map, u8 id) { if (id / 8 < a->stapriv.aid_bmp_len) map[id / 8] |= (u8)(1 << (id % 8)); }
static inline void rtw_tim_map_clear(_adapter *a, u8 *map, u8 id) { if (id / 8 < a->stapriv.aid_bmp_len) map[id / 8] &= (u8)~(1 << (id % 8)); }

/* the HAL id table: an id taken with the entry, and the table's pointer to it */
static inline void rtw_alloc_macid(_adapter *a, struct sta_info *psta)
{
	int i;

	for (i = 1; i < SHIM_MACID_NUM; i++)
		if (!a->macid_ctl.used[i]) {
			a->macid_ctl.used[i] = 1;
			a->macid_ctl.sta[i] = psta;
			psta->cmn.mac_id = (u8)i;
			return;
		}
	psta->cmn.mac_id = 0;
}
/* the table's pointer, where it names the entry; the id stays taken */
static inline void rtw_macid_unlink(_adapter *a, struct sta_info *psta)
{
	u8 id = psta->cmn.mac_id;

	if (id < SHIM_MACID_NUM && a->macid_ctl.sta[id] == psta)
		a->macid_ctl.sta[id] = NULL;
}
/* the id, once rtw_macid_unlink() took the pointer */
static inline void rtw_release_macid(_adapter *a, struct sta_info *psta)
{
	u8 id = psta->cmn.mac_id;

	if (id && id < SHIM_MACID_NUM && a->macid_ctl.used[id])
		a->macid_ctl.used[id] = 0;
}

/*
 * The read sections and the grace period. A case runs each of its contexts
 * (the receive walk, a timer, the command thread, a process) by name: it
 * opens that context's section where the context begins and closes it where
 * it ends. synchronize_rcu() returns only once every section open at the
 * call has closed: in one thread that is a call with none open; one made
 * while another context's section is open fails the case (it would wait for
 * a context that cannot run). A slot that goes back to the pool while a
 * section that was open at the free is still open fails the case too.
 */
enum shim_ctx { CTX_RX, CTX_TIMER, CTX_CMD, CTX_PROC, CTX_NUM };
extern int shim_section_depth[CTX_NUM];
extern int shim_section_errors;
extern const char *shim_section_error;
static inline void shim_section_enter(enum shim_ctx c) { shim_section_depth[c]++; }
static inline void shim_section_exit(enum shim_ctx c) { if (shim_section_depth[c]-- <= 0) shim_section_errors++; }
static inline int shim_sections_open(void)
{
	int c, n = 0;

	for (c = 0; c < CTX_NUM; c++)
		n += shim_section_depth[c] > 0;
	return n;
}
static inline void synchronize_rcu(void)
{
	if (shim_sections_open()) {
		shim_section_errors++;
		shim_section_error = "the grace period was waited for with a read section open";
	}
}

/* poisoning of the pool (shim.c); a slot is poisoned when it goes back and unpoisoned when it is taken */
void shim_pool_poison(struct sta_info *psta);
void shim_pool_unpoison(struct sta_info *psta);

#endif
