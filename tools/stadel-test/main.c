// SPDX-License-Identifier: GPL-2.0
/*
 * What a station-delete event does when its turn in the command queue comes:
 * rtw_stadel_event_callback() from ../../core/rtw_mlme.c, compiled as it is
 * (stadel_extract.h), over a model of the state it reads. What it calls is
 * written to a trace, and every case wants one trace exactly.
 *
 * The event is queued when it is reported and runs later. A station's link
 * may have ended by then: a connect issued while linked frees the link and
 * queues its join, and a deauthentication from the old AP taken in before
 * the command thread ran the disassociation queues the old AP's event behind
 * that join. Such an event must not tear down the join, and must not report
 * the mac_id it carries, which another station may hold by now. An IBSS
 * peer's event for a peer that is already deleted must not delete it again
 * (that would re-create the IBSS).
 */
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef int sint;
typedef unsigned long _irqL;
typedef struct { int held; } _lock;
typedef struct { _lock lock; } _queue;
typedef struct list_head { struct list_head *next, *prev; } _list;

#include "rtw_sta_session.h"	/* the module's own session numbers: issued, same */

#define _TRUE 1
#define _FALSE 0
#define _SUCCESS 1
#define _FAIL 0
#define ETH_ALEN 6

#define WIFI_NULL_STATE 0x00000000
#define _FW_LINKED 0x00000001
#define WIFI_STATION_STATE 0x00000008
#define WIFI_AP_STATE 0x00000010
#define WIFI_ADHOC_STATE 0x00000020
#define WIFI_ADHOC_MASTER_STATE 0x00000040
#define _FW_UNDER_LINKING 0x00000080
#define WIFI_MESH_STATE 0x00000100

#define WLAN_REASON_ACTIVE_ROAM 65533
#define WLAN_REASON_EXPIRATION_CHK 65535
#define RTW_ROAM_ON_EXPIRED 0x2
#define RTW_ROAM_ACTIVE 0x4

/* the default build's roaming code is compiled with the rest */
#define CONFIG_LAYER2_ROAMING

typedef struct {
	u32 SsidLength;
	u8 Ssid[33];
} NDIS_802_11_SSID;

typedef struct {
	u8 MacAddress[ETH_ALEN];
	NDIS_802_11_SSID Ssid;
} WLAN_BSSID_EX;

struct wlan_network {
	WLAN_BSSID_EX network;
	int fixed;
};

struct mlme_priv {
	_lock lock;
	sint fw_state;
	struct wlan_network cur_network;
	_queue scanned_queue;
	NDIS_802_11_SSID assoc_ssid;
	struct wlan_network *roam_network;
};

struct sta_info {
	u8 mac[ETH_ALEN];
	int in_use;
	/* the association the entry holds (rtw_sta_session.h) */
	u32 session;
	/* an AP's list of associated stations */
	_list asoc_list;
};

#define NSTA 4
struct sta_priv {
	struct sta_info sta[NSTA];
	int asoc_sta_count;
	u32 session_last;
	_list asoc_list;
	_lock asoc_list_lock;
	int asoc_list_cnt;
};

struct registry_priv {
	WLAN_BSSID_EX dev_network;
	u8 wifi_spec;
	u8 max_roaming_times;
};

struct mlme_ext_info {
	WLAN_BSSID_EX network;
};

struct mlme_ext_priv {
	struct mlme_ext_info mlmext_info;
};

typedef struct _ADAPTER {
	struct mlme_priv mlmepriv;
	struct sta_priv stapriv;
	struct registry_priv registrypriv;
	struct mlme_ext_priv mlmeextpriv;
} _adapter;

static __attribute__((format(printf, 1, 2))) void RTW_INFO(const char *fmt, ...) { (void)fmt; }
static __attribute__((format(printf, 1, 2))) void RTW_ERR(const char *fmt, ...) { (void)fmt; }
#define MAC_FMT "%02x:%02x:%02x:%02x:%02x:%02x"
#define MAC_ARG(x) ((const u8 *)(x))[0], ((const u8 *)(x))[1], ((const u8 *)(x))[2], \
	((const u8 *)(x))[3], ((const u8 *)(x))[4], ((const u8 *)(x))[5]
#define FUNC_ADPT_FMT "%s(%s)"
#define FUNC_ADPT_ARG(adapter) __func__, ((adapter) ? "wlan0" : "")

/* --- the trace ------------------------------------------------------------ */

static char trace[512];
static int locks;
/*
 * A disconnect in process context that holds the mlme lock when the event
 * asks for it: it takes the link down before the event gets the lock.
 */
static struct mlme_priv *unlink_at_lock;

static void rec(const char *what)
{
	if (strlen(trace) + strlen(what) + 2 >= sizeof(trace))
		abort();
	if (trace[0])
		strcat(trace, " ");
	strcat(trace, what);
}

/* --- what the function calls --------------------------------------------- */

static sint check_fwstate(struct mlme_priv *pmlmepriv, sint state)
{
	if (state == WIFI_NULL_STATE && pmlmepriv->fw_state == WIFI_NULL_STATE)
		return _TRUE;
	return (pmlmepriv->fw_state & state) ? _TRUE : _FALSE;
}

static void set_fwstate(struct mlme_priv *pmlmepriv, sint state)
{
	pmlmepriv->fw_state |= state;
}

static void _clr_fwstate_(struct mlme_priv *pmlmepriv, sint state)
{
	pmlmepriv->fw_state &= ~state;
}

#define MLME_IS_AP(adapter) check_fwstate(&(adapter)->mlmepriv, WIFI_AP_STATE)
#define MLME_IS_MESH(adapter) check_fwstate(&(adapter)->mlmepriv, WIFI_MESH_STATE)

static void _enter_critical_bh(_lock *plock, _irqL *pirqL)
{
	(void)pirqL;
	if (unlink_at_lock && plock == &unlink_at_lock->lock) {
		_clr_fwstate_(unlink_at_lock, _FW_LINKED);
		unlink_at_lock = NULL;
	}
	plock->held++;
	locks++;
}

static void _exit_critical_bh(_lock *plock, _irqL *pirqL)
{
	(void)pirqL;
	if (plock->held <= 0)
		abort();
	plock->held--;
	locks--;
}

static void _rtw_memcpy(void *dst, const void *src, u32 sz)
{
	memcpy(dst, src, sz);
}

static void _rtw_memset(void *pbuf, int c, u32 sz)
{
	memset(pbuf, c, sz);
}

/* the driver's: _TRUE when the bytes are the same */
static int _rtw_memcmp(const void *dst, const void *src, u32 sz)
{
	return memcmp(dst, src, sz) == 0 ? _TRUE : _FALSE;
}

static u8 *get_my_bssid(WLAN_BSSID_EX *pnetwork)
{
	return pnetwork->MacAddress;
}

static u32 get_WLAN_BSSID_EX_sz(WLAN_BSSID_EX *bss)
{
	(void)bss;
	return sizeof(WLAN_BSSID_EX);
}

static struct sta_info *rtw_get_stainfo(struct sta_priv *pstapriv, const u8 *hwaddr)
{
	int i;

	for (i = 0; i < NSTA; i++)
		if (pstapriv->sta[i].in_use && !memcmp(pstapriv->sta[i].mac, hwaddr, ETH_ALEN))
			return &pstapriv->sta[i];
	return NULL;
}

static struct sta_info *rtw_get_stainfo_session(struct sta_priv *pstapriv, const u8 *hwaddr, u32 *session)
{
	struct sta_info *psta = rtw_get_stainfo(pstapriv, hwaddr);

	if (psta)
		*session = psta->session;
	return psta;
}

static void rtw_sta_mstatus_disc_rpt(_adapter *adapter, u8 mac_id)
{
	rec("disc_rpt");
}

static void rtw_wfd_st_switch(struct sta_info *psta, int on)
{
}

static u32 rtw_free_stainfo(_adapter *adapter, struct sta_info *psta)
{
	rec("free_sta");
	if (psta) {
		psta->in_use = 0;
		adapter->stapriv.asoc_sta_count--;
	}
	return _SUCCESS;
}

/* the free of an entry by the session its holder means: nothing for an entry that holds another by now */
static bool rtw_free_stainfo_session(_adapter *adapter, struct sta_info *psta, u32 session)
{
	rec("free_sta_s");
	if (!psta || !rtw_sta_session_same(psta->session, session))
		return false;
	psta->in_use = 0;
	adapter->stapriv.asoc_sta_count--;
	return true;
}

/* --- the SA Query timeout event (rtw_sta_timeout_event_callback()) -------- */

#define WLAN_REASON_PREV_AUTH_NOT_VALID 2
#define STA_INFO_UPDATE_ALL 0
#define READ_ONCE(x) (x)

static void _rtw_init_listhead(_list *l)
{
	l->next = l;
	l->prev = l;
}

static void rtw_list_insert_tail(_list *n, _list *head)
{
	n->prev = head->prev;
	n->next = head;
	head->prev->next = n;
	head->prev = n;
}

/* the driver's: the node is left pointing at itself */
static void rtw_list_delete(_list *n)
{
	n->prev->next = n->next;
	n->next->prev = n->prev;
	_rtw_init_listhead(n);
}

static u32 rtw_is_list_empty(_list *l)
{
	return l->next == l;
}

struct ap_sta_rx_end {
	struct sta_info *sta;
	u32 session;
	u16 tids;
};

/* the end of an association: its deauthentication, its delete event */
static u8 ap_free_sta_locked(_adapter *adapter, struct sta_info *psta, bool active, u16 reason, bool enqueue,
			     struct ap_sta_rx_end *rx_end)
{
	rec(adapter->stapriv.asoc_list_lock.held ? "ap_free" : "ap_free_unlocked");
	return _FALSE;
}

/* the radio on the operating channel, in every case here: whether the free sends its frames is held by a source rule (rx.rules) */
static bool rtw_radio_on_oper_ch(_adapter *adapter)
{
	(void)adapter;
	return _TRUE;
}

static void ap_free_sta_rx_end(_adapter *adapter, struct ap_sta_rx_end *rx_end)
{
}

static void associated_clients_update(_adapter *adapter, u8 updated, u32 sta_info_type)
{
}

static void mlmeext_sta_del_event_callback(_adapter *padapter)
{
	rec("mlmeext");
}

static int rtw_chk_roam_flags(_adapter *adapter, int flags)
{
	return 0;
}

static int rtw_to_roam(_adapter *adapter)
{
	return 0;
}

static void rtw_dec_to_roam(_adapter *adapter)
{
}

static void rtw_set_to_roam(_adapter *adapter, u8 to_roam)
{
}

static void rtw_free_uc_swdec_pending_queue(_adapter *adapter)
{
	rec("swdec");
}

static void rtw_free_assoc_resources(_adapter *adapter, u8 lock_scanned_queue)
{
	if (!adapter->mlmepriv.lock.held)
		abort();
	rec("free_assoc");
}

static u8 rtw_disassoc_cmd(_adapter *adapter, u32 deauth_timeout_ms, int flags)
{
	rec("disassoc");
	return 0;
}

static u8 rtw_free_assoc_resources_cmd(_adapter *adapter, u8 lock_scanned_queue, int flags)
{
	rec("free_assoc_cmd");
	return 0;
}

static void rtw_free_mlme_priv_ie_data(struct mlme_priv *pmlmepriv)
{
	rec("free_ies");
}

static void rtw_indicate_disconnect(_adapter *padapter, u16 reason, u8 locally_generated)
{
	rec("indicate");
	_clr_fwstate_(&padapter->mlmepriv, _FW_LINKED | _FW_UNDER_LINKING);
}

static void _rtw_roaming(_adapter *padapter, struct wlan_network *tgt_network)
{
	rec("roaming");
}

static struct wlan_network *_rtw_find_network(_queue *scanned_queue, const u8 *addr)
{
	return NULL;
}

static void rtw_free_network_nolock(_adapter *padapter, struct wlan_network *pnetwork)
{
	rec("free_network");
}

static void rtw_update_registrypriv_dev_network(_adapter *adapter)
{
}

static void rtw_generate_random_ibss(u8 *pibss)
{
}

static u8 rtw_create_ibss_cmd(_adapter *adapter, int flags)
{
	rec("create_ibss");
	return _SUCCESS;
}

#include "stadel_extract.h"

/* --- the cases ------------------------------------------------------------ */

static const u8 AP_A[ETH_ALEN] = { 0x02, 0x00, 0x00, 0x00, 0x00, 0x0a };
static const u8 AP_B[ETH_ALEN] = { 0x02, 0x00, 0x00, 0x00, 0x00, 0x0b };
static const u8 PEER_P[ETH_ALEN] = { 0x02, 0x00, 0x00, 0x00, 0x00, 0x1c };
static const u8 PEER_Q[ETH_ALEN] = { 0x02, 0x00, 0x00, 0x00, 0x00, 0x1d };

static _adapter ad;
static int failed;

static void setup(sint fw_state, const u8 *cur, const u8 *ext)
{
	memset(&ad, 0, sizeof(ad));
	unlink_at_lock = NULL;
	ad.mlmepriv.fw_state = fw_state;
	memcpy(ad.mlmepriv.cur_network.network.MacAddress, cur, ETH_ALEN);
	memcpy(ad.mlmeextpriv.mlmext_info.network.MacAddress, ext, ETH_ALEN);
	/* the broadcast/multicast station */
	ad.stapriv.asoc_sta_count = 1;
	_rtw_init_listhead(&ad.stapriv.asoc_list);
}

/* a station in the table; returns the session of the association it holds */
static u32 add_sta(const u8 *mac)
{
	int i;

	for (i = 0; i < NSTA; i++)
		if (!ad.stapriv.sta[i].in_use) {
			memcpy(ad.stapriv.sta[i].mac, mac, ETH_ALEN);
			ad.stapriv.sta[i].in_use = 1;
			ad.stapriv.sta[i].session = rtw_sta_session_issue(&ad.stapriv.session_last);
			_rtw_init_listhead(&ad.stapriv.sta[i].asoc_list);
			ad.stapriv.asoc_sta_count++;
			return ad.stapriv.sta[i].session;
		}
	abort();
}

/* an event queued for the association that held session (0: for an address without an entry) */
static void event_of(const char *name, const u8 *mac, u32 session, u16 reason, const char *want)
{
	struct stadel_event ev;

	memset(&ev, 0, sizeof(ev));
	memcpy(ev.macaddr, mac, ETH_ALEN);
	memcpy(ev.rsvd, &reason, sizeof(reason));
	ev.mac_id = 3;
	ev.session = session;
	trace[0] = 0;
	locks = 0;
	rtw_stadel_event_callback(&ad, (u8 *)&ev);
	if (strcmp(trace, want) || locks) {
		printf("FAIL %s\n     want \"%s\"\n     got  \"%s\"%s\n", name, want, trace,
		       locks ? " (a lock is still held)" : "");
		failed++;
	} else
		printf("ok   %s\n", name);
}

static void event(const char *name, const u8 *mac, u16 reason, const char *want)
{
	event_of(name, mac, 0, reason, want);
}

/* an AP's station, associated: in the table and on the association list; returns its session */
static u32 add_client(const u8 *mac)
{
	u32 session = add_sta(mac);
	struct sta_info *sta = rtw_get_stainfo(&ad.stapriv, mac);

	rtw_list_insert_tail(&sta->asoc_list, &ad.stapriv.asoc_list);
	ad.stapriv.asoc_list_cnt++;
	return session;
}

/*
 * The timeout event of a station's SA Query, queued for the association that
 * held session (the one the query was started on); listed says whether the
 * station is on the association list behind it.
 */
static void timeout_of(const char *name, const u8 *mac, u32 session, const char *want, int listed)
{
	struct stadel_event ev;
	struct sta_info *sta = rtw_get_stainfo(&ad.stapriv, mac);
	int on;

	memset(&ev, 0, sizeof(ev));
	memcpy(ev.macaddr, mac, ETH_ALEN);
	ev.mac_id = 3;
	ev.session = session;
	trace[0] = 0;
	locks = 0;
	rtw_sta_timeout_event_callback(&ad, (u8 *)&ev);
	on = sta && !rtw_is_list_empty(&sta->asoc_list);
	if (strcmp(trace, want) || locks || on != listed || ad.stapriv.asoc_list_cnt != listed) {
		printf("FAIL %s\n     want \"%s\", %s the list\n     got  \"%s\", %s the list, %d counted%s\n", name, want,
		       listed ? "on" : "off", trace, on ? "on" : "off", ad.stapriv.asoc_list_cnt,
		       locks ? " (a lock is still held)" : "");
		failed++;
	} else
		printf("ok   %s\n", name);
}

#define TEARDOWN "disc_rpt mlmeext swdec free_assoc free_ies indicate roaming"

int main(void)
{
	u32 session;

	/* a station */
	setup(WIFI_STATION_STATE | _FW_LINKED, AP_A, AP_A);
	add_sta(AP_A);
	event("sta: the AP of the live link ends it", AP_A, 7, TEARDOWN);
	if (check_fwstate(&ad.mlmepriv, _FW_LINKED))
		printf("FAIL sta: the link is still up after its AP's event\n"), failed++;

	setup(WIFI_STATION_STATE | _FW_LINKED, AP_A, AP_A);
	add_sta(AP_A);
	event("sta: an expiry of the live link ends it", AP_A, WLAN_REASON_EXPIRATION_CHK, TEARDOWN);

	/* a connect to B replaced the link to A; A's event waited behind the join */
	setup(WIFI_STATION_STATE | _FW_UNDER_LINKING, AP_A, AP_B);
	event("sta: the old AP's event behind a join to another AP does nothing", AP_A, 7, "");
	if (!check_fwstate(&ad.mlmepriv, _FW_UNDER_LINKING))
		printf("FAIL sta: the join to another AP is no longer under way\n"), failed++;

	/*
	 * A connect to the same AP: mlmeext's BSS is that AP again, the link is
	 * not up and the AP has no station until the join's event. Should the
	 * join already be associated when the old event's turn comes, mlmeext's
	 * part would disconnect it: the old event is dropped whole.
	 */
	setup(WIFI_STATION_STATE | _FW_UNDER_LINKING, AP_A, AP_A);
	event("sta: the old link's event behind a join to the same AP does nothing", AP_A, 7, "");
	if (!check_fwstate(&ad.mlmepriv, _FW_UNDER_LINKING))
		printf("FAIL sta: the join to the same AP is no longer under way\n"), failed++;

	/* a disconnect took the link down before the event's turn; it runs its own disassociation */
	setup(WIFI_STATION_STATE, AP_A, AP_A);
	event("sta: the AP's event after the link is down does nothing", AP_A, 7, "");

	/* the link is down, the AP's station still there */
	setup(WIFI_STATION_STATE, AP_A, AP_A);
	add_sta(AP_A);
	event("sta: the AP's event while no link is up does nothing", AP_A, 7, "");

	/* the link is up, the AP's station already freed */
	setup(WIFI_STATION_STATE | _FW_LINKED, AP_A, AP_A);
	event("sta: the AP's event without the AP's station does nothing", AP_A, 7, "");
	if (!check_fwstate(&ad.mlmepriv, _FW_LINKED))
		printf("FAIL sta: the link went down for an event without the AP's station\n"), failed++;

	/* linked, but the event names another station than the link's AP */
	setup(WIFI_STATION_STATE | _FW_LINKED, AP_A, AP_A);
	add_sta(AP_A);
	add_sta(AP_B);
	event("sta: an event for a station that is not the link's AP does nothing", AP_B, 7, "");

	/* linked to the BSS mlmeext is on, the link's network another one */
	setup(WIFI_STATION_STATE | _FW_LINKED, AP_B, AP_A);
	add_sta(AP_A);
	event("sta: an event for mlmeext's AP that is not the link's network's leaves the link", AP_A, 7,
	      "disc_rpt mlmeext");
	if (!check_fwstate(&ad.mlmepriv, _FW_LINKED))
		printf("FAIL sta: the link went down for another network's AP\n"), failed++;

	/* a disconnect takes the link down while the event waits for the mlme lock */
	setup(WIFI_STATION_STATE | _FW_LINKED, AP_A, AP_A);
	add_sta(AP_A);
	unlink_at_lock = &ad.mlmepriv;
	event("sta: a link that goes down while the event waits for the lock is not torn down again", AP_A, 7,
	      "disc_rpt mlmeext");

	/* an IBSS */
	setup(WIFI_ADHOC_STATE, AP_B, AP_B);
	add_sta(PEER_P);
	add_sta(PEER_Q);
	event("ibss: a peer's event deletes it", PEER_P, WLAN_REASON_EXPIRATION_CHK, "disc_rpt mlmeext free_sta");
	event("ibss: a second event for the deleted peer does nothing", PEER_P, WLAN_REASON_EXPIRATION_CHK, "");
	event("ibss: the last peer's event deletes it and makes the IBSS anew", PEER_Q,
	      WLAN_REASON_EXPIRATION_CHK, "disc_rpt mlmeext free_sta create_ibss");
	if (!check_fwstate(&ad.mlmepriv, WIFI_ADHOC_MASTER_STATE) || check_fwstate(&ad.mlmepriv, WIFI_ADHOC_STATE))
		printf("FAIL ibss: the IBSS made anew is not its master's\n"), failed++;
	event("ibss: a second event for the last peer does not make the IBSS anew again", PEER_Q,
	      WLAN_REASON_EXPIRATION_CHK, "");

	setup(WIFI_ADHOC_MASTER_STATE, AP_B, AP_B);
	event("ibss master: an event for a peer that is not there does nothing", PEER_P,
	      WLAN_REASON_EXPIRATION_CHK, "");

	/* an AP: the event ends the association it was queued for */
	setup(WIFI_AP_STATE, AP_B, AP_B);
	session = add_sta(PEER_P);
	event_of("ap: a client's event deletes it", PEER_P, session, 3, "disc_rpt free_sta_s");
	if (rtw_get_stainfo(&ad.stapriv, PEER_P))
		printf("FAIL ap: the client is still in the table after its event\n"), failed++;

	/*
	 * The client left and its event waited; by its turn the client is
	 * associated again. The event is the ended association's: the one
	 * the address holds now stays, and its mac_id is not reported
	 * disconnected.
	 */
	setup(WIFI_AP_STATE, AP_B, AP_B);
	session = add_sta(PEER_P);
	ad.stapriv.sta[0].session = rtw_sta_session_issue(&ad.stapriv.session_last);
	event_of("ap: the event of an association that ended leaves the one its address holds now", PEER_P, session, 3, "");
	if (!rtw_get_stainfo(&ad.stapriv, PEER_P))
		printf("FAIL ap: an ended association's event freed the client's new association\n"), failed++;

	/* queued for an address that had no entry: an entry the address got since is not its */
	setup(WIFI_AP_STATE, AP_B, AP_B);
	add_sta(PEER_P);
	event_of("ap: an event queued for no entry leaves the entry its address got since", PEER_P, 0, 3, "");
	if (!rtw_get_stainfo(&ad.stapriv, PEER_P))
		printf("FAIL ap: an event queued for no entry freed an entry\n"), failed++;

	/* the entry is gone by the event's turn (a refused frame freed it): the id it held is reported, nothing is freed */
	setup(WIFI_AP_STATE, AP_B, AP_B);
	event_of("ap: an event whose entry is gone frees nothing", PEER_P, 5, 3, "disc_rpt free_sta_s");
	if (ad.stapriv.asoc_sta_count != 1)
		printf("FAIL ap: an event whose entry is gone counted an entry out\n"), failed++;

	/* an AP: the timeout of an SA Query ends the association the query was started on */
	setup(WIFI_AP_STATE, AP_B, AP_B);
	session = add_client(PEER_P);
	timeout_of("ap: the timeout of a client's SA Query ends its association", PEER_P, session, "ap_free", 0);

	/*
	 * The query timed out and its event waited; by its turn the client
	 * left and is associated again. The event is the ended association's:
	 * the one the address holds now stays.
	 */
	setup(WIFI_AP_STATE, AP_B, AP_B);
	session = add_client(PEER_P);
	ad.stapriv.sta[0].session = rtw_sta_session_issue(&ad.stapriv.session_last);
	timeout_of("ap: the timeout of an association that ended leaves the one its address holds now", PEER_P, session, "", 1);

	/* a timeout that names no association ends none */
	setup(WIFI_AP_STATE, AP_B, AP_B);
	add_client(PEER_P);
	timeout_of("ap: a timeout that names no association ends none", PEER_P, 0, "", 1);

	/* the client is off the association list by the event's turn (another end got there first): nothing a second time */
	setup(WIFI_AP_STATE, AP_B, AP_B);
	session = add_sta(PEER_P);
	timeout_of("ap: a timeout for a client that is off the list does nothing", PEER_P, session, "", 0);

	setup(WIFI_AP_STATE, AP_B, AP_B);
	timeout_of("ap: a timeout whose entry is gone does nothing", PEER_P, 5, "", 0);

	if (failed) {
		printf("%d case(s) failed\n", failed);
		return 1;
	}
	printf("all cases passed\n");
	return 0;
}
