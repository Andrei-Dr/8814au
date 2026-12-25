/******************************************************************************
 *
 * Copyright(c) 2007 - 2019 Realtek Corporation.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of version 2 of the GNU General Public License as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for
 * more details.
 *
 *****************************************************************************/
#ifndef __STA_INFO_H_
#define __STA_INFO_H_

#include <cmn_info/rtw_sta_info.h>

#define IBSS_START_MAC_ID	2
#include <rtw_chain_signal.h>
#include <rtw_sta_session.h>

#define NUM_STA MACID_NUM_SW_LIMIT

#ifndef CONFIG_RTW_MACADDR_ACL
	#define CONFIG_RTW_MACADDR_ACL 1
#endif

#ifndef CONFIG_RTW_PRE_LINK_STA
	#define CONFIG_RTW_PRE_LINK_STA 0
#endif

#define NUM_ACL 16

#define RTW_ACL_PERIOD_DEV 0
#define RTW_ACL_PERIOD_BSS 1
#define RTW_ACL_PERIOD_NUM 2

#define RTW_ACL_MODE_DISABLED				0
#define RTW_ACL_MODE_ACCEPT_UNLESS_LISTED	1
#define RTW_ACL_MODE_DENY_UNLESS_LISTED		2
#define RTW_ACL_MODE_MAX					3

#if CONFIG_RTW_MACADDR_ACL
extern const char *const _acl_period_str[RTW_ACL_PERIOD_NUM];
#define acl_period_str(mode) (((mode) >= RTW_ACL_PERIOD_NUM) ? "INVALID" : _acl_period_str[(mode)])
extern const char *const _acl_mode_str[RTW_ACL_MODE_MAX];
#define acl_mode_str(mode) (((mode) >= RTW_ACL_MODE_MAX) ? "INVALID" : _acl_mode_str[(mode)])
#endif

#ifndef RTW_PRE_LINK_STA_NUM
	#define RTW_PRE_LINK_STA_NUM 8
#endif

struct pre_link_sta_node_t {
	u8 valid;
	u8 addr[ETH_ALEN];
};

struct pre_link_sta_ctl_t {
	_lock lock;
	u8 num;
	struct pre_link_sta_node_t node[RTW_PRE_LINK_STA_NUM];
};

#ifdef CONFIG_TDLS
#define MAX_ALLOWED_TDLS_STA_NUM	4
#endif

enum sta_info_update_type {
	STA_INFO_UPDATE_NONE = 0,
	STA_INFO_UPDATE_BW = BIT(0),
	STA_INFO_UPDATE_RATE = BIT(1),
	STA_INFO_UPDATE_PROTECTION_MODE = BIT(2),
	STA_INFO_UPDATE_CAP = BIT(3),
	STA_INFO_UPDATE_HT_CAP = BIT(4),
	STA_INFO_UPDATE_VHT_CAP = BIT(5),
	STA_INFO_UPDATE_ALL = STA_INFO_UPDATE_BW
			      | STA_INFO_UPDATE_RATE
			      | STA_INFO_UPDATE_PROTECTION_MODE
			      | STA_INFO_UPDATE_CAP
			      | STA_INFO_UPDATE_HT_CAP
			      | STA_INFO_UPDATE_VHT_CAP,
	STA_INFO_UPDATE_MAX
};

struct rtw_wlan_acl_node {
	_list		        list;
	u8       addr[ETH_ALEN];
	u8       valid;
};

struct wlan_acl_pool {
	int mode;
	int num;
	struct rtw_wlan_acl_node aclnode[NUM_ACL];
	_queue	acl_node_q;
};

struct	stainfo_stats	{
	systime last_rx_time;

	u64 rx_mgnt_pkts;
	u64 rx_beacon_pkts;
	u64 rx_probereq_pkts;
	u64 rx_probersp_pkts; /* unicast to self */
	u64 rx_probersp_bm_pkts;
	u64 rx_probersp_uo_pkts; /* unicast to others */
	u64 rx_ctrl_pkts;
	u64 rx_data_pkts;
	u64 rx_data_bc_pkts;
	u64 rx_data_mc_pkts;
	u64 rx_data_qos_pkts[TID_NUM]; /* unicast only */

	u64	last_rx_mgnt_pkts;
	u64 last_rx_beacon_pkts;
	u64 last_rx_probereq_pkts;
	u64 last_rx_probersp_pkts; /* unicast to self */
	u64 last_rx_probersp_bm_pkts;
	u64 last_rx_probersp_uo_pkts; /* unicast to others */
	u64	last_rx_ctrl_pkts;
	u64	last_rx_data_pkts;
	u64 last_rx_data_bc_pkts;
	u64 last_rx_data_mc_pkts;
	u64 last_rx_data_qos_pkts[TID_NUM]; /* unicast only */

#ifdef CONFIG_TDLS
	u64 rx_tdls_disc_rsp_pkts;
	u64 last_rx_tdls_disc_rsp_pkts;
#endif

	/*
	 * MSDUs of this station that left the driver for the network stack
	 * (or, on an AP, for another station): counted where the interface
	 * counts its own (rtw_os_recv_indicate_pkt()), behind the reorder
	 * window, the replay check and the 802.1X gate, one for every MSDU of
	 * an A-MSDU. What the station dump reports as received. rx_data_pkts
	 * above counts MPDUs as they arrive, dropped later or not, and is what
	 * the link decisions go by (keep-alive, power save, roaming).
	 */
	atomic64_t rx_delivered_pkts;

	u64	rx_bytes;
	u64	rx_bc_bytes;
	u64	rx_mc_bytes;
	u64	last_rx_bytes;
	u64 last_rx_bc_bytes;
	u64 last_rx_mc_bytes;
	u64	rx_drops; /* TBD */
	u32 rx_tp_kbits;
	u32 smooth_rx_tp_kbits;

	u64	tx_pkts;
	u64	last_tx_pkts;

	u64	tx_bytes;
	u64	last_tx_bytes;
	u64 tx_drops; /* TBD */
	u32 tx_tp_kbits;
	u32 smooth_tx_tp_kbits;

#ifdef CONFIG_LPS_CHK_BY_TP
	u64 acc_tx_bytes;
	u64 acc_rx_bytes;
#endif

	/* unicast only */
	u64 last_rx_data_uc_pkts; /* For Read & Clear requirement in proc_get_rx_stat() */
	u32 duplicate_cnt;	/* Read & Clear, in proc_get_rx_stat() */
	u32 rxratecnt[128];	/* Read & Clear, in proc_get_rx_stat() */
	/*
	 * Totals of the firmware's TX reports for this station, counted and
	 * read through rtw_sta_tx_report() (hal/hal_com.c) under
	 * dvobj->txrpt.lock. They start again from 0 where this whole struct
	 * is cleared, at (re)association: rtw_sta_stats_reset(), nothing else.
	 */
	u64 tx_ok_cnt;		/* frames the peer acknowledged */
	u64 tx_fail_cnt;	/* frames given up on */
	u64 tx_retry_cnt;	/* retransmissions */
	u64 tx_rpt_pkts;	/* tx_pkts when the firmware was last asked */
	/* the last answer that brought both reports: rtw_txrpt_poll_limit() */
	u32 tx_rpt_last_frames;	/* frames acknowledged or given up */
	u32 tx_rpt_last_retry;	/* retransmissions */
	systime tx_rpt_time;	/* when the firmware was last asked */
	u32 tx_rpt_epoch;	/* which start of these statistics this is */
	u64 connected_at;	/* jiffies_64 at that start: the station dump's connected time */
	u8 tx_rpt_asked;	/* tx_rpt_time is set */
	u8 tx_rpt_gave_up;	/* the last request's reports did not both come */
	u8 tx_rpt_dead;		/* ... neither of them, or it was not handed over */
	u8 tx_rpt_valid;	/* RTW_TXRPT_GOT_*: a report of that kind was added */
#ifdef CONFIG_RTW_MESH
	u32 rx_hwmp_pkts;
	u32 last_rx_hwmp_pkts;
#endif
};

#ifndef DBG_SESSION_TRACKER
#define DBG_SESSION_TRACKER 0
#endif

/* session tracker status */
#define ST_STATUS_NONE		0
#define ST_STATUS_CHECK		BIT0
#define ST_STATUS_ESTABLISH	BIT1
#define ST_STATUS_EXPIRE	BIT2

#define ST_EXPIRE_MS (10 * 1000)

/*
 * The most trackers one station holds. They are kept for the Miracast mode
 * report (session_tracker_chk_for_sta()), which matches the local RTSP port,
 * the TDLS one and the peer's: 4 leaves room for a session on each and one
 * more. At the cap an unseen session takes the station's oldest tracker,
 * whatever its port (session_tracker_cmd_hdl()).
 */
#define SESSION_TRACKER_MAX_PER_STA 4

struct session_tracker {
	_list list; /* session_tracker_queue */
	u32 local_naddr;
	u16 local_port;
	u32 remote_naddr;
	u16 remote_port;
	systime set_time;
	u8 status;
};

/* session tracker cmd */
#define ST_CMD_ADD 0
#define ST_CMD_DEL 1
#define ST_CMD_CHK 2

struct st_cmd_parm {
	u8 cmd;
	struct sta_info *sta;	/* an ADD's or a DEL's; NULL for a CHK */
	u32 session;	/* the station's when the command was made (rtw_sta_cmd_due()) */
	u32 local_naddr; /* TODO: IPV6 */
	u16 local_port;
	u32 remote_naddr; /* TODO: IPV6 */
	u16 remote_port;
};

typedef bool (*st_match_rule)(_adapter *adapter, u8 *local_naddr, u8 *local_port, u8 *remote_naddr, u8 *remote_port);

struct st_register {
	u8 s_proto;
	st_match_rule rule;
};

#define SESSION_TRACKER_REG_ID_WFD 0
#define SESSION_TRACKER_REG_ID_NUM 1

struct st_ctl_t {
	struct st_register reg[SESSION_TRACKER_REG_ID_NUM];
	_queue tracker_q;
};

void rtw_st_ctl_init(struct st_ctl_t *st_ctl);
void rtw_st_ctl_deinit(struct st_ctl_t *st_ctl);
void rtw_st_ctl_register(struct st_ctl_t *st_ctl, u8 st_reg_id, struct st_register *reg);
void rtw_st_ctl_unregister(struct st_ctl_t *st_ctl, u8 st_reg_id);
bool rtw_st_ctl_chk_reg_s_proto(struct st_ctl_t *st_ctl, u8 s_proto);
bool rtw_st_ctl_chk_reg_rule(struct st_ctl_t *st_ctl, _adapter *adapter, u8 *local_naddr, u8 *local_port, u8 *remote_naddr, u8 *remote_port);
void rtw_st_ctl_rx(struct sta_info *sta, u8 *ehdr_pos, u32 pkt_len);
void dump_st_ctl(void *sel, struct st_ctl_t *st_ctl);

#ifdef CONFIG_TDLS
struct TDLS_PeerKey {
	u8 kck[16]; /* TPK-KCK */
	u8 tk[16]; /* TPK-TK; only CCMP will be used */
} ;
#endif /* CONFIG_TDLS */

#ifdef DBG_RX_DFRAME_RAW_DATA
struct sta_recv_dframe_info {

	u8 sta_data_rate;
	u8 sta_sgi;
	u8 sta_bw_mode;
	s8 sta_mimo_signal_strength[4];
	s8 sta_RxPwr[4];
	u8 sta_ofdm_snr[4];
};
#endif

#ifdef CONFIG_RTW_MESH
struct mesh_plink_ent;
struct rtw_ewma_err_rate {
	unsigned long internal;
};

/* Mesh airtime link metrics parameters */
struct rtw_atlm_param {
	struct rtw_ewma_err_rate err_rate; /* Now is PACKET error rate */
	u16 data_rate; /* The unit is 100Kbps */
	u16 total_pkt;
	u16 overhead; /* Channel access overhead */
};
#endif

struct sta_info {

	_lock	lock;
	_list	list; /* free_sta_queue */
	_list	hash_list; /* sta_hash */
	/* _list asoc_list; */ /* 20061114 */
	/* _list sleep_list; */ /* sleep_q */
	/* _list wakeup_list; */ /* wakeup_q */
	_adapter *padapter;
	struct cmn_sta_info cmn;

	struct sta_xmit_priv sta_xmitpriv;
	struct sta_recv_priv sta_recvpriv;

#ifdef DBG_RX_DFRAME_RAW_DATA
	struct sta_recv_dframe_info  sta_dframe_info;
	struct sta_recv_dframe_info  sta_dframe_info_bmc;
#endif
	_queue sleep_q;
	unsigned int sleepq_len;

	uint state;
	uint qos_option;
	u16 hwseq;

#ifdef CONFIG_RTW_80211K
	u8 rm_en_cap[5];
	u8 rm_diag_token;
#endif /* CONFIG_RTW_80211K */

	uint	ieee8021x_blocked;	/* 0: allowed, 1:blocked */
	uint	dot118021XPrivacy; /* aes, tkip... */
	/*
	 * The settings the station's association was made with, bound to the
	 * entry when the link is made (sec_bound), under tx_key_lock: the
	 * authentication algorithm (a dot11AuthAlgrthm_*), the group cipher,
	 * and, in dot118021XPrivacy, the pairwise one (an open or WEP link's
	 * privacy). Its frames take their cipher from these
	 * (RTW_STA_AUTH_ALGO(), GET_ENCRY_ALGO()), not from the interface's
	 * settings, which WEXT writes for the next association while this one
	 * is still up. An entry with nothing bound (a station of an AP or an
	 * IBSS this interface runs, a TDLS peer) follows the interface's.
	 */
	u8	sec_bound;
	u8	sec_auth_algo;
	u8	sec_grp_privacy;
	union Keytype	dot11tkiptxmickey;
	union Keytype	dot11tkiprxmickey;
	union Keytype	dot118021x_UncstKey;
	union pn48		dot11txpn;			/* PN48 used for Unicast xmit */
	union pn48		dot11rxpn;			/* PN48 used for Unicast recv. */
	struct rtw_rx_key	rx_key;				/* RX replay state of the pairwise key */
#ifdef CONFIG_RTW_MESH
	/* peer's GTK, RX only */
	u8 group_privacy;
	u8 gtk_bmp;
	union Keytype gtk;
	union pn48 gtk_pn;
	#ifdef CONFIG_IEEE80211W
	/* peer's IGTK, RX only */
	u8 igtk_bmp;
	u8 igtk_id;
	union Keytype igtk;
	union pn48 igtk_pn;
	#endif /* CONFIG_IEEE80211W */
#endif /* CONFIG_RTW_MESH */
#ifdef CONFIG_GTK_OL
	u8 kek[RTW_KEK_LEN];
	u8 kck[RTW_KCK_LEN];
	u8 replay_ctr[RTW_REPLAY_CTR_LEN];
#endif /* CONFIG_GTK_OL */
#ifdef CONFIG_IEEE80211W
	_timer dot11w_expire_timer;
	u32 sa_query_session;	/* the session dot11w_expire_timer was armed for */
	struct rtw_sa_query sa_query;	/* the requests that timer waits on (rtw_pmf.h); under lock */
	systime sa_query_since;	/* the procedure's first request, the start of its wait away (rtw_sa_query_waits()); under lock */
#endif /* CONFIG_IEEE80211W */

	u8	bssrateset[16];
	u32	bssratelen;

	u8	cts2self;
	u8	rtsen;

	u8	init_rate;
	u8	wireless_mode;	/* NETWORK_TYPE */

	struct stainfo_stats sta_stats;

#ifdef CONFIG_TDLS
	u32	tdls_sta_state;
	u8	SNonce[32];
	u8	ANonce[32];
	u32	TDLS_PeerKey_Lifetime;
	u32	TPK_count;
	_timer	TPK_timer;
	struct TDLS_PeerKey	tpk;
#ifdef CONFIG_TDLS_CH_SW
	u16	ch_switch_time;
	u16	ch_switch_timeout;
	/* u8	option; */
	_timer	ch_sw_timer;
	_timer	delay_timer;
	_timer	stay_on_base_chnl_timer;
	_timer	ch_sw_monitor_timer;
#endif
	_timer handshake_timer;
	u8 alive_count;
	_timer	pti_timer;
	u8	TDLS_RSNIE[20];	/* Save peer's RSNIE, used for sending TDLS_SETUP_RSP */
	u8	TDLS_RSNIE_len;	/* how much of TDLS_RSNIE the peer's last request filled: the answer echoes that */
#endif /* CONFIG_TDLS */

	/*
	 * Which session of this pool entry this is: see rtw_sta_session.h. Kept
	 * across the zeroing of the entry; written under sta_hash_lock
	 * (rtw_alloc_stainfo(), rtw_free_stainfo(), rtw_sta_session_restart()).
	 */
	u32 session;

	/* for A-MPDU TX, ADDBA timeout check	 */
	_timer addba_retry_timer;
	u32 addba_session;	/* the session addba_retry_timer was armed for */

	/* for A-MPDU Rx reordering buffer control */
	struct recv_reorder_ctrl recvreorder_ctrl[TID_NUM];
	ATOMIC_T continual_no_rx_packet[TID_NUM];
	/* for A-MPDU Tx */
	/* unsigned char		ampdu_txen_bitmap; */
	/* the start of each TID's TX block-ack session, as a draw of its counter (rtw_ba_start_admit()) */
	ATOMIC_T BA_starting_seqctrl[16];


#ifdef CONFIG_80211N_HT
	struct ht_priv	htpriv;
#endif

#ifdef CONFIG_80211AC_VHT
	struct vht_priv	vhtpriv;
#endif

	/* Notes:	 */
	/* STA_Mode: */
	/* curr_network(mlme_priv/security_priv/qos/ht) + sta_info: (STA & AP) CAP/INFO	 */
	/* scan_q: AP CAP/INFO */

	/* AP_Mode: */
	/* curr_network(mlme_priv/security_priv/qos/ht) : AP CAP/INFO */
	/* sta_info: (AP & STA) CAP/INFO */

	unsigned int expire_to;

	/*
	 * When the entry was handed out (rtw_get_current_time()): written once,
	 * by the allocation, and by nothing after, so that no frame a station
	 * repeats makes its entry younger. A full AP station table reads it to
	 * choose the entry that gives way (rtw_sta_evict.h).
	 */
	systime first_seen;
	/*
	 * When an association was last accepted in the entry: the allocation
	 * starts it at first_seen, and the restart of the entry's session for
	 * an association writes it, under asoc_list_lock
	 * (rtw_sta_session_restart()). Read under that lock, for an association
	 * without its pairwise key: a station that associates again begins its
	 * handshake over, and is left the time of one from there.
	 */
	systime asoc_seen;
	/*
	 * The station a full AP table made room for when this entry gave way,
	 * and until when the entry is kept for it (rtw_sta_owe()): set on the
	 * entry that gives way, read on its way back and in the pool, zeroed
	 * with the rest when an allocation hands the entry out again. Under
	 * sta_hash_lock.
	 */
	u8 owed;
	u8 owed_to[ETH_ALEN];
	systime owed_until;

#ifdef CONFIG_AP_MODE

	_list asoc_list;
	_list auth_list;

	unsigned int auth_seq;
	unsigned int authalg;
	unsigned char chg_txt[128];

	u16 capability;
	u16 listen_interval;	/* of its association request; an AP's SA Query waits on it (rtw_sa_query_wait()) */
	int flags;

	int dot8021xalg;/* 0:disable, 1:psk, 2:802.1x */
	int wpa_psk;/* 0:disable, bit(0): WPA, bit(1):WPA2 */
	int wpa_group_cipher;
	int wpa2_group_cipher;
	int wpa_pairwise_cipher;
	int wpa2_pairwise_cipher;

	u32 akm_suite_type;

	u8 bpairwise_key_installed;
	/*
	 * Station mode, the AP's entry: the connect request that asked for this
	 * association required management frame protection of this BSS
	 * (rtw_pmf_sta_required()). Written by rtw_sta_mfp_event() alone.
	 */
	u8 mfp_by_connect;
	/*
	 * Station mode, the AP's entry: user space's own side shows that
	 * management frame protection was negotiated for this association
	 * (rtw_pmf_sta_negotiated()). Written by rtw_sta_mfp_event() alone.
	 */
	u8 mfp_negotiated;
	/*
	 * This station's pairwise key is in the security CAM: set after the key
	 * handler writes it, cleared before its entry is cleared or the table is
	 * wiped. TX encrypts unicast frames to the station in software while it is
	 * clear.
	 */
	u8 pairwise_key_in_hw;
#ifdef CONFIG_RTW_80211R
	u8 ft_pairwise_key_installed;
#endif

#ifdef CONFIG_NATIVEAP_MLME
	u8 wpa_ie[32];

	u8 nonerp_set;
	u8 no_short_slot_time_set;
	u8 no_short_preamble_set;
	u8 no_ht_gf_set;
	u8 no_ht_set;
	u8 ht_20mhz_set;
	u8 ht_40mhz_intolerant;
	/*
	 * What this station's 20/40 coexistence reports asked of the BSS (a 20
	 * MHz request, an intolerant channel report), counted in mlme_priv
	 * beside ht_40mhz_intolerant and given back when the station leaves.
	 */
	u8 ht_20mhz_width_req;
	u8 ht_intolerant_ch_report;
#endif /* CONFIG_NATIVEAP_MLME */

#ifdef CONFIG_ATMEL_RC_PATCH
	u8 flag_atmel_rc;
#endif

	u8 qos_info;

	u8 max_sp_len;
	u8 uapsd_bk;/* BIT(0): Delivery enabled, BIT(1): Trigger enabled */
	u8 uapsd_be;
	u8 uapsd_vi;
	u8 uapsd_vo;

	u8 has_legacy_ac;
	unsigned int sleepq_ac_len;

#ifdef CONFIG_P2P
	/* p2p priv data */
	u8 is_p2p_device;
	u8 p2p_status_code;

	/* p2p client info */
	u8 dev_addr[ETH_ALEN];
	/* u8 iface_addr[ETH_ALEN]; */ /* = hwaddr[ETH_ALEN] */
	u8 dev_cap;
	u16 config_methods;
	u8 primary_dev_type[8];
	u8 num_of_secdev_type;
	u8 secdev_types_list[32];/* 32/8 == 4; */
	u16 dev_name_len;
	u8 dev_name[32];
#endif /* CONFIG_P2P */

#ifdef CONFIG_WFD
	u8 op_wfd_mode;
#endif

#ifdef CONFIG_TX_MCAST2UNI
	u8 under_exist_checking;
#endif /* CONFIG_TX_MCAST2UNI */

	u8 keep_alive_trycnt;

#ifdef CONFIG_AUTO_AP_MODE
	u8 isrc; /* this device is rc */
	u16 pid; /* pairing id */
#endif

#endif /* CONFIG_AP_MODE	 */

#ifdef CONFIG_RTW_MESH
	struct mesh_plink_ent *plink;

	u8 local_mps;
	u8 peer_mps;
	u8 nonpeer_mps;

	struct rtw_atlm_param metrics;
	/* The reference for nexthop_lookup */
	BOOLEAN alive;
#endif

#ifdef CONFIG_IOCTL_CFG80211
	u8 *pauth_frame;
	u32 auth_len;
	u64 auth_cookie;	/* of pauth_frame: its TX status is reported when it is sent or dropped */
	u8 *passoc_req;
	u32 assoc_req_len;
#endif

	u8		IOTPeer;			/* Enum value.	HT_IOT_PEER_E */
#ifdef CONFIG_LPS_PG
	u8		lps_pg_rssi_lv;
#endif

	/* To store the sequence number of received management frame */
	u16 RxMgmtFrameSeqNum;

	struct st_ctl_t st_ctl;
	u8 max_agg_num_minimal_record; /*keep minimal tx desc max_agg_num setting*/
	u8 curr_rx_rate;
	u8 curr_rx_rate_bmc;
	/* the last unicast data frame's rate and width, for the station dump (rtw_rx_rate_pack()) */
	u16 rx_rate_bw;
	/*
	 * Per RX path, the power of the last frame from this station whose
	 * PHY status had per-path values (rx_query_phy_status()). Plain
	 * bytes, written in the RX path and read by the station queries.
	 */
	u8 rx_chain_mask;	/* paths with a value */
	s8 rx_chain_signal[RTW_CHAIN_SIGNAL_NUM];	/* dBm */
#ifdef CONFIG_RTS_FULL_BW
	bool vendor_8812;
#endif

	/*
	 * Vaiables for queuing TX pkt a short period of time
	 * to wait something ready.
	 */
	u8 tx_q_enable;
	struct __queue tx_queue;
	_workitem tx_q_work;

	/*
	 * A retired entry, between the two halves of its free: its node on the
	 * table's sta_retired, then sta_ripe (under sta_hash_lock), and the two
	 * marks its retire sets, each under the lock of what it closes: the
	 * transmit lock (xmit_retired: no frame goes onto its sleep queue or
	 * access categories) and its tx_queue's lock (tx_queue_retired: no
	 * frame is held back on it and its queue is neither enabled nor
	 * switched off). Zeroed by the allocation.
	 */
	_list retire_list;
	u8 xmit_retired;
	u8 tx_queue_retired;
};

#ifdef CONFIG_RTW_MESH
#define STA_SET_MESH_PLINK(sta, link) (sta)->plink = link
#else
#define STA_SET_MESH_PLINK(sta, link) do {} while (0)
#endif

#define sta_tx_pkts(sta) \
	(sta->sta_stats.tx_pkts)

#define sta_last_tx_pkts(sta) \
	(sta->sta_stats.last_tx_pkts)

#define sta_rx_pkts(sta) \
	(sta->sta_stats.rx_mgnt_pkts \
	 + sta->sta_stats.rx_ctrl_pkts \
	 + sta->sta_stats.rx_data_pkts)

#define sta_last_rx_pkts(sta) \
	(sta->sta_stats.last_rx_mgnt_pkts \
	 + sta->sta_stats.last_rx_ctrl_pkts \
	 + sta->sta_stats.last_rx_data_pkts)

#define sta_rx_data_pkts(sta) (sta->sta_stats.rx_data_pkts)
#define sta_last_rx_data_pkts(sta) (sta->sta_stats.last_rx_data_pkts)

/* one MSDU of sta (none for a frame without a station entry) left the driver for the stack */
#define sta_rx_delivered(sta) \
	do { \
		if (sta) \
			atomic64_inc(&(sta)->sta_stats.rx_delivered_pkts); \
	} while (0)
#define sta_rx_delivered_pkts(sta) ((u64)atomic64_read(&(sta)->sta_stats.rx_delivered_pkts))

/*
 * A 64-bit member of a station's statistics, written by one path without a
 * lock and read by the station dump. On a 32-bit host a read that runs into
 * a write in progress can pair the halves of two values (off by 4 GiB at a
 * carry), so it reads again until two reads agree, a few times at most.
 */
static inline u64 sta_stats_read(const u64 *p)
{
#if BITS_PER_LONG == 64
	return READ_ONCE(*p);
#else
	u64 v = READ_ONCE(*p), w;
	int i;

	for (i = 0; i < 4; i++) {
		w = READ_ONCE(*p);
		if (w == v)
			break;
		v = w;
	}
	return v;
#endif
}

#define sta_rx_data_uc_pkts(sta) (sta->sta_stats.rx_data_pkts - sta->sta_stats.rx_data_bc_pkts - sta->sta_stats.rx_data_mc_pkts)
#define sta_last_rx_data_uc_pkts(sta) (sta->sta_stats.last_rx_data_pkts - sta->sta_stats.last_rx_data_bc_pkts - sta->sta_stats.last_rx_data_mc_pkts)

#define sta_rx_data_qos_pkts(sta, i) \
	(sta->sta_stats.rx_data_qos_pkts[i])

#define sta_last_rx_data_qos_pkts(sta, i) \
	(sta->sta_stats.last_rx_data_qos_pkts[i])

#define sta_rx_mgnt_pkts(sta) \
	(sta->sta_stats.rx_mgnt_pkts)

#define sta_last_rx_mgnt_pkts(sta) \
	(sta->sta_stats.last_rx_mgnt_pkts)

#define sta_rx_beacon_pkts(sta) \
	(sta->sta_stats.rx_beacon_pkts)

#define sta_last_rx_beacon_pkts(sta) \
	(sta->sta_stats.last_rx_beacon_pkts)

/*
 * Take back the count validate_recv_mgnt_frame() made of a beacon of @sta
 * that turned out not to be its link's (OnBeacon()): such a beacon is no
 * sign that the AP is alive (chk_ap_is_alive()). @sta is the frame's own
 * entry, the one the receive path stepped.
 */
static inline void sta_rx_beacon_uncount(struct sta_info *sta)
{
	if (sta && sta->sta_stats.rx_beacon_pkts)
		sta->sta_stats.rx_beacon_pkts--;
}

#define sta_rx_probereq_pkts(sta) \
	(sta->sta_stats.rx_probereq_pkts)

#define sta_last_rx_probereq_pkts(sta) \
	(sta->sta_stats.last_rx_probereq_pkts)

#define sta_rx_probersp_pkts(sta) \
	(sta->sta_stats.rx_probersp_pkts)

#define sta_last_rx_probersp_pkts(sta) \
	(sta->sta_stats.last_rx_probersp_pkts)

#define sta_rx_probersp_bm_pkts(sta) \
	(sta->sta_stats.rx_probersp_bm_pkts)

#define sta_last_rx_probersp_bm_pkts(sta) \
	(sta->sta_stats.last_rx_probersp_bm_pkts)

#define sta_rx_probersp_uo_pkts(sta) \
	(sta->sta_stats.rx_probersp_uo_pkts)

#define sta_last_rx_probersp_uo_pkts(sta) \
	(sta->sta_stats.last_rx_probersp_uo_pkts)

#ifdef CONFIG_RTW_MESH
#define update_last_rx_hwmp_pkts(sta) \
	do { \
		sta->sta_stats.last_rx_hwmp_pkts = sta->sta_stats.rx_hwmp_pkts; \
	} while(0)
#else
#define update_last_rx_hwmp_pkts(sta) do {} while(0)
#endif

#define sta_update_last_rx_pkts(sta) \
	do { \
		int __i; \
		\
		sta->sta_stats.last_rx_mgnt_pkts = sta->sta_stats.rx_mgnt_pkts; \
		sta->sta_stats.last_rx_beacon_pkts = sta->sta_stats.rx_beacon_pkts; \
		sta->sta_stats.last_rx_probereq_pkts = sta->sta_stats.rx_probereq_pkts; \
		sta->sta_stats.last_rx_probersp_pkts = sta->sta_stats.rx_probersp_pkts; \
		sta->sta_stats.last_rx_probersp_bm_pkts = sta->sta_stats.rx_probersp_bm_pkts; \
		sta->sta_stats.last_rx_probersp_uo_pkts = sta->sta_stats.rx_probersp_uo_pkts; \
		sta->sta_stats.last_rx_ctrl_pkts = sta->sta_stats.rx_ctrl_pkts; \
		update_last_rx_hwmp_pkts(sta); \
		\
		sta->sta_stats.last_rx_data_pkts = sta->sta_stats.rx_data_pkts; \
		sta->sta_stats.last_rx_data_bc_pkts = sta->sta_stats.rx_data_bc_pkts; \
		sta->sta_stats.last_rx_data_mc_pkts = sta->sta_stats.rx_data_mc_pkts; \
		for (__i = 0; __i < TID_NUM; __i++) \
			sta->sta_stats.last_rx_data_qos_pkts[__i] = sta->sta_stats.rx_data_qos_pkts[__i]; \
	} while (0)

#define STA_RX_PKTS_ARG(sta) \
	sta->sta_stats.rx_mgnt_pkts \
	, sta->sta_stats.rx_ctrl_pkts \
	, sta->sta_stats.rx_data_pkts

#define STA_LAST_RX_PKTS_ARG(sta) \
	sta->sta_stats.last_rx_mgnt_pkts \
	, sta->sta_stats.last_rx_ctrl_pkts \
	, sta->sta_stats.last_rx_data_pkts

#define STA_RX_PKTS_DIFF_ARG(sta) \
	sta->sta_stats.rx_mgnt_pkts - sta->sta_stats.last_rx_mgnt_pkts \
	, sta->sta_stats.rx_ctrl_pkts - sta->sta_stats.last_rx_ctrl_pkts \
	, sta->sta_stats.rx_data_pkts - sta->sta_stats.last_rx_data_pkts

#define STA_PKTS_FMT "(m:%llu, c:%llu, d:%llu)"

#define sta_rx_uc_bytes(sta) (sta->sta_stats.rx_bytes - sta->sta_stats.rx_bc_bytes - sta->sta_stats.rx_mc_bytes)
#define sta_last_rx_uc_bytes(sta) (sta->sta_stats.last_rx_bytes - sta->sta_stats.last_rx_bc_bytes - sta->sta_stats.last_rx_mc_bytes)

#ifdef CONFIG_WFD
#define STA_OP_WFD_MODE(sta) (sta)->op_wfd_mode
#define STA_SET_OP_WFD_MODE(sta, mode) (sta)->op_wfd_mode = (mode)
#else
#define STA_OP_WFD_MODE(sta) 0
#define STA_SET_OP_WFD_MODE(sta, mode) do {} while (0)
#endif

#define AID_BMP_LEN(max_aid) ((max_aid + 1) / 8 + (((max_aid + 1) % 8) ? 1 : 0))

struct	sta_priv {

	u8 *pallocated_stainfo_buf;
	u8 *pstainfo_buf;
	_queue	free_sta_queue;

	_lock sta_hash_lock;
	_list   sta_hash[NUM_STA];
	/*
	 * Moves, under sta_hash_lock, in every critical section that takes a
	 * station out of sta_hash. Whoever keeps the result of a lookup (the RX
	 * walk) reads it BEFORE the lookup and trusts the result only while it
	 * still reads the same. A lookup that finds a station ran before the
	 * section that unhashes it, so its result carries the generation that
	 * section ends; a lookup stamped with the current generation ran after
	 * every such section and cannot have found a station they removed. So
	 * a station that is free, or on its way there, is never trusted under
	 * the current generation. A pre-link station stays hashed across
	 * rtw_free_stainfo() and is not freed there: no move. A station
	 * handed out again was unhashed before, so its reuse needs none either.
	 */
	u32 sta_hash_gen;

	/*
	 * The highest TX packet number an entry that was given back had drawn
	 * (rtw_tx_key_pn_floor()); a new entry starts from it. Under
	 * sta_hash_lock. Never reset: it lives as long as the interface.
	 */
	u64 tx_pn_floor;

	/*
	 * The session number this pool handed out last (rtw_sta_session.h):
	 * every session that begins in an entry of the pool takes the next one
	 * (rtw_sta_session_issue()), so no two associations of the pool hold
	 * the same live number. Under sta_hash_lock. Zero with the pool (the
	 * entries are zeroed with it); never reset.
	 */
	u32 session_last;
	/*
	 * The entry of the broadcast station: set by its one allocation, at
	 * the adapter's init, and kept for the table's life (started over in
	 * place, never freed: rtw_bcmc_sta_restart(), rtw_sta_retire()). NULL
	 * before that. Under sta_hash_lock.
	 */
	struct sta_info *bcmc_entry;
	/*
	 * The second half of a free comes later (rtw_sta_reap_work()): retired
	 * entries wait on sta_retired for one grace period that begins after
	 * their retire ended, then on sta_ripe for the command thread
	 * (RTW_CMD_REQ_STA_REAP). sta_reap_stopped: the table goes, no work
	 * is scheduled any more (rtw_stainfo_shutdown_all()). Under
	 * sta_hash_lock.
	 */
	_list sta_retired;
	_list sta_ripe;
	_workitem sta_reap_work;
	u8 sta_reap_stopped;
	int asoc_sta_count;
	_queue sleep_q;
	_queue wakeup_q;

	_adapter *padapter;

	u32 adhoc_expire_to;

	int rx_chk_limit;

#ifdef CONFIG_AP_MODE
	_list asoc_list;
	_list auth_list;
	_lock asoc_list_lock;
	_lock auth_list_lock;
	u8 asoc_list_cnt;
	u8 auth_list_cnt;

	unsigned int auth_to;  /* sec, time to expire in authenticating. */
	unsigned int assoc_to; /* sec, time to expire before associating. */
	unsigned int expire_to; /* sec , time to expire after associated. */

	/*
	 * The scratch entry a (re)association request is parsed into until it
	 * is accepted (rtw_ap_assoc_req_sta_load()). It is no station: it is
	 * in no table and on no list, and only the members a request speaks of
	 * mean anything in it. One per interface is enough, so no memory is
	 * asked for it when a request comes in: an interface handles its
	 * management frames one at a time, in the walk of the device's receive
	 * path (mgt_dispatcher() from validate_recv_mgnt_frame() only; one
	 * walker at a time has that path, usb_recv_tasklet()).
	 */
	struct sta_info assoc_req_sta;

	/*
	* pointers to STA info; based on allocated AID or NULL if AID free
	* AID is in the range 1-2007, so sta_aid[0] corresponders to AID 1
	*/
	struct sta_info **sta_aid;
	u16 max_aid;
	u16 started_aid; /* started AID for allocation search */
	bool rr_aid; /* round robin AID allocation, will modify started_aid */
	u8 aid_bmp_len; /* in byte */
	u8 *sta_dz_bitmap;
	u8 *tim_bitmap;
	struct rtw_bcn_log bcn_no_room;	/* lines about elements with no room in the beacon */
	struct rtw_bcn_log mgnt_no_room;	/* lines about elements with no room in a management frame the driver builds */

	u16 max_num_sta;

#if CONFIG_RTW_MACADDR_ACL
	struct wlan_acl_pool acl_list[RTW_ACL_PERIOD_NUM];
#endif

	#if CONFIG_RTW_PRE_LINK_STA
	struct pre_link_sta_ctl_t pre_link_sta_ctl;
	#endif

#endif /* CONFIG_AP_MODE */

#ifdef CONFIG_ATMEL_RC_PATCH
	u8 atmel_rc_pattern[6];
#endif
};


__inline static u32 wifi_mac_hash(const u8 *mac)
{
	u32 x;

	x = mac[0];
	x = (x << 2) ^ mac[1];
	x = (x << 2) ^ mac[2];
	x = (x << 2) ^ mac[3];
	x = (x << 2) ^ mac[4];
	x = (x << 2) ^ mac[5];

	x ^= x >> 8;
	x  = x & (NUM_STA - 1);

	return x;
}


extern u32	_rtw_init_sta_priv(struct sta_priv *pstapriv);
void rtw_sta_session_restart(_adapter *padapter, struct sta_info *psta, bool asoc);
void rtw_sta_pairwise_key_forget(_adapter *padapter, struct sta_info *psta);
struct sta_info *rtw_get_stainfo_session(struct sta_priv *pstapriv, const u8 *hwaddr, u32 *session);
bool rtw_sta_session_is_locked(struct sta_priv *pstapriv, struct sta_info *psta, u32 session);
bool rtw_sta_cipher_set(struct sta_priv *pstapriv, struct sta_info *psta, u32 session, const u32 *cipher);
bool rtw_sta_mfp_event(struct sta_priv *pstapriv, struct sta_info *psta, u32 session,
		       enum rtw_pmf_sta_event event, bool own_mfp);
bool rtw_sta_key_removed(struct sta_priv *pstapriv, struct sta_info *psta, u32 session, bool made);
bool rtw_sta_set_timer(_adapter *padapter, struct sta_info *psta, const u8 *addr,
		       _timer *timer, u32 *session, u32 ms);
bool rtw_sta_rearm_timer(_adapter *padapter, struct sta_info *psta, const u8 *addr,
			 _timer *timer, u32 session, u32 ms);
/* for the handler of a timer armed with rtw_sta_set_timer(): the session it was armed for is still on */
#define rtw_sta_timer_due(psta, armed_for) rtw_sta_session_same(READ_ONCE((psta)->session), armed_for)
extern u32	_rtw_free_sta_priv(struct sta_priv *pstapriv);
void rtw_stainfo_shutdown_all(struct sta_priv *pstapriv);
void rtw_sta_reap_ripe(_adapter *padapter);
void rtw_sta_reap_all(_adapter *padapter, bool table_goes);

#define stainfo_offset_valid(offset) (offset < NUM_STA && offset >= 0)
int rtw_stainfo_offset(struct sta_priv *stapriv, struct sta_info *sta);
struct sta_info *rtw_get_stainfo_by_offset(struct sta_priv *stapriv, int offset);

extern struct sta_info *rtw_alloc_stainfo(struct	sta_priv *pstapriv, const u8 *hwaddr);
extern u32	rtw_free_stainfo(_adapter *padapter , struct sta_info *psta);
bool rtw_free_stainfo_session(_adapter *padapter, struct sta_info *psta, u32 session);
bool rtw_sta_owe(struct sta_priv *pstapriv, struct sta_info *psta, u32 session, const u8 *addr, u32 ms);
bool rtw_sta_owed_pending(struct sta_priv *pstapriv, const u8 *addr);
extern void rtw_free_all_stainfo(_adapter *padapter);
extern struct sta_info *rtw_get_stainfo(struct sta_priv *pstapriv, const u8 *hwaddr);
struct sta_info *rtw_get_stainfo_locked(struct sta_priv *pstapriv, const u8 *hwaddr);
extern u32 rtw_init_bcmc_stainfo(_adapter *padapter);
extern void rtw_bcmc_sta_restart(_adapter *padapter, struct sta_info *psta);
extern struct sta_info *rtw_get_bcmc_stainfo(_adapter *padapter);

#ifdef CONFIG_AP_MODE
u16 rtw_aid_alloc(_adapter *adapter, struct sta_info *sta);
void dump_aid_status(void *sel, _adapter *adapter);
#endif

#if CONFIG_RTW_MACADDR_ACL
extern u8 rtw_access_ctrl(_adapter *adapter, const u8 *mac_addr);
void dump_macaddr_acl(void *sel, _adapter *adapter);
#endif

bool rtw_is_pre_link_sta(struct sta_priv *stapriv, u8 *addr);
/*
 * An AP's station entry is associated: its association request was accepted
 * (OnAssocReq() sets WIFI_FW_ASSOC_SUCCESS, update_sta_info_apmode()
 * _FW_LINKED) and the association has not ended (ap_free_sta() takes
 * _FW_LINKED back). Not so: an entry made by an authentication alone, one
 * that waits to be freed after its association ended, the AP's own entry and
 * the entry of the group address. Only such an entry sends data and control
 * frames to the AP (the receive paths ask this in the AP state).
 */
#define rtw_ap_sta_associated(psta) (((psta)->state & (WIFI_FW_ASSOC_SUCCESS | _FW_LINKED)) == (WIFI_FW_ASSOC_SUCCESS | _FW_LINKED))

#if CONFIG_RTW_PRE_LINK_STA
struct sta_info *rtw_pre_link_sta_add(struct sta_priv *stapriv, u8 *hwaddr);
void rtw_pre_link_sta_del(struct sta_priv *stapriv, u8 *hwaddr);
void rtw_pre_link_sta_ctl_reset(struct sta_priv *stapriv);
void rtw_pre_link_sta_ctl_init(struct sta_priv *stapriv);
void rtw_pre_link_sta_ctl_deinit(struct sta_priv *stapriv);
void dump_pre_link_sta_ctl(void *sel, struct sta_priv *stapriv);
#endif /* CONFIG_RTW_PRE_LINK_STA */

#endif /* _STA_INFO_H_ */
