/* SPDX-License-Identifier: GPL-2.0 */
/*
 * What the functions extract.h cuts out of the driver need, for running them
 * in user space: the members of the adapter, the station table and a station
 * entry they touch, the list primitives with the kernel's semantics, and the
 * calls they make into the rest of the driver as recorders (main.c). The
 * macros and the structures of the elements come from the driver's headers
 * (types.h); the enumerators and sizes repeated here are checked against the
 * headers that define them (Makefile).
 */
#ifndef __ASSOC_REQ_SHIM_H__
#define __ASSOC_REQ_SHIM_H__

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rxparse_host.h"

typedef int sint;
typedef unsigned int uint;
typedef unsigned long SIZE_PTR;
typedef int _irqL;
typedef int _lock;

/* the options of the default build that the handler and the parsers stand under */
#define CONFIG_AP_MODE 1
#define CONFIG_IEEE80211W
#define CONFIG_IOCTL_CFG80211
#define CONFIG_NATIVEAP_MLME
#define CONFIG_80211N_HT
#define CONFIG_80211AC_VHT
#define CONFIG_P2P
#define CONFIG_WFD
#define CONFIG_RTS_FULL_BW

#define _TRUE 1
#define _FALSE 0
#define TRUE 1
#define _SUCCESS 1
#define _FAIL 0
#define ETH_ALEN 6
#define NUM_STA 8

#if __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
#error "the host tests read little-endian fields in place"
#endif
#define cpu_to_le16(x) ((u16)(x))
#define le16_to_cpu(x) ((u16)(x))
#define be16_to_cpu(x) ((u16)__builtin_bswap16(x))

#define _rtw_memcpy(d, s, n) memcpy((d), (s), (n))
#define _rtw_memset(d, c, n) memset((d), (c), (n))
/* the driver's compare answers _TRUE for equal bytes */
#define _rtw_memcmp(a, b, n) (memcmp((a), (b), (n)) == 0 ? _TRUE : _FALSE)
#define RTW_INFO(...) do { } while (0)
#define RTW_DBG(...) do { } while (0)
#define RTW_PRINT(...) do { } while (0)
#define MAC_FMT "%02x:%02x:%02x:%02x:%02x:%02x"
#define MAC_ARG(x) (x)[0], (x)[1], (x)[2], (x)[3], (x)[4], (x)[5]
#define FUNC_ADPT_FMT "%s"
#define FUNC_ADPT_ARG(a) ""
extern unsigned long shim_warnings;
#define rtw_warn_on(c) do { if (c) shim_warnings++; } while (0)
/* the kernel's: unsigned, so that bit 31 is one */
#define BIT(n) (1u << (n))

#include "types.h"
#include "rtw_rx_ie.h"

/* wifi.h */
enum {
	WIFI_MGT_TYPE = 0,
	WIFI_ASSOCREQ = (0 | WIFI_MGT_TYPE),
	WIFI_ASSOCRSP = (BIT(4) | WIFI_MGT_TYPE),
	WIFI_REASSOCREQ = (BIT(5) | WIFI_MGT_TYPE),
	WIFI_REASSOCRSP = (BIT(5) | BIT(4) | WIFI_MGT_TYPE),
};
enum {
	_STATS_SUCCESSFUL_ = 0,
	_STATS_FAILURE_ = 1,
	_STATS_CAP_FAIL_ = 10,
	_STATS_UNABLE_HANDLE_STA_ = 17,
	_STATS_REFUSED_TEMPORARILY_ = 30,
};
#define _RSON_CLS2_ 6
#define P2P_ROLE_GO 3
/* rtw_mlme_ext.h */
#define RT_HT_CAP_USE_JAGUAR_BCUT 0x02
#define RT_HT_CAP_USE_JAGUAR_CCUT 0x04
#define WIFI_FW_AUTH_NULL 0x00000100
#define WIFI_FW_AUTH_SUCCESS 0x00000400
#define WIFI_FW_ASSOC_SUCCESS 0x00004000
#define _HW_STATE_AP_ 0x03
#define WIFI_FW_AP_STATE _HW_STATE_AP_
/* rtw_mlme.h */
#define WIFI_ASOC_STATE 0x00000001
#define _FW_LINKED WIFI_ASOC_STATE
/* any value: the tests and the cut code only compare them */
#define NL80211_AUTHTYPE_SAE 9
#define RTW_MLME_IE_WPS_BEACON 1

typedef enum { ParseOK = 0, ParseUnknown = 1, ParseFailed = -1 } ParseRes;

/* lists: the kernel's list_head */
typedef struct list_head {
	struct list_head *next, *prev;
} _list;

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

/* locks: one thread; a lock taken twice or let go untaken is a test failure */
extern int shim_lock_errors;
#define _enter_critical_bh(l, i) do { if ((*(l))++) shim_lock_errors++; (void)(i); } while (0)
#define _exit_critical_bh(l, i) do { if (!(*(l))--) shim_lock_errors++; (void)(i); } while (0)

/* the members of phydm's part of an entry that an association request reaches */
struct cmn_sta_info {
	u16 aid;
	u8 mac_addr[6];
};

/*
 * A station entry: every member OnAssocReq(), the parsers and the commit
 * touch, under the driver's names and types, and between them members a
 * request has no business with (the link's own state), which the tests watch.
 */
struct sta_info {
	_lock lock;
	struct cmn_sta_info cmn;

	uint state;
	uint qos_option;

	u8 bpairwise_key_installed;
	u8 bssrateset[16];
	u32 bssratelen;

	struct ht_priv htpriv;
	struct vht_priv vhtpriv;

	unsigned int expire_to;
	_list asoc_list;
	_list auth_list;
	unsigned int authalg;

	u16 capability;
	u16 listen_interval;
	int flags;

	int dot8021xalg;
	int wpa_psk;
	int wpa_group_cipher;
	int wpa2_group_cipher;
	int wpa_pairwise_cipher;
	int wpa2_pairwise_cipher;
	u32 akm_suite_type;
	u8 wpa_ie[32];

	u8 qos_info;
	u8 max_sp_len;
	u8 uapsd_bk;
	u8 uapsd_be;
	u8 uapsd_vi;
	u8 uapsd_vo;
	u8 has_legacy_ac;

	u8 is_p2p_device;
	u8 p2p_status_code;
	u8 dev_addr[ETH_ALEN];
	u8 dev_cap;
	u16 config_methods;
	u8 primary_dev_type[8];
	u8 num_of_secdev_type;
	u8 secdev_types_list[32];
	u16 dev_name_len;
	u8 dev_name[32];

	u8 *passoc_req;
	u32 assoc_req_len;

	bool vendor_8812;

	/* the link's own, which no request moves: stands for every member not named above */
	u8 link_state[16];
};

struct sta_priv {
	_list asoc_list;
	_list auth_list;
	_lock asoc_list_lock;
	_lock auth_list_lock;
	u8 asoc_list_cnt;
	u8 auth_list_cnt;
	unsigned int expire_to;
	struct sta_info *sta_aid[NUM_STA];
	u16 max_aid;
	u16 started_aid;
	bool rr_aid;
	u16 max_num_sta;
	/* what a request is parsed into until it is accepted */
	struct sta_info assoc_req_sta;
};

typedef struct {
	struct { u32 SsidLength; u8 Ssid[32]; } Ssid;
} WLAN_BSSID_EX;

struct mlme_ext_info {
	u32 state;
	WLAN_BSSID_EX network;
};
struct mlme_ext_priv {
	struct mlme_ext_info mlmext_info;
	u8 ap_stopping;
};
struct qos_priv {
	unsigned int qos_option;
};
struct mlme_priv {
	struct qos_priv qospriv;
	struct ht_priv htpriv;
	struct vht_priv vhtpriv;
};
struct security_priv {
	u32 wpa_psk;
	u32 wpa_group_cipher;
	u32 wpa2_group_cipher;
	u32 wpa_pairwise_cipher;
	u32 wpa2_pairwise_cipher;
	u8 mfp_opt;
	u32 auth_type;
};
struct wifidirect_info {
	int role;
};
typedef struct adapter {
	int is_ap;
	struct mlme_ext_priv mlmeextpriv;
	struct mlme_priv mlmepriv;
	struct security_priv securitypriv;
	struct sta_priv stapriv;
	struct wifidirect_info wdinfo;
} _adapter;

union recv_frame {
	struct {
		struct {
			u8 *rx_data;
			uint len;
		} hdr;
	} u;
};

#define MLME_IS_AP(a) ((a)->is_ap)
#define MLME_IS_MESH(a) 0
/* asked more than once for one request: the answer may change between (main.c) */
int shim_p2p_chk_role(struct wifidirect_info *wdinfo, int role);
#define rtw_p2p_chk_role(wdinfo, r) shim_p2p_chk_role((wdinfo), (r))

/* an element the AP sets for its beacon (rtw_mlme.h): held, read, let go */
struct rtw_mlme_ie {
	u32 len;
	u8 data[64];
};

/* the rest of the driver, as recorders (main.c) */
void *rtw_zmalloc(u32 sz);
void rtw_mfree(void *pbuf, u32 sz);
struct sta_info *rtw_get_stainfo(struct sta_priv *pstapriv, const u8 *hwaddr);
void rtw_sa_query_start(_adapter *padapter, struct sta_info *psta);
void issue_asocrsp(_adapter *padapter, unsigned short status, struct sta_info *pstat, int pkt_type);
int issue_deauth(_adapter *padapter, unsigned char *da, unsigned short reason);
/* the refusal limited per interface (rtw_rx_answer_deauth(), core/rtw_recv.c), and whether the radio is on the operating channel: main.c */
void rtw_rx_answer_deauth(_adapter *adapter, u8 *da, u16 reason);
bool rtw_radio_on_oper_ch(_adapter *adapter);
void report_add_sta_event(_adapter *padapter, unsigned char *MacAddr);
void bss_cap_update_on_sta_join(_adapter *padapter, struct sta_info *psta);
void sta_info_update(_adapter *padapter, struct sta_info *psta);
u16 rtw_ap_linking_test_force_asoc_fail(void);
bool rtw_sec_pmksa_cached(_adapter *adapter, const u8 *bssid);
struct rtw_mlme_ie *rtw_mlme_get_ie(struct mlme_priv *mlme, u32 id);
void rtw_mlme_put_ie(struct rtw_mlme_ie *blk);
void rtw_process_wfd_ies(_adapter *adapter, u8 *ies, uint ies_len, const char *tag);

/* the cut functions that are called ahead of their definition */
u8 *rtw_get_ie(const u8 *pbuf, sint index, sint *len, sint limit);
u8 *rtw_get_ie_ex_n(const u8 *in_ie, uint in_len, u8 eid, const u8 *oui, u8 oui_len, u8 *ie, size_t ie_size, uint *ielen);
u8 *rtw_get_wps_attr_content_n(u8 *wps_ie, uint wps_ielen, u16 target_attr_id, u8 *buf_content, size_t buf_size, uint *len_content);
u8 *rtw_get_p2p_ie_n(const u8 *in_ie, int in_len, u8 *p2p_ie, size_t p2p_ie_size, uint *p2p_ielen);
u8 *rtw_get_p2p_attr_content_n(u8 *p2p_ie, uint p2p_ielen, u8 target_attr_id, u8 *buf_content, size_t buf_size, uint *len_content);
int rtw_parse_wpa_ie(u8 *wpa_ie, int wpa_ie_len, int *group_cipher, int *pairwise_cipher, u32 *akm);
int rtw_parse_wpa2_ie(u8 *wpa_ie, int wpa_ie_len, int *group_cipher, int *pairwise_cipher, u32 *akm, u8 *mfp_opt);
int rtw_ies_get_supported_rate(u8 *ies, uint ies_len, u8 *rate_set, u8 *rate_num);
void UpdateBrateTblForSoftAP(u8 *bssrateset, u32 bssratelen);

#endif /* __ASSOC_REQ_SHIM_H__ */
