// SPDX-License-Identifier: GPL-2.0
/*
 * Authentication frames against an AP's station table: usage ap_auth_test
 *
 * Each case builds the table the way the driver has it after an association
 * (the module's own allocation, lookup and free, extract.h), hands frames to
 * the module's OnAuth() and checks the entries, the association and
 * authentication lists, and what went out. After every case the lists must
 * walk back to their heads with the counts the table keeps.
 */
#include <limits.h>
#include <signal.h>
#include <unistd.h>
#include "shim.h"
#include "rtw_rx_ie.h"

int shim_lock_errors;
unsigned long shim_now;
struct shim_verdict shim_verdicts[16];
int shim_verdict_n;
void (*enter_hook)(void);
_lock *enter_hook_at;
void rtw_cfg80211_mgmt_tx_verdict(struct wireless_dev *wdev, u64 cookie, const u8 *buf, size_t len, bool ack, gfp_t gfp)
{
	(void)wdev; (void)buf;
	if (shim_verdict_n < 16)
		shim_verdicts[shim_verdict_n] = (struct shim_verdict){ cookie, (u32)len, ack, gfp };
	shim_verdict_n++;
}

#include "extract.h"

static unsigned long checks, failures;

#define CHECK(cond, ...) do { \
		checks++; \
		if (!(cond)) { \
			failures++; \
			fprintf(stderr, "FAIL %s:%d: %s: ", __FILE__, __LINE__, #cond); \
			fprintf(stderr, __VA_ARGS__); \
			fputc('\n', stderr); \
		} \
	} while (0)

/* what went out, and what was handed up */
static struct {
	int auth, sa_query_start, sa_query_tx, mframe_up;
	u8 auth_ra[ETH_ALEN];
	unsigned short auth_status;
	const struct sta_info *auth_sta, *sa_query_sta;
	int auth_alg, auth_challenge;
	unsigned int auth_seq;
	u8 auth_chg[128];
	u8 sa_ra[ETH_ALEN];
	unsigned char sa_action;
} out;

void issue_auth(_adapter *padapter, struct sta_info *psta, unsigned short status)
{
	out.auth++;
	out.auth_sta = psta;
	memcpy(out.auth_ra, psta->cmn.mac_addr, ETH_ALEN);
	out.auth_status = status;
	/* what the frame says, read as the module's issue_auth() reads it, at the call */
	out.auth_alg = status == _STATS_SUCCESSFUL_ ? psta->authalg : 0;
	out.auth_seq = psta->auth_seq;
	out.auth_challenge = psta->auth_seq == 2 && (psta->state & WIFI_FW_AUTH_STATE) && out.auth_alg != 0;
	memcpy(out.auth_chg, psta->chg_txt, sizeof(out.auth_chg));
}

void rtw_sa_query_start(_adapter *padapter, struct sta_info *psta)
{
	out.sa_query_start++;
	out.sa_query_sta = psta;
}

void issue_action_SA_Query(_adapter *padapter, unsigned char *raddr, unsigned char action, unsigned short tid, u8 key_type)
{
	out.sa_query_tx++;
	memcpy(out.sa_ra, raddr, ETH_ALEN);
	out.sa_action = action;
}

void rtw_cfg80211_rx_mframe(_adapter *adapter, union recv_frame *rframe, const char *msg) { out.mframe_up++; }
/* whether the radio is on the interface's operating channel (core/rtw_xmit.c): a case sets it away */
static int radio_away;
bool rtw_radio_on_oper_ch(_adapter *adapter) { return radio_away ? _FALSE : _TRUE; }
/* may a received frame be answered now (core/rtw_xmit.c): the AP of the cases is linked, so where the radio is decides */
bool rtw_rx_may_answer(_adapter *adapter) { return radio_away ? _FALSE : _TRUE; }
/* whether a frame under WEP decrypts: only the answer to a challenge a case sends (rx_auth_answer()) */
static int wep_ok;
int rtw_wep_decrypt(_adapter *padapter, u8 *precvframe) { return wep_ok ? _SUCCESS : _FAIL; }
/* the address filter: a case makes it refuse */
static int acl_refuse;
u8 rtw_access_ctrl(_adapter *adapter, const u8 *mac_addr) { return acl_refuse ? _FALSE : _TRUE; }
u16 rtw_ap_linking_test_force_auth_fail(void) { return 0; }
/* a challenge of its own for each attempt */
static u8 chg_byte = 0x5a;
void get_random_bytes(void *buf, int n) { memset(buf, chg_byte++, n); }
/* the frames the receive path dropped, and the reason of the last */
static struct { int n, reason; } dropped;
void rtw_rx_drop(void *recvpriv, int reason) { dropped.n++; dropped.reason = reason; }
/* a packet number that is ahead: the replay check has cases of its own (tools/rx-parser-test) */
int rtw_rx_frame_stale(const union recv_frame *prframe) { return 0; }
u8 rtw_is_pre_link_sta(struct sta_priv *stapriv, u8 *addr) { return _FALSE; }

#define POOL 5

static _adapter ad;

unsigned long shim_cmd_requests;
static struct dvobj_priv dvobj_world;

/*
 * The second half of the frees made so far, as it comes after them: the
 * table's work (its grace period), then the command thread's request
 * (rtw_sta_reap_work(), RTW_CMD_REQ_STA_REAP).
 */
static void shim_reap(void)
{
	_workitem *w = &ad.stapriv.sta_reap_work;

	if (w->pending) {
		w->pending = 0;
		w->func(w);
	}
	if (shim_cmd_requests & (1UL << RTW_CMD_REQ_STA_REAP)) {
		shim_cmd_requests &= ~(1UL << RTW_CMD_REQ_STA_REAP);
		rtw_sta_reap_ripe(&ad);
	}
}
static struct wiphy wiphy_world;
static struct wireless_dev wdev_world = { &wiphy_world };
static struct sta_info pool[POOL];
static struct sta_priv *sp = &ad.stapriv;

/*
 * What sta2ap_data_frame() and sta2sta_data_frame() do with the entry they
 * found. The power-save processing as far as the map of sleeping stations
 * goes: stop_sta_xmit() sets the bit of the entry's association id there,
 * wakeup_sta_to_xmit() clears it. Bit 0 is the group's.
 */
static struct {
	int pwrbit, wmmps, counted;
	const struct sta_info *sta;
} rxd;

void process_pwrbit_data(_adapter *padapter, union recv_frame *precv_frame, struct sta_info *psta)
{
	rxd.pwrbit++;
	rxd.sta = psta;
	if (precv_frame->u.hdr.rx_data[1] & 0x10)
		sp->sta_dz_bitmap[psta->cmn.aid >> 3] |= 1 << (psta->cmn.aid & 7);
	else
		sp->sta_dz_bitmap[psta->cmn.aid >> 3] &= ~(1 << (psta->cmn.aid & 7));
}
void process_wmmps_data(_adapter *padapter, union recv_frame *precv_frame, struct sta_info *psta) { rxd.wmmps++; }
void count_rx_stats(_adapter *padapter, union recv_frame *prframe, struct sta_info *sta) { rxd.counted++; }

/*
 * The two power-save maps of an AP (stations asleep; frames buffered), one
 * bit for each association id and bit 0 for the group. rtw_tim_map_clear()
 * with the driver's signature (the id is a u8 there): it clears the bit, and
 * counts a clear made while the transmit lock is not held, the lock the
 * writers of the maps hold.
 */
#define MAX_AID (NUM_STA - 2)
static struct { int clears, unlocked; } tim;
/* both halves of a free run the row that clears an entry's bits (rtw_sta_drain_xmit()) */
#define FREE_HALVES 2

void rtw_tim_map_clear(_adapter *padapter, u8 *map, u8 id)
{
	tim.clears++;
	if (!padapter->xmitpriv.lock)
		tim.unlocked++;
	if (id / 8 < (int)sizeof(padapter->stapriv.tim_bitmap))
		map[id / 8] &= ~(1 << (id % 8));
}

static const u8 AP[ETH_ALEN] = { 0x02, 0, 0, 0, 0, 0xa1 };
static const u8 STA_A[ETH_ALEN] = { 0x02, 0, 0, 0, 0, 0x11 };
static const u8 STA_B[ETH_ALEN] = { 0x02, 0, 0, 0, 0, 0x12 };
static const u8 STA_C[ETH_ALEN] = { 0x02, 0, 0, 0, 0, 0x13 };
static const u8 STA_D[ETH_ALEN] = { 0x02, 0, 0, 0, 0, 0x14 };
static const u8 BCAST[ETH_ALEN] = { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff };

/*
 * The end of an association through the driver's teardown
 * (ap_free_sta_locked(), core/rtw_ap.c): it sends the deauthentication when
 * it is asked to, tells user space, and queues the delete event that frees
 * the entry. Recorded here, with the session the entry holds at the call:
 * the one that event carries (report_del_sta_event()). The entry stays in
 * the table until the event's turn (left_event_runs()).
 */
static struct {
	int n, rx_ends, updates;
	struct sta_info *sta[4];
	u32 session[4];
	int active, enqueue, rx_end, locked, linked;
	u16 reason;
	int rx_end_locked, update_locked;
	u32 update_type;
} left;

u8 ap_free_sta_locked(_adapter *padapter, struct sta_info *psta, bool active, u16 reason, bool enqueue, struct ap_sta_rx_end *rx_end)
{
	if (left.n < 4) {
		left.sta[left.n] = psta;
		left.session[left.n] = psta->session;
	}
	left.n++;
	left.active = active;
	left.enqueue = enqueue;
	left.reason = reason;
	left.rx_end = rx_end != NULL;
	/* the caller holds the association list's lock, and took the entry off the list in that hold */
	left.locked = sp->asoc_list_lock;
	left.linked = !rtw_is_list_empty(&psta->asoc_list);
	if (rx_end) {
		rx_end->sta = psta;
		rx_end->session = psta->session;
		rx_end->tids = 0;
	}
	psta->state &= ~_FW_LINKED;
	return _TRUE;
}

void ap_free_sta_rx_end(_adapter *padapter, struct ap_sta_rx_end *rx_end)
{
	left.rx_ends++;
	left.rx_end_locked = sp->asoc_list_lock;
}

void associated_clients_update(_adapter *padapter, u8 updated, u32 sta_info_type)
{
	left.updates++;
	left.update_locked = sp->asoc_list_lock;
	left.update_type = sta_info_type;
}

/*
 * A removal without an address ends every station: the handler hands that
 * to the flush of the key table and of the station table. Recorded here.
 */
static struct {
	int cam, sta, enqueue;
	u8 cam_flags;
} flushed;

u8 rtw_flush_all_cam_cmd(_adapter *adapter, u8 flags)
{
	flushed.cam++;
	flushed.cam_flags = flags;
	return _SUCCESS;
}

int rtw_sta_flush(_adapter *padapter, bool enqueue)
{
	flushed.sta++;
	flushed.enqueue = enqueue;
	return 0;
}

#define AUTH_TO 3
#define ASSOC_TO 5
#define EXPIRE_TO 60

/* an AP of a WPA2/WPA3 network, with its broadcast entry */
/* what OnAssocReq() sent and called; what the element parsers of rtw_ap.c answer */
static struct {
	int rsp, rsp_type, deauth, parsed, added, updated;
	/* the scratch entry the last request was loaded into; parser calls that were handed anything else; commits, and the AID of the last */
	struct sta_info *scratch;
	int into_entry, committed;
	u16 commit_aid;
	unsigned short rsp_status, deauth_reason;
	u8 deauth_da[ETH_ALEN];
	u16 sec_status;
	int sec_sets_mfp;
} asoc;

void issue_asocrsp(_adapter *padapter, unsigned short status, struct sta_info *pstat, int pkt_type)
{
	asoc.rsp++;
	asoc.rsp_status = status;
	asoc.rsp_type = pkt_type;
}
int issue_deauth(_adapter *padapter, unsigned char *da, unsigned short reason)
{
	asoc.deauth++;
	asoc.deauth_reason = reason;
	memcpy(asoc.deauth_da, da, ETH_ALEN);
	return _SUCCESS;
}
void report_add_sta_event(_adapter *padapter, unsigned char *MacAddr) { asoc.added++; }
void bss_cap_update_on_sta_join(_adapter *padapter, struct sta_info *psta) { }
/*
 * What another context does to the station while OnAssocReq() is between its
 * step on the association list and the restart of the entry's session: run
 * once, by the next sta_info_update().
 */
static void (*assoc_hook)(void);

/*
 * update_sta_info_apmode(), as far as the entry's state goes: the second mark
 * of an association, and its session, which the module's own restart moves.
 */
void sta_info_update(_adapter *padapter, struct sta_info *psta)
{
	void (*hook)(void) = assoc_hook;

	assoc_hook = NULL;
	if (hook)
		hook();
	asoc.updated++;
	psta->state |= _FW_LINKED;
	rtw_sta_session_restart(padapter, psta, true);
}
u16 rtw_ap_linking_test_force_asoc_fail(void) { return 0; }
/* the module's allocations that are not freed yet */
static long live;

/*
 * What happens to the station while a caller of rtw_zmalloc() is between its
 * lookup and its store: run once, by the next allocation. The allocation is
 * where rtw_sae_preprocess() is with the entry in hand and no lock held.
 */
static void (*alloc_hook)(void);

void *rtw_zmalloc(u32 sz)
{
	void *p = calloc(1, sz);
	void (*hook)(void) = alloc_hook;

	if (p)
		live++;
	alloc_hook = NULL;
	if (hook)
		hook();
	return p;
}

void rtw_mfree(void *pbuf, u32 sz)
{
	if (pbuf)
		live--;
	free(pbuf);
}

ParseRes rtw_ieee802_11_parse_elems(u8 *start, uint len, struct rtw_ieee802_11_elems *elems, int show_errors)
{
	WLAN_BSSID_EX *n = &ad.mlmeextpriv.mlmext_info.network;

	memset(elems, 0, sizeof(*elems));
	elems->ssid = n->Ssid.Ssid;
	elems->ssid_len = n->Ssid.SsidLength;
	return ParseOK;
}

/* the parsers write the request's elements into the entry they are handed, as rtw_ap.c's do */
static void parser(const struct sta_info *sta)
{
	asoc.parsed++;
	if (sta != asoc.scratch)
		asoc.into_entry++;
}
void rtw_ap_parse_sta_capability(_adapter *adapter, struct sta_info *sta, u8 *cap)
{
	parser(sta);
	sta->capability = RTW_GET_LE16(cap);
}
u16 rtw_ap_parse_sta_supported_rates(_adapter *adapter, struct sta_info *sta, u8 *tlv_ies, u16 tlv_ies_len)
{
	parser(sta);
	return _STATS_SUCCESSFUL_;
}
u16 rtw_ap_parse_sta_security_ie(_adapter *adapter, struct sta_info *sta, struct rtw_ieee802_11_elems *elems)
{
	parser(sta);
	sta->wpa_pairwise_cipher = 0;
	sta->wpa2_pairwise_cipher = 0;
	if (asoc.sec_sets_mfp)
		sta->flags |= WLAN_STA_MFP;
	return asoc.sec_status;
}
void rtw_ap_parse_sta_wmm_ie(_adapter *adapter, struct sta_info *sta, u8 *tlv_ies, u16 tlv_ies_len) { parser(sta); }
void rtw_ap_parse_sta_ht_ie(_adapter *adapter, struct sta_info *sta, struct rtw_ieee802_11_elems *elems) { parser(sta); }
void rtw_ap_parse_sta_vht_ie(_adapter *adapter, struct sta_info *sta, struct rtw_ieee802_11_elems *elems) { parser(sta); }

/*
 * The scratch entry a request is parsed into, and the one step in which the
 * station's own entry takes it, as rtw_ap.c's do: over the members the
 * parsers of this file write (tools/assoc-req-test runs the real ones).
 */
static void assoc_req_sta_copy(struct sta_info *dst, const struct sta_info *src)
{
	dst->capability = src->capability;
	dst->flags = src->flags;
	dst->wpa_pairwise_cipher = src->wpa_pairwise_cipher;
	dst->wpa2_pairwise_cipher = src->wpa2_pairwise_cipher;
}
struct sta_info *rtw_ap_assoc_req_sta_load(_adapter *adapter, const struct sta_info *sta)
{
	/* the interface's own: no memory is asked for it */
	static struct sta_info scratch;
	struct sta_info *req = &scratch;

	asoc.scratch = req;
	memset(req, 0, sizeof(*req));
	memcpy(req->cmn.mac_addr, sta->cmn.mac_addr, ETH_ALEN);
	req->cmn.aid = sta->cmn.aid;
	assoc_req_sta_copy(req, sta);
	return req;
}
void rtw_ap_assoc_req_sta_commit(struct sta_info *sta, const struct sta_info *req)
{
	asoc.committed++;
	asoc.commit_aid = sta->cmn.aid;
	assoc_req_sta_copy(sta, req);
}

u16 rtw_aid_alloc(_adapter *adapter, struct sta_info *sta)
{
	int i;

	for (i = 0; i < sp->max_aid; i++)
		if (!sp->sta_aid[i]) {
			sp->sta_aid[i] = sta;
			sta->cmn.aid = i + 1;
			return 1;
		}
	return 0;
}

/*
 * The rest of an external authentication: what
 * rtw_cfg80211_external_auth_status() calls besides the table and the
 * verdict — the power and management-frame-transmit steps of the send, the
 * PMKID store, and what the join side stores. Recorders; a case reads what
 * they saw.
 */
static struct {
	int ps_deny, ps_deny_cancel, scan_deny, scan_abort;
	int tx, pmksa, assoc_when_done, fail_when_done;
	u8 tx_ret;
	u32 tx_len;
	u8 tx_frame[128];
	u8 tx_ch, no_cck, flags;
	int wait_ack;
	u8 pmksa_bssid[ETH_ALEN], pmksa_pmkid[PMKID_LEN];
	u16 fail_status;
} ext;

u8 shim_pwr_wakeup_ret = _SUCCESS;

void rtw_ps_deny(_adapter *padapter, int reason) { ext.ps_deny++; }
void rtw_ps_deny_cancel(_adapter *padapter, int reason) { ext.ps_deny_cancel++; }
void rtw_mi_set_scan_deny(_adapter *adapter, u32 ms) { ext.scan_deny++; }
void rtw_mi_scan_abort(_adapter *adapter, bool bwait) { ext.scan_abort++; }
u8 rtw_mgnt_tx_cmd(_adapter *adapter, u8 tx_ch, u8 no_cck, const u8 *buf, size_t len, int wait_ack, u8 flags, u8 *outcome)
{
	ext.tx++;
	ext.tx_ch = tx_ch;
	ext.no_cck = no_cck;
	ext.wait_ack = wait_ack;
	ext.flags = flags;
	ext.tx_len = len <= sizeof(ext.tx_frame) ? len : sizeof(ext.tx_frame);
	memcpy(ext.tx_frame, buf, ext.tx_len);
	return ext.tx_ret;
}
void _rtw_set_pmksa(struct net_device *ndev, u8 *bssid, u8 *pmkid)
{
	ext.pmksa++;
	memcpy(ext.pmksa_bssid, bssid, ETH_ALEN);
	memcpy(ext.pmksa_pmkid, pmkid, PMKID_LEN);
}
void rtw_cfg80211_sae_assoc_when_done(_adapter *padapter) { ext.assoc_when_done++; }
void rtw_cfg80211_sae_fail_when_done(_adapter *padapter, u16 status) { ext.fail_when_done++; ext.fail_status = status; }

static void world(void)
{
	int i;

	/* what a case left held, so that the next one starts from none */
	for (i = 0; i < POOL; i++) {
		free(pool[i].pauth_frame);
		free(pool[i].passoc_req);
	}
	live = 0;
	memset(&ad, 0, sizeof(ad));
	memset(pool, 0, sizeof(pool));
	memset(&asoc, 0, sizeof(asoc));
	memcpy(ad.mlmeextpriv.mlmext_info.network.Ssid.Ssid, "bss", 3);
	ad.mlmeextpriv.mlmext_info.network.Ssid.SsidLength = 3;
	memset(&out, 0, sizeof(out));
	memset(&ext, 0, sizeof(ext));
	ext.tx_ret = _SUCCESS;
	shim_pwr_wakeup_ret = _SUCCESS;
	enter_hook = NULL;
	enter_hook_at = NULL;
	shim_verdict_n = 0;
	{
		static struct net_device ndev_world = { &ad };

		ad.pnetdev = &ndev_world;
	}
	ad.rtw_wdev = &wdev_world;
	sp->padapter = &ad;
	shim_cmd_requests = 0;
	memset(&dvobj_world, 0, sizeof(dvobj_world));
	dvobj_world.padapters[0] = &ad;
	dvobj_world.iface_nums = 1;
	dvobj_world.sta_tables = BIT(0);
	ad.dvobj = &dvobj_world;
	_rtw_init_listhead(&sp->sta_retired);
	_rtw_init_listhead(&sp->sta_ripe);
	sp->sta_reap_work.func = rtw_sta_reap_work;
	for (i = 0; i < NUM_STA; i++)
		_rtw_init_listhead(&sp->sta_hash[i]);
	_rtw_init_listhead(&sp->free_sta_queue.queue);
	_rtw_init_listhead(&sp->asoc_list);
	_rtw_init_listhead(&sp->auth_list);
	_rtw_init_listhead(&ad.recvpriv.free_recv_queue.queue);
	for (i = 0; i < POOL; i++)
		rtw_list_insert_tail(&pool[i].list, &sp->free_sta_queue.queue);
	sp->auth_to = AUTH_TO;
	sp->assoc_to = ASSOC_TO;
	sp->expire_to = EXPIRE_TO;
	sp->max_aid = MAX_AID;
	memset(&tim, 0, sizeof(tim));
	ad.securitypriv.dot11AuthAlgrthm = dot11AuthAlgrthm_8021X;
	ad.securitypriv.dot11PrivacyAlgrthm = _AES_;
	ad.mlmeextpriv.mlmext_info.state = WIFI_FW_AP_STATE;
	ad.mlmepriv.fw_state = WIFI_ASOC_STATE | WIFI_AP_STATE;
	memcpy(ad.mac_addr, AP, ETH_ALEN);
	memcpy(ad.mlmepriv.bssid, AP, ETH_ALEN);
	memset(&rxd, 0, sizeof(rxd));
	shim_lock_errors = 0;
	memset(&left, 0, sizeof(left));
	shim_now = 100;
	CHECK(rtw_alloc_stainfo(sp, BCAST) != NULL, "broadcast entry");
}

/* a station as OnAssocReq() and the key install leave it */
static struct sta_info *associated(const u8 *mac, int mfp, int keyed)
{
	struct sta_info *s = rtw_alloc_stainfo(sp, mac);

	if (!s)
		return NULL;
	s->state = WIFI_FW_ASSOC_SUCCESS | _FW_LINKED;
	s->flags = mfp ? WLAN_STA_MFP : 0;
	s->bpairwise_key_installed = keyed ? _TRUE : _FALSE;
	s->expire_to = EXPIRE_TO;
	s->authalg = 0;
	s->auth_seq = 0;
	rtw_list_insert_tail(&s->asoc_list, &sp->asoc_list);
	sp->asoc_list_cnt++;
	return s;
}

static int on_list(_list *head, struct sta_info *s, size_t off)
{
	_list *p;
	int n = 0;

	for (p = head->next; p != head && n <= POOL; p = p->next, n++)
		if ((char *)p - off == (char *)s)
			return 1;
	return 0;
}
#define ON_ASOC(s) on_list(&sp->asoc_list, (s), offsetof(struct sta_info, asoc_list))
#define ON_AUTH(s) on_list(&sp->auth_list, (s), offsetof(struct sta_info, auth_list))

/* a list walks back to its head, through as many entries as its count says, each in the table */
static void list_ok(_list *head, int cnt, size_t off, const char *what, const char *at)
{
	_list *p;
	int n = 0;

	for (p = head->next; p != head && n <= POOL; p = p->next, n++) {
		struct sta_info *s = (struct sta_info *)((char *)p - off);

		CHECK(p->next->prev == p, "%s: %s: a node whose neighbor does not point back at it", at, what);
		CHECK(rtw_get_stainfo(sp, s->cmn.mac_addr) == s, "%s: %s holds an entry that is not in the table", at, what);
	}
	CHECK(p == head, "%s: %s does not walk back to its head", at, what);
	CHECK(n == cnt, "%s: %s holds %d entries, counted %d", at, what, n, cnt);
}

static void table_ok(const char *at)
{
	list_ok(&sp->asoc_list, sp->asoc_list_cnt, offsetof(struct sta_info, asoc_list), "the association list", at);
	list_ok(&sp->auth_list, sp->auth_list_cnt, offsetof(struct sta_info, auth_list), "the authentication list", at);
	CHECK(shim_lock_errors == 0, "%s: a lock taken twice or let go untaken", at);
}

/* set: the frames a case sends come inside the grace period of the frees before them (no second half after them) */
static int reap_held;

/* an Authentication frame to the AP: no IV, algorithm and sequence, status 0 */
static unsigned int rx_auth(const u8 *ta, u16 alg, u16 seq)
{
	u8 f[30] = { 0xb0, 0x00, 0x00, 0x00 };
	union recv_frame rf;
	unsigned int r;
	u8 *b;

	memcpy(f + 4, AP, ETH_ALEN);
	memcpy(f + 10, ta, ETH_ALEN);
	memcpy(f + 16, AP, ETH_ALEN);
	f[24] = alg & 0xff;
	f[25] = alg >> 8;
	f[26] = seq & 0xff;
	f[27] = seq >> 8;
	b = malloc(sizeof(f));
	memcpy(b, f, sizeof(f));
	memset(&rf, 0, sizeof(rf));
	rf.u.hdr.rx_data = b;
	rf.u.hdr.len = sizeof(f);
	r = OnAuth(&ad, &rf);
	free(b);
	if (!reap_held)
		shim_reap();
	return r;
}

/*
 * The answer to a shared-key challenge, sequence 3: under WEP, and it
 * decrypts; the challenge behind the IV and the fixed fields, before the ICV.
 */
static unsigned int rx_auth_answer(const u8 *ta, const u8 *chg)
{
	u8 f[24 + 4 + 6 + 2 + 128 + 4] = { 0xb0, 0x40, 0x00, 0x00 };
	union recv_frame rf;
	unsigned int r;
	u8 *b;

	memcpy(f + 4, AP, ETH_ALEN);
	memcpy(f + 10, ta, ETH_ALEN);
	memcpy(f + 16, AP, ETH_ALEN);
	f[28] = 1;
	f[30] = 3;
	f[34] = 16;
	f[35] = 128;
	memcpy(f + 36, chg, 128);
	b = malloc(sizeof(f));
	memcpy(b, f, sizeof(f));
	memset(&rf, 0, sizeof(rf));
	rf.u.hdr.rx_data = b;
	rf.u.hdr.len = sizeof(f);
	wep_ok = 1;
	r = OnAuth(&ad, &rf);
	wep_ok = 0;
	free(b);
	shim_reap();
	return r;
}

/* an SA Query request to the AP: category 8, action 0, its identifier */
static void rx_sa_query_req(const u8 *ta, u16 tid)
{
	u8 f[28] = { 0xd0, 0x00, 0x00, 0x00 };
	union recv_frame rf;
	u8 *b;

	memcpy(f + 4, AP, ETH_ALEN);
	memcpy(f + 10, ta, ETH_ALEN);
	memcpy(f + 16, AP, ETH_ALEN);
	f[24] = 8;
	f[25] = 0;
	f[26] = tid & 0xff;
	f[27] = tid >> 8;
	b = malloc(sizeof(f));
	memcpy(b, f, sizeof(f));
	memset(&rf, 0, sizeof(rf));
	rf.u.hdr.rx_data = b;
	rf.u.hdr.len = sizeof(f);
	OnAction_sa_query(&ad, &rf);
	free(b);
	shim_reap();
}

/* a (re)association request to the AP: capability, listen interval (and the current AP), the SSID */
static void rx_assoc(const u8 *ta, int reassoc)
{
	u8 f[24 + 10 + 5] = { 0 };
	int off = reassoc ? 10 : 4;
	union recv_frame rf;
	u8 *b;

	f[0] = reassoc ? WIFI_REASSOCREQ : WIFI_ASSOCREQ;
	memcpy(f + 4, AP, ETH_ALEN);
	memcpy(f + 10, ta, ETH_ALEN);
	memcpy(f + 16, AP, ETH_ALEN);
	f[24] = 0x11;
	f[24 + off] = 0;
	f[24 + off + 1] = 3;
	memcpy(f + 24 + off + 2, "bss", 3);
	b = malloc(24 + off + 5);
	memcpy(b, f, 24 + off + 5);
	memset(&rf, 0, sizeof(rf));
	rf.u.hdr.rx_data = b;
	rf.u.hdr.len = 24 + off + 5;
	OnAssocReq(&ad, &rf);
	free(b);
	shim_reap();
}

/* the expiry walk of the authentication list, run n times (expire_timeout_chk() runs it every 2 s) */
static void expire_auth(int n)
{
	while (n-- > 0)
		expire_auth_list(&ad);
	shim_reap();
}

/* hostapd's SAE Confirm to a station, handed over to be sent: the module holds it (2) until the external authentication ends */
static int hold_sae_confirm(const u8 *ra)
{
	u8 f[24 + 6 + 2 + 32] = { 0xb0, 0x00, 0x00, 0x00 };

	memcpy(f + 4, ra, ETH_ALEN);
	memcpy(f + 10, AP, ETH_ALEN);
	memcpy(f + 16, AP, ETH_ALEN);
	f[24] = WLAN_AUTH_SAE;
	f[26] = 2;
	return rtw_sae_preprocess(&ad, f, sizeof(f), _TRUE, 0x5eed);
}

/* the status of an external authentication, as nl80211 hands it up */
static void ext_auth_status(const u8 *bssid, u16 status)
{
	struct rtw_external_auth_params p;
	struct net_device ndev = { &ad };

	memset(&p, 0, sizeof(p));
	p.action = EXTERNAL_AUTH_START;
	memcpy(p.bssid, bssid, ETH_ALEN);
	p.ssid.ssid_len = 3;
	memcpy(p.ssid.ssid, "bss", 3);
	p.key_mgmt_suite = 0x000fac6;
	p.status = status;
	rtw_cfg80211_external_auth_status(NULL, &ndev, &p);
}

/* the same status through the private command: the fields as bytes, with a PMKID */
static void ext_auth_status_cmd(const u8 *bssid, u16 status)
{
	u8 c[RTW_EXT_AUTH_STATUS_CMD_LEN] = { 0 };

	c[3] = EXTERNAL_AUTH_START;
	memcpy(c + 4, bssid, ETH_ALEN);
	memcpy(c + 10, "bss", 3);
	c[49] = 3;					/* the SSID's length, big endian at 42 */
	c[59] = 0x0f; c[60] = 0xac; c[61] = 0x06;	/* the SAE suite, big endian at 58 */
	c[62] = status >> 8;
	c[63] = status & 0xff;
	memset(c + 64, 0xa5, PMKID_LEN);
	rtw_set_external_auth_status(&ad, c, sizeof(c));
}

struct snap {
	u32 state;
	int expire_to, authalg;
	unsigned int auth_seq;
	int asoc, auth;
};

static struct snap snap(struct sta_info *s)
{
	struct snap n = { s->state, s->expire_to, s->authalg, s->auth_seq, ON_ASOC(s), ON_AUTH(s) };

	return n;
}

static int same(struct snap a, struct snap b)
{
	return a.state == b.state && a.expire_to == b.expire_to && a.authalg == b.authalg
	       && a.auth_seq == b.auth_seq && a.asoc == b.asoc && a.auth == b.auth;
}

/*
 * Review C3-3, the PoC: one unprotected Authentication frame, open system,
 * sequence 2, in the name of an associated station with management frame
 * protection and its pairwise key. The entry stays, as it was, on the
 * association list; the refusal goes out, from no entry of the table; the
 * SA Query asks the station. Then two stations authenticate, so that the
 * pool hands every free entry out again: the lists must still walk.
 */
static void test_pmf_forged_seq2(void)
{
	struct sta_info *a;
	struct snap before;

	world();
	a = associated(STA_A, 1, 1);
	before = snap(a);
	rx_auth(STA_A, 0, 2);
	CHECK(rtw_get_stainfo(sp, STA_A) == a, "PMF station: freed by a forged authentication frame");
	CHECK(same(before, snap(a)), "PMF station: entry changed by a forged authentication frame");
	CHECK(sp->asoc_list_cnt == 1, "PMF station: association count %d", sp->asoc_list_cnt);
	CHECK(out.auth == 1 && out.auth_status == _STATS_OUT_OF_AUTH_SEQ_ && !memcmp(out.auth_ra, STA_A, ETH_ALEN),
	      "PMF station: refusal %d status %u", out.auth, out.auth_status);
	CHECK(out.auth_sta != a, "PMF station: the refusal went out from the station's own entry");
	CHECK(out.sa_query_start == 1 && out.sa_query_sta == a, "PMF station: no SA Query (%d)", out.sa_query_start);
	table_ok("PMF station, forged sequence 2");

	rx_auth(STA_B, 0, 1);
	rx_auth(STA_C, 0, 1);
	CHECK(rtw_get_stainfo(sp, STA_B) && rtw_get_stainfo(sp, STA_C), "new stations not taken");
	table_ok("PMF station, forged sequence 2, two stations after it");
}

/* the first frame of an exchange: answered, nothing of the entry changes, the SA Query asks */
static void test_pmf_seq1(void)
{
	struct sta_info *a;
	struct snap before;

	world();
	a = associated(STA_A, 1, 1);
	before = snap(a);
	rx_auth(STA_A, 0, 1);
	expire_auth(AUTH_TO + ASSOC_TO + 1);
	CHECK(rtw_get_stainfo(sp, STA_A) == a, "PMF station: freed by sequence 1");
	CHECK(same(before, snap(a)), "PMF station: entry changed by sequence 1 (expire_to %d, was %d; state %x, was %x)",
	      a->expire_to, before.expire_to, a->state, before.state);
	CHECK(out.auth == 1 && out.auth_status == _STATS_SUCCESSFUL_, "PMF station: sequence 1 answered %d status %u",
	      out.auth, out.auth_status);
	CHECK(out.sa_query_start == 1 && out.sa_query_sta == a, "PMF station: sequence 1 started no SA Query");
	table_ok("PMF station, sequence 1");
}

/* an algorithm the network does not take, and SAE handed up: the entry stays as it was */
static void test_pmf_alg_and_sae(void)
{
	struct sta_info *a;
	struct snap before;

	world();
	a = associated(STA_A, 1, 1);
	before = snap(a);
	rx_auth(STA_A, 1, 1);
	CHECK(rtw_get_stainfo(sp, STA_A) == a && same(before, snap(a)), "PMF station: changed by a shared key frame");
	CHECK(out.auth == 1 && out.auth_status == _STATS_NO_SUPP_ALG_, "PMF station: shared key answered %u", out.auth_status);

	ad.wdev_data.report_mgmt = 1u << (IEEE80211_STYPE_AUTH >> 4);
	rx_auth(STA_A, WLAN_AUTH_SAE, 1);
	CHECK(out.mframe_up == 1, "PMF station: SAE commit not handed up");
	CHECK(rtw_get_stainfo(sp, STA_A) == a && same(before, snap(a)),
	      "PMF station: changed by an SAE frame (expire_to %d, was %d; algorithm %d)", a->expire_to, before.expire_to, a->authalg);
	rx_auth(STA_A, WLAN_AUTH_SAE, 2);
	CHECK(out.mframe_up == 2 && rtw_get_stainfo(sp, STA_A) == a && same(before, snap(a)), "PMF station: SAE confirm");
	table_ok("PMF station, other algorithms");
}

/*
 * A station without management frame protection. An Authentication frame
 * does not end its association, whatever the frame: one out of sequence is
 * refused, the first frame of an exchange is answered, and the entry stays
 * on the association list with its state, its timeout and its algorithm.
 * Neither a refused frame after it nor the expiry of the authentication
 * list frees it (both did, with rtw_free_stainfo() alone, so neither hostapd
 * nor the key table heard of it). A station that restarted associates
 * again: the request of an associated station is taken.
 */
static void test_open_station(void)
{
	struct sta_info *b;
	struct snap before;

	world();
	b = associated(STA_B, 0, 0);
	rtw_aid_alloc(&ad, b);
	before = snap(b);
	rx_auth(STA_B, 0, 2);
	CHECK(rtw_get_stainfo(sp, STA_B) == b && same(before, snap(b)), "station: association ended by a frame out of sequence");
	CHECK(out.auth == 1 && out.auth_status == _STATS_OUT_OF_AUTH_SEQ_ && out.auth_sta != b, "station: refusal");
	CHECK(out.sa_query_start == 0, "station without PMF: SA Query");
	table_ok("station, sequence 2");

	rx_auth(STA_B, 0, 1);
	CHECK(rtw_get_stainfo(sp, STA_B) == b && same(before, snap(b)) && sp->asoc_list_cnt == 1 && sp->auth_list_cnt == 0,
	      "station: sequence 1 changed the association (state %x, expire %d, association list %d, authentication list %d)",
	      b->state, b->expire_to, ON_ASOC(b), ON_AUTH(b));
	CHECK(out.auth == 2 && out.auth_status == _STATS_SUCCESSFUL_ && !memcmp(out.auth_ra, STA_B, ETH_ALEN)
	      && out.auth_alg == 0 && out.auth_seq == 2 && !out.auth_challenge,
	      "station: sequence 1 answered (algorithm %d, sequence %u)", out.auth_alg, out.auth_seq);
	table_ok("station, sequence 1");

	rx_auth(STA_B, 0, 2);
	CHECK(rtw_get_stainfo(sp, STA_B) == b && same(before, snap(b)),
	      "station: a frame out of sequence after sequence 1 ended the association");
	CHECK(out.auth == 3 && out.auth_status == _STATS_OUT_OF_AUTH_SEQ_ && out.auth_sta != b, "station: second refusal");
	rx_auth(STA_B, 0, 1);
	expire_auth(AUTH_TO + ASSOC_TO + 1);
	CHECK(rtw_get_stainfo(sp, STA_B) == b && same(before, snap(b)),
	      "station: the expiry of the authentication list ended the association");
	table_ok("station, sequences 1 and 2, the expiry");

	rx_assoc(STA_B, 1);
	CHECK(asoc.rsp == 1 && asoc.rsp_status == _STATS_SUCCESSFUL_ && asoc.added == 1 && rtw_get_stainfo(sp, STA_B) == b
	      && ON_ASOC(b) && (b->state & WIFI_FW_ASSOC_SUCCESS),
	      "station: reassociation after its authentication not taken (status %u, deauth %d)", asoc.rsp_status, asoc.deauth);
	table_ok("station, reassociation");
}

/*
 * Shared key, a station that is associated: its exchange is answered and
 * runs to the challenge (its sequence number stays 2 after the first frame;
 * it went back to 0 for any associated entry, so the answer was refused as
 * out of sequence), and a first frame starts a new exchange over one left
 * half done. The association stays, the expiry included. A station that is
 * not associated starts over as well and expires as before.
 */
static void test_shared_key(void)
{
	struct sta_info *b, *c;
	struct snap before;

	world();
	ad.securitypriv.dot11AuthAlgrthm = dot11AuthAlgrthm_Shared;
	ad.securitypriv.dot11PrivacyAlgrthm = _WEP40_;
	b = associated(STA_B, 0, 0);
	before = snap(b);
	/* an answer to no challenge: out of sequence */
	rx_auth(STA_B, 1, 3);
	CHECK(out.auth == 1 && out.auth_status == _STATS_OUT_OF_AUTH_SEQ_ && same(before, snap(b)),
	      "associated station, shared key sequence 3 first: answered %u", out.auth_status);
	memset(&out, 0, sizeof(out));
	rx_auth(STA_B, 1, 1);
	CHECK(out.auth == 1 && out.auth_status == _STATS_SUCCESSFUL_ && !memcmp(out.auth_ra, STA_B, ETH_ALEN),
	      "associated station, shared key sequence 1: answered %d status %u", out.auth, out.auth_status);
	CHECK(b->auth_seq == 2 && ON_ASOC(b) && !ON_AUTH(b) && b->state == before.state && b->expire_to == before.expire_to,
	      "associated station, shared key sequence 1: sequence %u, state %x, expire %d", b->auth_seq, b->state, b->expire_to);
	rx_auth(STA_B, 1, 1);
	CHECK(out.auth == 2 && out.auth_status == _STATS_SUCCESSFUL_ && b->auth_seq == 2,
	      "associated station, shared key: a new sequence 1 refused (%u)", out.auth_status);
	/* not under WEP: the challenge is not answered, and that is what refuses it */
	rx_auth(STA_B, 1, 3);
	CHECK(out.auth == 3 && out.auth_status == _STATS_CHALLENGE_FAIL_,
	      "associated station, shared key sequence 3: refused with %u, not for its challenge", out.auth_status);
	expire_auth(AUTH_TO + ASSOC_TO + 1);
	CHECK(rtw_get_stainfo(sp, STA_B) == b && ON_ASOC(b) && b->state == before.state && b->expire_to == before.expire_to,
	      "associated station, shared key: association ended");
	table_ok("associated station, shared key");

	rx_auth(STA_C, 1, 1);
	c = rtw_get_stainfo(sp, STA_C);
	rx_auth(STA_C, 1, 1);
	CHECK(c && rtw_get_stainfo(sp, STA_C) == c && ON_AUTH(c) && !ON_ASOC(c) && c->auth_seq == 2 && sp->auth_list_cnt == 1
	      && out.auth_status == _STATS_SUCCESSFUL_, "new station, shared key: a second sequence 1 not taken (%u)", out.auth_status);
	expire_auth(AUTH_TO);
	CHECK(rtw_get_stainfo(sp, STA_C) == NULL, "new station, shared key: not expired");
	table_ok("new station, shared key");
}

/*
 * The answer to a station that is kept says what this exchange is: the
 * frame's algorithm, the next sequence number, and the challenge where
 * shared key owes one. The entry holds what its association left: another
 * algorithm (it associated with SAE, or with shared key, and starts over
 * with open system or the other way round) and a state past the
 * authentication, by which no challenge would go out. Answered from the
 * entry, open system was answered in the name of SAE, and shared key never
 * got its challenge, so a station that restarted could not come back until
 * its old association timed out. The entry itself stays as it is.
 */
static void test_answer_names_the_exchange(void)
{
	struct sta_info *a, *b;
	struct snap before;
	u8 chg[128];
	int pmf;

	/* associated with SAE, with and without a protected association; open system starts over */
	for (pmf = 0; pmf < 2; pmf++) {
		world();
		b = associated(STA_B, pmf, pmf);
		b->authalg = WLAN_AUTH_SAE;
		before = snap(b);
		rx_auth(STA_B, 0, 1);
		CHECK(out.auth == 1 && out.auth_status == _STATS_SUCCESSFUL_ && !memcmp(out.auth_ra, STA_B, ETH_ALEN),
		      "SAE station (PMF %d), open system: answered %d status %u", pmf, out.auth, out.auth_status);
		CHECK(out.auth_alg == 0 && out.auth_seq == 2 && !out.auth_challenge,
		      "SAE station (PMF %d), open system: the answer says algorithm %d, sequence %u", pmf, out.auth_alg, out.auth_seq);
		CHECK(rtw_get_stainfo(sp, STA_B) == b && same(before, snap(b)), "SAE station (PMF %d), open system: the entry changed", pmf);
		table_ok("SAE station, open system");
	}

	/* shared key: associated by open system (WEP, both allowed), then as its shared-key association left it */
	world();
	ad.securitypriv.dot11AuthAlgrthm = dot11AuthAlgrthm_Shared;
	ad.securitypriv.dot11PrivacyAlgrthm = _WEP40_;
	b = associated(STA_B, 0, 0);
	a = associated(STA_A, 0, 0);
	a->authalg = 1;
	for (pmf = 0; pmf < 2; pmf++) {
		struct sta_info *s = pmf ? a : b;
		const u8 *mac = pmf ? STA_A : STA_B;

		before = snap(s);
		memset(&out, 0, sizeof(out));
		rx_auth(mac, 1, 1);
		CHECK(out.auth == 1 && out.auth_status == _STATS_SUCCESSFUL_ && !memcmp(out.auth_ra, mac, ETH_ALEN)
		      && out.auth_alg == 1 && out.auth_seq == 2,
		      "associated station %d, shared key sequence 1: the answer says algorithm %d, sequence %u", pmf, out.auth_alg, out.auth_seq);
		CHECK(out.auth_challenge && !memcmp(out.auth_chg, s->chg_txt, sizeof(out.auth_chg)) && out.auth_chg[0] != 0,
		      "associated station %d, shared key sequence 1: the challenge not sent, or not the entry's", pmf);
		CHECK(s->state == before.state && s->expire_to == before.expire_to && s->authalg == before.authalg && ON_ASOC(s),
		      "associated station %d, shared key sequence 1: the entry changed", pmf);
		memcpy(chg, out.auth_chg, sizeof(chg));
		rx_auth_answer(mac, chg);
		CHECK(out.auth == 2 && out.auth_status == _STATS_SUCCESSFUL_ && !memcmp(out.auth_ra, mac, ETH_ALEN)
		      && out.auth_alg == 1 && out.auth_seq == 4 && !out.auth_challenge,
		      "associated station %d, shared key sequence 3: answered status %u, algorithm %d, sequence %u",
		      pmf, out.auth_status, out.auth_alg, out.auth_seq);
		CHECK(rtw_get_stainfo(sp, mac) == s && same(before, snap(s)), "associated station %d, shared key: the entry changed", pmf);
	}
	table_ok("associated stations, shared key to its end");
}

/*
 * The frames an entry holds go with it, on every path that frees it: the
 * SAE Confirm held for hostapd until the external authentication ends
 * (rtw_sae_preprocess()) and the association request kept for hostapd
 * (OnAssocReq()). rtw_free_stainfo() freed neither and the pool's next
 * allocation zeroed both pointers: an SAE exchange that does not finish,
 * from any address, cost the kernel the Confirm. Over rounds that hand
 * every entry of the pool out again, nothing stays allocated, and the
 * Confirm's cookie gets its TX status once, as not sent: hostapd waits on it.
 */
static void test_frames_go_with_the_entry(void)
{
	u8 mac[ETH_ALEN] = { 0x02, 0, 0, 0, 0x01, 0 };
	struct sta_info *s;
	int round;

	world();
	ad.wdev_data.report_mgmt = 1u << (IEEE80211_STYPE_AUTH >> 4);
	for (round = 0; round < 3 * POOL; round++) {
		mac[5] = 0x20 + round;
		rx_auth(mac, WLAN_AUTH_SAE, 1);
		s = rtw_get_stainfo(sp, mac);
		CHECK(s && ON_AUTH(s), "round %d: the SAE commit took no entry", round);
		CHECK(hold_sae_confirm(mac) == 2 && s && s->pauth_frame, "round %d: the Confirm not held", round);
		shim_verdict_n = 0;
		if (round & 1)
			rx_auth(mac, 0, 2);	/* refused, the entry freed (auth_fail) */
		else
			expire_auth(AUTH_TO);
		shim_reap();
		CHECK(rtw_get_stainfo(sp, mac) == NULL, "round %d: the entry not freed", round);
		CHECK(live == 0, "round %d: %ld allocations held after the entry was freed", round, live);
		CHECK(shim_verdict_n == 1 && shim_verdicts[0].cookie == 0x5eed && !shim_verdicts[0].ack,
		      "round %d: the held Confirm's TX status reported %d times", round, shim_verdict_n);
	}
	table_ok("SAE exchanges that do not finish");

	for (round = 0; round < 2 * POOL; round++) {
		mac[5] = 0x60 + round;
		rx_auth(mac, 0, 1);
		rx_assoc(mac, 0);
		s = rtw_get_stainfo(sp, mac);
		CHECK(s && s->passoc_req && ON_ASOC(s), "round %d: the association request not kept", round);
		/* the station's delete event, before its add event took the request (rtw_stadel_event_callback()) */
		rtw_free_stainfo(&ad, s);
		shim_reap();
		CHECK(live == 0, "round %d: %ld allocations held after the associated entry was freed", round, live);
	}
	table_ok("associations freed before their add event");
}

static const u8 *leaving_mac;
static struct sta_info *leaving_entry;

/*
 * The station's entry is freed: a refused frame, the expiry of the
 * authentication list. Its second half runs here too, as if the slot could
 * go back while the holder still has it (the grace period keeps that from
 * happening): the store's own check is what is under test.
 */
static void station_leaves(void)
{
	rtw_free_stainfo(&ad, rtw_get_stainfo(sp, leaving_mac));
	shim_reap();
}

/* the station is gone and back, in the entry the pool hands out next */
static void station_leaves_and_returns(void)
{
	station_leaves();
	rx_auth(leaving_mac, WLAN_AUTH_SAE, 1);
}

/* the station is gone and others came, until one of them has its entry */
static void station_leaves_and_its_entry_is_taken(void)
{
	u8 other[ETH_ALEN] = { 0x02, 0, 0, 0, 0x03, 0 };

	station_leaves();
	for (; other[5] < 2 * POOL && !rtw_sta_session_live(leaving_entry->session); other[5]++) {
		rx_auth(other, WLAN_AUTH_SAE, 1);
		if (!rtw_get_stainfo(sp, other)) {
			/* the pool keeps its last free entry: the first of the others leaves, and this one has the entry */
			u8 first[ETH_ALEN] = { 0x02, 0, 0, 0, 0x03, 0 };

			rtw_free_stainfo(&ad, rtw_get_stainfo(sp, first));
			shim_reap();
			rx_auth(other, WLAN_AUTH_SAE, 1);
		}
	}
}

/*
 * The entry the Confirm was looked up for is freed before the Confirm is
 * stored (the free ran between the lookup and the store). The free took out
 * what the entry held at that time, so a Confirm stored after it would stay
 * in an entry of the free list until the pool zeroes the pointer: one frame
 * lost per hit, and a cookie hostapd never hears of again. Nor is it another
 * exchange's to send: a station that came back holds a new session, in this
 * entry or in another. The Confirm is not held; its TX status says not sent,
 * once.
 */
static void test_confirm_for_a_station_that_left(void)
{
	u8 mac[ETH_ALEN] = { 0x02, 0, 0, 0, 0x02, 0 };
	struct sta_info *s, *t;
	int round, i, held;

	world();
	ad.wdev_data.report_mgmt = 1u << (IEEE80211_STYPE_AUTH >> 4);
	leaving_mac = mac;
	for (round = 0; round < 3 * POOL; round++) {
		mac[5] = 0x20 + round;
		rx_auth(mac, WLAN_AUTH_SAE, 1);
		s = rtw_get_stainfo(sp, mac);
		CHECK(s && ON_AUTH(s), "round %d: the SAE commit took no entry", round);
		shim_verdict_n = 0;
		leaving_entry = s;
		alloc_hook = round % 3 == 2 ? station_leaves_and_its_entry_is_taken : (round & 1) ? station_leaves_and_returns : station_leaves;
		CHECK(hold_sae_confirm(mac) == 2, "round %d: the Confirm of a station that left not taken", round);
		CHECK(alloc_hook == NULL, "round %d: the station did not leave between the lookup and the store", round);
		if (round % 3 == 2) {
			u8 other[ETH_ALEN] = { 0x02, 0, 0, 0, 0x03, 0 };

			CHECK(s && rtw_sta_session_live(s->session) && memcmp(s->cmn.mac_addr, mac, ETH_ALEN),
			      "round %d: the entry is not another station's", round);
			CHECK(s && !s->pauth_frame, "round %d: the Confirm held in another station's entry", round);
			for (; other[5] < 2 * POOL; other[5]++)
				rtw_free_stainfo(&ad, rtw_get_stainfo(sp, other));
			shim_reap();
		}
		for (i = 0, held = 0; i < POOL; i++)
			held += pool[i].pauth_frame != NULL;
		CHECK(held == 0, "round %d: a Confirm held for a session that ended, in %d entries", round, held);
		CHECK(live == 0, "round %d: %ld allocations held for a station that left", round, live);
		CHECK(shim_verdict_n == 1 && shim_verdicts[0].cookie == 0x5eed && !shim_verdicts[0].ack,
		      "round %d: the Confirm's TX status reported %d times", round, shim_verdict_n);
		t = rtw_get_stainfo(sp, mac);
		CHECK((t != NULL) == (round % 3 != 2 && (round & 1)), "round %d: the station's entry", round);
		if (t) {
			/* the exchange that began since holds its own Confirm, and the free reports it */
			CHECK(hold_sae_confirm(mac) == 2 && t->pauth_frame && t->auth_cookie == 0x5eed,
			      "round %d: the next exchange's Confirm not held", round);
			shim_verdict_n = 0;
			rtw_free_stainfo(&ad, t);
			shim_reap();
			CHECK(live == 0 && shim_verdict_n == 1, "round %d: the next exchange's Confirm not reported with its entry", round);
		}
	}
	table_ok("Confirms for stations that left");
	CHECK(shim_lock_errors == 0, "%d lock errors", shim_lock_errors);
}

/* the station leaves, others come until one of them has its entry, and that
   station's exchange holds a Confirm in it */
static void station_leaves_and_another_holds_in_its_entry(void)
{
	u8 other[ETH_ALEN] = { 0x02, 0, 0, 0, 0x03, 0 };

	station_leaves();
	for (; other[5] < 2 * POOL && !rtw_sta_session_live(leaving_entry->session); other[5]++) {
		rx_auth(other, WLAN_AUTH_SAE, 1);
		if (!rtw_get_stainfo(sp, other)) {
			/* the pool keeps its last free entry: the first of the others leaves, and this one has the entry */
			u8 first[ETH_ALEN] = { 0x02, 0, 0, 0, 0x03, 0 };

			rtw_free_stainfo(&ad, rtw_get_stainfo(sp, first));
			shim_reap();
			rx_auth(other, WLAN_AUTH_SAE, 1);
		}
	}
	if (rtw_sta_session_live(leaving_entry->session))
		hold_sae_confirm(leaving_entry->cmn.mac_addr);
}

/*
 * The status of an external authentication, on an AP. The answer moves the
 * entry it answers and releases the Confirm that exchange holds: the held
 * frame is the token of the exchange, so a status with none held changes
 * nothing, and a failure releases the held frame with a negative TX status
 * instead of holding it until the entry ends — hostapd waits on that
 * verdict, and nothing but the entry's free took it out.
 */
static void test_ext_auth_status_ap(void)
{
	u8 none[ETH_ALEN] = { 0x02, 0, 0, 0, 0x09, 0 };
	u8 mac[ETH_ALEN] = { 0x02, 0, 0, 0, 0x05, 0x11 };
	struct sta_info *s;
	struct snap before;

	world();
	ad.wdev_data.report_mgmt = 1u << (IEEE80211_STYPE_AUTH >> 4);
	ad.mlmeextpriv.cur_channel = 36;
	memcpy(ad.mlmeextpriv.mlmext_info.network.MacAddress, AP, ETH_ALEN);

	/* no entry for the address: nothing happens at all */
	ext_auth_status(none, WLAN_STATUS_SUCCESS);
	CHECK(ext.tx == 0 && shim_verdict_n == 0 && ext.pmksa == 0 && ext.assoc_when_done == 0,
	      "a status for an unknown address moved something");

	/* success with its Confirm held: the entry is authenticated, its frame goes
	   out once, its TX status comes back positive */
	rx_auth(mac, WLAN_AUTH_SAE, 1);
	s = rtw_get_stainfo(sp, mac);
	CHECK(s && hold_sae_confirm(mac) == 2 && s->pauth_frame, "the Confirm not held");
	shim_verdict_n = 0;
	ext_auth_status(mac, WLAN_STATUS_SUCCESS);
	CHECK(s->state & WIFI_FW_AUTH_SUCCESS, "success did not authenticate the entry");
	CHECK(!(s->state & WIFI_FW_AUTH_NULL), "success left the entry in AUTH_NULL");
	CHECK(s->authalg == WLAN_AUTH_SAE, "success did not name SAE on the entry");
	CHECK(s->expire_to == ASSOC_TO, "success did not give the entry its association timeout");
	CHECK(s->pauth_frame == NULL && s->auth_len == 0, "success kept the Confirm");
	CHECK(ext.tx == 1 && ext.tx_ch == 36 && ext.no_cck == 1 && ext.wait_ack == 0 && ext.flags == RTW_CMDF_DIRECTLY,
	      "the Confirm not sent once, as a management frame on the operating channel");
	CHECK(ext.ps_deny == 1 && ext.ps_deny_cancel == 1 && ext.scan_deny == 1 && ext.scan_abort == 1,
	      "the power and scan steps around the send");
	CHECK(shim_verdict_n == 1 && shim_verdicts[0].cookie == 0x5eed && shim_verdicts[0].ack,
	      "the Confirm's TX status not reported positive once");
	CHECK(ext.pmksa == 0, "nl80211 sent no PMKID and one was stored");
	CHECK(live == 0, "%ld allocations held after the Confirm was sent", live);
	ext_auth_status(mac, WLAN_STATUS_SUCCESS);
	CHECK(ext.tx == 1 && shim_verdict_n == 1, "a second success without a token sent again");

	/* failure: the held Confirm goes with a negative verdict, the entry does not move;
	   the command's route carries a PMKID, and a failure stores none of it */
	mac[5] = 0x12;
	rx_auth(mac, WLAN_AUTH_SAE, 1);
	s = rtw_get_stainfo(sp, mac);
	CHECK(hold_sae_confirm(mac) == 2, "the Confirm of the failing exchange not held");
	before = snap(s);
	shim_verdict_n = 0;
	ext.tx = ext.pmksa = 0;
	ext_auth_status_cmd(mac, WLAN_STATUS_UNSPECIFIED_FAILURE);
	CHECK(same(before, snap(s)), "a failure moved the entry");
	CHECK(s->pauth_frame == NULL && live == 0, "a failure kept the Confirm");
	CHECK(shim_verdict_n == 1 && shim_verdicts[0].cookie == 0x5eed && !shim_verdicts[0].ack,
	      "a failure did not release the Confirm with a negative TX status");
	CHECK(ext.tx == 0 && ext.pmksa == 0, "a failure sent a held Confirm or stored the command's PMKID");
	/* failure with none held: nothing at all */
	ext_auth_status(mac, WLAN_STATUS_UNSPECIFIED_FAILURE);
	CHECK(shim_verdict_n == 1 && live == 0, "a failure without a token released something twice");

	/* a send that fails: the entry moved, the frame is gone, the verdict says not sent */
	mac[5] = 0x13;
	rx_auth(mac, WLAN_AUTH_SAE, 1);
	s = rtw_get_stainfo(sp, mac);
	hold_sae_confirm(mac);
	shim_verdict_n = 0;
	ext.tx = 0;
	ext.tx_ret = _FAIL;
	ext_auth_status(mac, WLAN_STATUS_SUCCESS);
	CHECK(s->state & WIFI_FW_AUTH_SUCCESS, "a failed send undid the authentication");
	CHECK(ext.tx == 1 && shim_verdict_n == 1 && !shim_verdicts[0].ack && live == 0,
	      "a failed send kept the frame or reported it sent");
	/* the radio asleep: nothing sent, the same release (the first exchange's
	   entry, its exchange over and its frame gone) */
	mac[5] = 0x11;
	rx_auth(mac, WLAN_AUTH_SAE, 1);
	s = rtw_get_stainfo(sp, mac);
	hold_sae_confirm(mac);
	shim_verdict_n = 0;
	ext.tx = 0;
	ext.tx_ret = _SUCCESS;
	shim_pwr_wakeup_ret = _FAIL;
	ext_auth_status(mac, WLAN_STATUS_SUCCESS);
	CHECK(ext.tx == 0 && shim_verdict_n == 1 && !shim_verdicts[0].ack && live == 0,
	      "a held Confirm on an asleep radio not released with a negative verdict");

	/* the private command's route, on the entry of the failed exchange: the same
	   status, its fields as bytes, with a PMKID */
	mac[5] = 0x12;
	rx_auth(mac, WLAN_AUTH_SAE, 1);
	s = rtw_get_stainfo(sp, mac);
	hold_sae_confirm(mac);
	shim_verdict_n = 0;
	ext.tx = ext.pmksa = 0;
	shim_pwr_wakeup_ret = _SUCCESS;
	ext_auth_status_cmd(mac, WLAN_STATUS_SUCCESS);
	CHECK(s->state & WIFI_FW_AUTH_SUCCESS && s->authalg == WLAN_AUTH_SAE && ext.tx == 1 &&
	      shim_verdict_n == 1 && shim_verdicts[0].ack, "the command's success did not run the exchange's end");
	CHECK(ext.pmksa == 1 && !memcmp(ext.pmksa_bssid, mac, ETH_ALEN) && ext.pmksa_pmkid[0] == 0xa5,
	      "the command's PMKID not stored for the station");
	table_ok("external authentication statuses");
}

/*
 * A status that comes late, when the exchange it answers is over: the
 * entry — this address's, maybe the same one — belongs to a new exchange
 * and holds no token for the old one, so nothing moves. And the race at
 * the lookup: the entry freed and handed to another station, its own
 * exchange already holding a Confirm in it, while the status holds the
 * looked-up address but not yet the lock — that Confirm belongs to the new
 * holder, not to this status. The session checked at the lock is what
 * tells them apart.
 */
static void test_ext_auth_status_stale(void)
{
	u8 mac[ETH_ALEN] = { 0x02, 0, 0, 0, 0x05, 0x21 };
	struct sta_info *s;
	struct snap before;

	world();
	ad.wdev_data.report_mgmt = 1u << (IEEE80211_STYPE_AUTH >> 4);
	ad.mlmeextpriv.cur_channel = 36;
	memcpy(ad.mlmeextpriv.mlmext_info.network.MacAddress, AP, ETH_ALEN);

	rx_auth(mac, WLAN_AUTH_SAE, 1);
	s = rtw_get_stainfo(sp, mac);
	hold_sae_confirm(mac);
	shim_verdict_n = 0;
	rtw_free_stainfo(&ad, s);	/* the free released the Confirm, negatively */
	shim_reap();
	CHECK(shim_verdict_n == 1 && !shim_verdicts[0].ack, "the free's own verdict");
	rx_auth(mac, WLAN_AUTH_SAE, 1);
	s = rtw_get_stainfo(sp, mac);
	CHECK(s, "the station did not come back");
	before = snap(s);
	shim_verdict_n = 0;
	ext_auth_status(mac, WLAN_STATUS_SUCCESS);
	CHECK(same(before, snap(s)) && !(s->state & WIFI_FW_AUTH_SUCCESS),
	      "a late status of an ended exchange authenticated the new entry");
	CHECK(ext.tx == 0 && ext.pmksa == 0 && shim_verdict_n == 0 && ext.assoc_when_done == 0,
	      "a late status of an ended exchange sent something");
	/* the same through the private command: with a PMKID with it, still nothing moves */
	ext_auth_status_cmd(mac, WLAN_STATUS_SUCCESS);
	CHECK(same(before, snap(s)) && ext.tx == 0 && ext.pmksa == 0 && shim_verdict_n == 0,
	      "a late status through the command moved something");
	/* the new exchange ends on its own status: its token is there */
	hold_sae_confirm(mac);
	ext_auth_status_cmd(mac, WLAN_STATUS_SUCCESS);
	CHECK(s->state & WIFI_FW_AUTH_SUCCESS && ext.tx == 1 && ext.pmksa == 1 &&
	      shim_verdict_n == 1 && shim_verdicts[0].ack,
	      "the new exchange's own status refused its own token");

	/* the entry the lookup found changes hands, holding, between the lookup
	   and the lock: the new holder's Confirm is not this status's to release */
	mac[5] = 0x22;
	rx_auth(mac, WLAN_AUTH_SAE, 1);
	s = rtw_get_stainfo(sp, mac);
	hold_sae_confirm(mac);
	leaving_mac = mac;
	leaving_entry = s;
	shim_verdict_n = 0;
	ext.tx = ext.pmksa = 0;
	enter_hook_at = &s->lock;
	enter_hook = station_leaves_and_another_holds_in_its_entry;
	ext_auth_status(mac, WLAN_STATUS_SUCCESS);
	CHECK(enter_hook == NULL && enter_hook_at == NULL, "the entry did not change hands at the lock");
	CHECK(rtw_sta_session_live(leaving_entry->session) &&
	      memcmp(leaving_entry->cmn.mac_addr, mac, ETH_ALEN) && rtw_get_stainfo(sp, mac) == NULL,
	      "the entry was not taken by another station");
	CHECK(leaving_entry->pauth_frame, "the new holder's Confirm taken by the old station's status");
	CHECK(!(leaving_entry->state & WIFI_FW_AUTH_SUCCESS) && ext.tx == 0 && ext.pmksa == 0,
	      "the old station's status moved the new holder");
	CHECK(shim_verdict_n == 1 && !shim_verdicts[0].ack, "the free's verdict besides the old status's");
	/* the new holder's own status runs its exchange in that entry */
	shim_verdict_n = 0;
	ext_auth_status(leaving_entry->cmn.mac_addr, WLAN_STATUS_SUCCESS);
	CHECK(leaving_entry->state & WIFI_FW_AUTH_SUCCESS && leaving_entry->pauth_frame == NULL &&
	      ext.tx == 1 && shim_verdict_n == 1 && shim_verdicts[0].ack,
	      "the new holder's own status refused its own token");
	CHECK(live == 0, "%ld allocations held across the stale statuses", live);
	table_ok("statuses for exchanges that are over");
}

/*
 * The branch is the interface's mode, not the table's contents. Joined as
 * a station, the BSS's own entry is in the table — and a status for that
 * address is still the join's: it goes to the join side, it does not move
 * the entry or send a held frame. (A re-SAE while joined, update_bmc_sta
 * and all: the entry of the joined BSS exists the whole time.)
 */
static void test_ext_auth_status_sta(void)
{
	u8 other[ETH_ALEN] = { 0x02, 0, 0, 0, 0, 0xb2 };
	struct sta_info *s;
	struct snap before;

	world();
	ad.wdev_data.report_mgmt = 1u << (IEEE80211_STYPE_AUTH >> 4);
	ad.mlmeextpriv.cur_channel = 36;
	ad.mlmepriv.fw_state = WIFI_ASOC_STATE | WIFI_STATION_STATE;
	memcpy(ad.mlmeextpriv.mlmext_info.network.MacAddress, AP, ETH_ALEN);
	s = rtw_alloc_stainfo(sp, AP);
	CHECK(s, "no entry for the joined BSS");
	s->state = WIFI_FW_ASSOC_SUCCESS | _FW_LINKED;
	s->authalg = WLAN_AUTH_SAE;
	before = snap(s);

	ext_auth_status(AP, WLAN_STATUS_SUCCESS);
	CHECK(same(before, snap(s)) && ext.tx == 0 && shim_verdict_n == 0,
	      "in station mode the status took the AP branch");
	CHECK(!memcmp(ad.securitypriv.extauth_bssid, AP, ETH_ALEN) &&
	      ad.securitypriv.extauth_status == WLAN_STATUS_SUCCESS,
	      "the success not stored for the join");
	CHECK(ext.assoc_when_done == 1 && ext.fail_when_done == 1 && ext.fail_status == WLAN_STATUS_SUCCESS,
	      "the join not asked what the status says");
	/* a failure, stored and passed on the same way */
	ext_auth_status(AP, WLAN_STATUS_UNSPECIFIED_FAILURE);
	CHECK(ad.securitypriv.extauth_status == WLAN_STATUS_UNSPECIFIED_FAILURE &&
	      ext.fail_when_done == 2 && ext.fail_status == WLAN_STATUS_UNSPECIFIED_FAILURE,
	      "a failure not passed to the join");
	/* another BSS's: dropped, the join's stores untouched */
	memset(ad.securitypriv.extauth_bssid, 0, ETH_ALEN);
	int awd = ext.assoc_when_done;
	ext_auth_status(other, WLAN_STATUS_SUCCESS);
	CHECK(memcmp(ad.securitypriv.extauth_bssid, other, ETH_ALEN) && ext.assoc_when_done == awd,
	      "a status for another BSS taken");
	table_ok("statuses in station mode");
}

/*
 * A station that asked for PMF but has no pairwise key yet (its handshake
 * did not finish): nothing protects its association, so it is a station
 * like any other one. No SA Query; sequence 1 is answered and the
 * association stays, the expiry included.
 */
static void test_pmf_unkeyed(void)
{
	struct sta_info *a;
	struct snap before;

	world();
	a = associated(STA_A, 1, 0);
	before = snap(a);
	rx_auth(STA_A, 0, 2);
	CHECK(rtw_get_stainfo(sp, STA_A) == a && same(before, snap(a)), "unkeyed PMF station: changed by sequence 2");
	rx_auth(STA_A, 0, 1);
	expire_auth(AUTH_TO + ASSOC_TO + 1);
	CHECK(rtw_get_stainfo(sp, STA_A) == a && same(before, snap(a)) && out.auth == 2 && out.auth_status == _STATS_SUCCESSFUL_,
	      "unkeyed PMF station: sequence 1 changed the association or was refused (%u)", out.auth_status);
	CHECK(out.sa_query_start == 0, "unkeyed PMF station: SA Query (%d)", out.sa_query_start);
	table_ok("unkeyed PMF station");
}

/*
 * An association request that was refused leaves the entry associated in
 * another state (OnAssocReq() trades WIFI_FW_ASSOC_SUCCESS for
 * WIFI_FW_ASSOC_STATE before it checks the request), still on the
 * association list and, with PMF, still keyed. A forged frame out of
 * sequence then frees neither.
 */
static void test_refused_assoc_request(void)
{
	struct sta_info *a, *b;
	struct snap before_a, before_b;

	world();
	a = associated(STA_A, 1, 1);
	b = associated(STA_B, 0, 0);
	a->state = b->state = WIFI_FW_ASSOC_STATE | _FW_LINKED;
	before_a = snap(a);
	before_b = snap(b);
	rx_auth(STA_A, 0, 2);
	CHECK(rtw_get_stainfo(sp, STA_A) == a && same(before_a, snap(a)),
	      "PMF station, association request refused: freed or changed by a forged frame");
	rx_auth(STA_B, 0, 2);
	CHECK(rtw_get_stainfo(sp, STA_B) == b && same(before_b, snap(b)),
	      "station, association request refused: freed or changed by a frame out of sequence");
	CHECK(sp->asoc_list_cnt == 2 && out.auth == 2, "association request refused: count %d, refusals %d",
	      sp->asoc_list_cnt, out.auth);
	table_ok("association request refused, sequence 2");
}

/* a station the AP does not know: sequence 1 takes it, sequence 2 is refused and leaves nothing behind */
static void test_new_station(void)
{
	struct sta_info *c;

	world();
	rx_auth(STA_C, 0, 1);
	c = rtw_get_stainfo(sp, STA_C);
	CHECK(c && ON_AUTH(c) && !ON_ASOC(c) && (c->state & WIFI_FW_AUTH_SUCCESS) && c->expire_to == ASSOC_TO,
	      "new station: not authenticated");
	CHECK(out.auth == 1 && out.auth_status == _STATS_SUCCESSFUL_, "new station: answer %u", out.auth_status);

	rx_auth(STA_D, 0, 2);
	CHECK(rtw_get_stainfo(sp, STA_D) == NULL, "unknown station, sequence 2: entry left behind");
	CHECK(out.auth == 2 && out.auth_status == _STATS_OUT_OF_AUTH_SEQ_, "unknown station, sequence 2: answer %u", out.auth_status);

	/* authenticated, not associated: a frame out of sequence ends the authentication */
	rx_auth(STA_C, 0, 2);
	CHECK(rtw_get_stainfo(sp, STA_C) == NULL, "authenticated station, sequence 2: entry kept");
	table_ok("new stations");
}

/*
 * The free takes an entry off the association list (review C3-3, outcome
 * 2): a caller that frees an associated entry without unlinking it left the
 * list leading to a node that the next allocation points at itself.
 */
static void test_free_unlinks(void)
{
	struct sta_info *b;

	world();
	b = associated(STA_B, 0, 0);
	rtw_free_stainfo(&ad, b);
	shim_reap();
	CHECK(sp->asoc_list_cnt == 0, "free: association count %d", sp->asoc_list_cnt);
	table_ok("free of an associated entry");
	CHECK(rtw_alloc_stainfo(sp, STA_C) && rtw_alloc_stainfo(sp, STA_D) && rtw_alloc_stainfo(sp, STA_A),
	      "free: the pool lost entries");
	table_ok("free of an associated entry, the pool handed out again");
}

/*
 * The free and an AP's two power-save maps. Bit 0 of both is the group's: set
 * while group-addressed frames wait on the group's sleep queue, and the bit
 * of the TIM map is what announces them and what their release at the DTIM
 * asks for. An entry made by an Authentication frame alone has association
 * id 0 and no bit of its own: its free (the expiry of the authentication
 * list, a frame out of sequence) leaves the group's bits as they are, or one
 * frame from anybody in range takes the announcement of the buffered group
 * frames away. A station's own bits go with it, for an id inside the table;
 * the group's go with the group's own entry; and each of these writes is
 * made under the transmit lock, as the other writers of the maps make theirs.
 */
static int map_bit(const u8 *map, unsigned int id) { return (map[id >> 3] >> (id & 7)) & 1; }
static void map_set(u8 *map, unsigned int id) { map[id >> 3] |= 1 << (id & 7); }
#define IN_BOTH(id) (map_bit(sp->sta_dz_bitmap, (id)) && map_bit(sp->tim_bitmap, (id)))
#define IN_NONE(id) (!map_bit(sp->sta_dz_bitmap, (id)) && !map_bit(sp->tim_bitmap, (id)))

/* a station with association id @id, asleep with a frame buffered for it, and group frames buffered behind it */
static struct sta_info *asleep(const u8 *mac, u16 id)
{
	struct sta_info *s = associated(mac, 0, 0);

	if (!s)
		return NULL;
	s->cmn.aid = id;
	sp->sta_aid[id - 1] = s;
	map_set(sp->sta_dz_bitmap, id);
	map_set(sp->tim_bitmap, id);
	map_set(sp->sta_dz_bitmap, 0);
	map_set(sp->tim_bitmap, 0);
	return s;
}

static void test_free_and_the_power_save_maps(void)
{
	struct sta_info *b, *c, *g;
	int clears;

	/* an Authentication frame and then nothing: the expiry of the authentication list frees the entry */
	world();
	b = asleep(STA_B, 1);
	CHECK(b && IN_BOTH(1) && IN_BOTH(0), "maps: a sleeping station and buffered group frames");
	rx_auth(STA_C, 0, 1);
	c = rtw_get_stainfo(sp, STA_C);
	CHECK(c && c->cmn.aid == 0 && ON_AUTH(c), "maps: an authenticated entry has no association id");
	expire_auth(AUTH_TO + ASSOC_TO + 1);
	CHECK(rtw_get_stainfo(sp, STA_C) == NULL, "maps: the authenticated entry outlived the expiry");
	CHECK(IN_BOTH(0), "expiry of an authenticated entry: the group's bits cleared (asleep %d, buffered %d)",
	      map_bit(sp->sta_dz_bitmap, 0), map_bit(sp->tim_bitmap, 0));
	CHECK(IN_BOTH(1), "expiry of an authenticated entry: a station's bits cleared");
	CHECK(tim.clears == 0, "expiry of an authenticated entry: %d writes to the maps (%d outside the transmit lock)",
	      tim.clears, tim.unlocked);
	table_ok("expiry of an authenticated entry, group frames buffered");

	/* the same entry, freed by a frame out of sequence */
	world();
	b = asleep(STA_B, 1);
	rx_auth(STA_C, 0, 1);
	rx_auth(STA_C, 0, 2);
	CHECK(rtw_get_stainfo(sp, STA_C) == NULL, "maps: the authenticated entry outlived a frame out of sequence");
	CHECK(IN_BOTH(0), "refused authentication: the group's bits cleared (asleep %d, buffered %d)",
	      map_bit(sp->sta_dz_bitmap, 0), map_bit(sp->tim_bitmap, 0));
	CHECK(IN_BOTH(1), "refused authentication: a station's bits cleared");
	CHECK(tim.clears == 0, "refused authentication: %d writes to the maps (%d outside the transmit lock)",
	      tim.clears, tim.unlocked);

	/* the sleeping station goes: its own bits with it, the group's stay for the DTIM */
	rtw_free_stainfo(&ad, b);
	shim_reap();
	CHECK(IN_NONE(1), "free of a sleeping station: its bits stay (asleep %d, buffered %d)",
	      map_bit(sp->sta_dz_bitmap, 1), map_bit(sp->tim_bitmap, 1));
	CHECK(IN_BOTH(0), "free of a sleeping station: the group's bits cleared");
	CHECK(tim.clears == 2 * FREE_HALVES && tim.unlocked == 0, "free of a sleeping station: %d writes to the maps, %d outside the transmit lock",
	      tim.clears, tim.unlocked);
	CHECK(sp->sta_aid[0] == NULL && b->cmn.aid == 0, "free of a sleeping station: it keeps its association id");
	table_ok("free of a sleeping station, group frames buffered");

	/* the last id of the table is a station's own; one past it is no id of the table: nothing of it is touched */
	world();
	b = asleep(STA_B, MAX_AID);
	c = asleep(STA_C, MAX_AID + 1);
	rtw_free_stainfo(&ad, b);
	shim_reap();
	CHECK(IN_NONE(MAX_AID) && sp->sta_aid[MAX_AID - 1] == NULL && b->cmn.aid == 0,
	      "free of the station with the table's last id: its bits or its id stay");
	CHECK(tim.clears == 2 * FREE_HALVES && tim.unlocked == 0, "free of the station with the table's last id: %d writes to the maps, %d outside the transmit lock",
	      tim.clears, tim.unlocked);
	clears = tim.clears;
	rtw_free_stainfo(&ad, c);
	shim_reap();
	CHECK(IN_BOTH(MAX_AID + 1), "free of an entry with an id past the table: bits of that number cleared");
	CHECK(sp->sta_aid[MAX_AID] == c, "free of an entry with an id past the table: the table read and written past its end");
	CHECK(tim.clears == clears, "free of an entry with an id past the table: %d writes to the maps", tim.clears - clears);
	CHECK(IN_BOTH(0), "free of an entry with an id past the table: the group's bits cleared");
	sp->sta_aid[MAX_AID] = NULL;
	table_ok("free of entries with the last id and with one past it");

	/*
	 * The group's own entry is never freed: a free of it is refused and
	 * touches nothing. It is started over in place (the AP stops, or
	 * starts again): its sleep queue is emptied and its bits go with it, in
	 * the same hold, by the free's own row, run once. The entry is told by
	 * the table's bcmc_entry, as the pool tells it, not by its address: the
	 * fixture's own broadcast entry is made as a station's and takes
	 * nothing with it.
	 */
	world();
	b = asleep(STA_B, 1);
	rtw_free_stainfo(&ad, rtw_get_stainfo(sp, BCAST));
	shim_reap();
	CHECK(IN_BOTH(0) && tim.clears == 0, "free of an entry that is not the group's: the group's bits cleared");
	g = rtw_alloc_stainfo_entry(sp, BCAST, true);
	CHECK(g && sp->bcmc_entry == g && g->cmn.aid == 0, "maps: the group's entry");
	rtw_free_stainfo(&ad, g);
	shim_reap();
	CHECK(IN_BOTH(0) && IN_BOTH(1) && tim.clears == 0, "free of the group's entry: not refused, %d writes to the maps", tim.clears);
	CHECK(sp->bcmc_entry == g && !rtw_is_list_empty(&g->hash_list), "free of the group's entry: the table no longer names it");
	rtw_bcmc_sta_restart(&ad, g);
	CHECK(IN_NONE(0), "restart of the group's entry: its bits stay over an emptied queue (asleep %d, buffered %d)",
	      map_bit(sp->sta_dz_bitmap, 0), map_bit(sp->tim_bitmap, 0));
	CHECK(IN_BOTH(1), "restart of the group's entry: a station's bits cleared");
	CHECK(tim.clears == 2 && tim.unlocked == 0, "restart of the group's entry: %d writes to the maps, %d outside the transmit lock",
	      tim.clears, tim.unlocked);
	CHECK(sp->bcmc_entry == g && !rtw_is_list_empty(&g->hash_list), "restart of the group's entry: the table no longer names it");
	rtw_free_stainfo(&ad, b);
	shim_reap();
	table_ok("restart of the group's entry");

	/* not an AP: a restart of the group's entry leaves the group's bits alone */
	world();
	b = asleep(STA_B, 1);
	g = rtw_alloc_stainfo_entry(sp, BCAST, true);
	CHECK(g && sp->bcmc_entry == g, "station mode: the group's entry");
	ad.mlmeextpriv.mlmext_info.state = 0x02 | WIFI_FW_ASSOC_SUCCESS; /* _HW_STATE_STATION_ */
	if (g)
		rtw_bcmc_sta_restart(&ad, g);
	CHECK(IN_BOTH(0) && IN_BOTH(1) && tim.clears == 0, "restart of the group's entry in station mode: %d writes to the maps", tim.clears);
	ad.mlmeextpriv.mlmext_info.state = _HW_STATE_AP_;
	rtw_free_stainfo(&ad, b);
	shim_reap();
	table_ok("restart of the group's entry in station mode");

	/* two sleeping stations: each free takes that station's bits and no other's, and the group's stay to the end */
	world();
	b = asleep(STA_B, 1);
	c = asleep(STA_C, 2);
	rtw_free_stainfo(&ad, b);
	shim_reap();
	CHECK(IN_NONE(1) && IN_BOTH(2) && IN_BOTH(0), "two sleeping stations, the first freed: maps %02x %02x",
	      sp->sta_dz_bitmap[0], sp->tim_bitmap[0]);
	rtw_free_stainfo(&ad, c);
	shim_reap();
	CHECK(IN_NONE(2) && IN_BOTH(0), "two sleeping stations, both freed: maps %02x %02x", sp->sta_dz_bitmap[0], sp->tim_bitmap[0]);
	CHECK(tim.clears == 4 * FREE_HALVES && tim.unlocked == 0, "two sleeping stations: %d writes to the maps, %d outside the transmit lock",
	      tim.clears, tim.unlocked);
	table_ok("free of two sleeping stations");

	/*
	 * An id the table does not give the entry (a station's entry for its
	 * AP carries the id the AP gave us): the free leaves the maps and the
	 * id table alone.
	 */
	world();
	b = asleep(STA_B, 1);
	sp->sta_aid[0] = NULL;
	ad.mlmeextpriv.mlmext_info.state = 0x02 | WIFI_FW_ASSOC_SUCCESS; /* _HW_STATE_STATION_ */
	rtw_free_stainfo(&ad, b);
	shim_reap();
	CHECK(tim.clears == 0 && IN_BOTH(1) && IN_BOTH(0) && sp->sta_aid[0] == NULL, "free of an entry whose id the table does not give it: the maps or the id table written");
	table_ok("free of an entry whose id the table does not give it");

	/* the AP stopped and the mode left it before the second half: the id still goes back */
	world();
	b = asleep(STA_B, 1);
	rtw_free_stainfo(&ad, b);
	ad.mlmeextpriv.mlmext_info.state = 0x02 | WIFI_FW_ASSOC_SUCCESS; /* _HW_STATE_STATION_ */
	shim_reap();
	CHECK(sp->sta_aid[0] == NULL && IN_NONE(1), "mode left AP before the second half: the id table still names the entry, or its bits stayed");
	table_ok("mode left AP before the second half");

	/*
	 * A start of the AP cleared the id table and gave the id to another
	 * station before the second half: the old entry's second half leaves
	 * the new station's slot and bits alone.
	 */
	world();
	b = asleep(STA_B, 1);
	rtw_free_stainfo(&ad, b);
	memset(sp->sta_aid, 0, sizeof(sp->sta_aid[0]) * sp->max_aid); /* start_ap_mode() */
	c = asleep(STA_C, 1);
	CHECK(c != NULL, "a new station after the start: no entry");
	shim_reap();
	CHECK(c && sp->sta_aid[0] == c && c->cmn.aid == 1 && IN_BOTH(1), "the id handed out again before the old entry's second half: the new station lost its slot or its bits");
	rtw_free_stainfo(&ad, c);
	shim_reap();
	table_ok("the id handed out again before the second half");
}

/*
 * An SA Query request is answered for a station whose association is
 * protected: management frame protection and its pairwise key in place, so
 * the receive path took the request only protected (validate_mgmt_protect()).
 * Anybody else (no entry, a spoofed transmitter, a station without that
 * protection) gets no frame back.
 */
static void test_sa_query_request(void)
{
	world();
	associated(STA_A, 1, 1);
	associated(STA_B, 0, 1);
	associated(STA_C, 1, 0);

	rx_sa_query_req(STA_D, 0x1234);
	CHECK(out.sa_query_tx == 0, "SA Query request from a stranger answered");
	rx_sa_query_req(STA_B, 0x1234);
	CHECK(out.sa_query_tx == 0, "SA Query request from a keyed station without PMF answered");
	rx_sa_query_req(STA_C, 0x1234);
	CHECK(out.sa_query_tx == 0, "SA Query request from a PMF station without its key answered");
	rx_sa_query_req(STA_A, 0x1234);
	CHECK(out.sa_query_tx == 1 && out.sa_action == 1 && !memcmp(out.sa_ra, STA_A, ETH_ALEN),
	      "SA Query request from a protected station: %d answers, action %u", out.sa_query_tx, out.sa_action);

	/* away from the operating channel (a scan dwells elsewhere) nobody is answered, the protected station included */
	radio_away = 1;
	rx_sa_query_req(STA_A, 0x1235);
	CHECK(out.sa_query_tx == 1, "SA Query request answered while the radio is away from the operating channel (%d answers)",
	      out.sa_query_tx);
	rx_sa_query_req(STA_D, 0x1235);
	CHECK(out.sa_query_tx == 1, "SA Query request from a stranger answered while the radio is away");
	radio_away = 0;
	rx_sa_query_req(STA_A, 0x1236);
	CHECK(out.sa_query_tx == 2 && !memcmp(out.sa_ra, STA_A, ETH_ALEN),
	      "SA Query request from a protected station not answered back on the channel (%d answers)", out.sa_query_tx);
	table_ok("SA Query requests");
}

/*
 * Away from the operating channel (a scan dwells elsewhere) an Authentication
 * frame is taken from nobody: no answer, no entry, nothing of an entry
 * changes, and no SA Query starts for a protected station. A frame taken
 * there was not sent to this BSS on its channel. An SAE frame still goes to
 * user space, which answers it itself, but a refusal of the driver's own
 * (here the address filter's) is not sent for it either. Back on the channel
 * the same frames are answered as before.
 */
static void test_auth_away_from_the_channel(void)
{
	struct sta_info *a, *b;
	struct snap before_a, before_b;

	world();
	a = associated(STA_A, 1, 1);
	b = associated(STA_B, 0, 0);
	before_a = snap(a);
	before_b = snap(b);

	radio_away = 1;
	rx_auth(STA_C, 0, 1);
	CHECK(out.auth == 0 && rtw_get_stainfo(sp, STA_C) == NULL,
	      "away: a new station's first frame answered (%d answers) or given an entry", out.auth);
	rx_auth(STA_D, 0, 2);
	CHECK(out.auth == 0, "away: a frame out of sequence refused with a frame (%d answers)", out.auth);
	rx_auth(STA_B, 0, 1);
	CHECK(out.auth == 0 && rtw_get_stainfo(sp, STA_B) == b && same(before_b, snap(b)),
	      "away: an associated station's frame answered (%d answers) or its entry changed", out.auth);
	rx_auth(STA_A, 0, 1);
	CHECK(out.auth == 0 && out.sa_query_start == 0 && rtw_get_stainfo(sp, STA_A) == a && same(before_a, snap(a)),
	      "away: a protected station's frame answered (%d answers), its SA Query started (%d) or its entry changed",
	      out.auth, out.sa_query_start);

	ad.wdev_data.report_mgmt = 1u << (IEEE80211_STYPE_AUTH >> 4);
	rx_auth(STA_B, WLAN_AUTH_SAE, 1);
	CHECK(out.mframe_up == 1, "away: an SAE commit not handed to user space");
	acl_refuse = 1;
	rx_auth(STA_D, WLAN_AUTH_SAE, 1);
	acl_refuse = 0;
	CHECK(out.auth == 0 && rtw_get_stainfo(sp, STA_D) == NULL,
	      "away: the address filter's refusal of an SAE commit sent (%d answers)", out.auth);
	ad.wdev_data.report_mgmt = 0;
	table_ok("authentication away");

	radio_away = 0;
	rx_auth(STA_D, 0, 1);
	CHECK(out.auth == 1 && out.auth_status == _STATS_SUCCESSFUL_ && rtw_get_stainfo(sp, STA_D) != NULL,
	      "back on the channel: a new station's first frame not answered (%d answers, status %u)", out.auth, out.auth_status);
	table_ok("authentication back on the channel");
}

/*
 * Away from the operating channel an (re)association request is taken from
 * nobody either: no association response, no deauthentication for a sender
 * that has not authenticated, no SA Query for a protected station, and
 * nothing of an entry changes. Back on the channel the same requests are
 * answered as before.
 */
static void test_assoc_away_from_the_channel(void)
{
	struct sta_info *a, *b;
	struct snap before_a, before_b;

	world();
	a = associated(STA_A, 1, 1);
	b = associated(STA_B, 0, 0);
	before_a = snap(a);
	before_b = snap(b);

	radio_away = 1;
	rx_assoc(STA_C, 0);
	CHECK(asoc.deauth == 0 && asoc.rsp == 0,
	      "away: a request of a station that has not authenticated answered (%d deauthentications, %d responses)",
	      asoc.deauth, asoc.rsp);
	rx_assoc(STA_B, 1);
	CHECK(asoc.rsp == 0 && asoc.added == 0 && rtw_get_stainfo(sp, STA_B) == b && same(before_b, snap(b)),
	      "away: an associated station's request answered (%d responses) or its entry changed", asoc.rsp);
	rx_assoc(STA_A, 1);
	CHECK(asoc.rsp == 0 && out.sa_query_start == 0 && rtw_get_stainfo(sp, STA_A) == a && same(before_a, snap(a)),
	      "away: a protected station's request answered (%d responses), its SA Query started (%d) or its entry changed",
	      asoc.rsp, out.sa_query_start);
	table_ok("association requests away");

	radio_away = 0;
	rx_assoc(STA_C, 0);
	CHECK(asoc.deauth == 1 && !memcmp(asoc.deauth_da, STA_C, ETH_ALEN),
	      "back on the channel: a request of a station that has not authenticated not refused (%d deauthentications)",
	      asoc.deauth);
	rx_assoc(STA_B, 1);
	CHECK(asoc.rsp == 1 && asoc.rsp_status == _STATS_SUCCESSFUL_,
	      "back on the channel: an associated station's request not answered (%d responses, status %u)",
	      asoc.rsp, asoc.rsp_status);
	table_ok("association requests back on the channel");
}

/*
 * The deauthentication that refuses an association request of a station
 * that has not authenticated (a class 2 frame) answers a frame anyone can
 * send, as often as it likes, as the answer to a class 3 data frame does,
 * and each request drew one. It is limited as that answer is
 * (rtw_rx_answer_deauth()): at most once per interval per interface, 100 ms
 * for an AP. Past the interval the next request is refused again.
 */
static void test_class2_answer_limited(void)
{
	world();
	rx_assoc(STA_C, 0);
	CHECK(asoc.deauth == 1 && asoc.deauth_reason == _RSON_CLS2_ && !memcmp(asoc.deauth_da, STA_C, ETH_ALEN),
	      "a request of a station that has not authenticated not refused (%d, reason %u)", asoc.deauth, asoc.deauth_reason);
	rx_assoc(STA_D, 0);
	rx_assoc(STA_C, 1);
	CHECK(asoc.deauth == 1, "class 2 requests within the AP's interval: %d deauthentications", asoc.deauth);
	/* 26 ticks of 4 ms: past the AP's 100 ms */
	shim_now += 26;
	rx_assoc(STA_D, 0);
	CHECK(asoc.deauth == 2 && !memcmp(asoc.deauth_da, STA_D, ETH_ALEN),
	      "past the interval: a class 2 request not refused (%d deauthentications)", asoc.deauth);
	table_ok("class 2 answers");
}

/*
 * A (re)association request is never protected either: for a station whose
 * association is (management frame protection, its pairwise key in place)
 * it is refused with status 30 and the comeback time (issue_asocrsp()), the
 * SA Query asks the station, and nothing of the entry changes: its state,
 * the elements of its association, its AID, the request kept for hostapd.
 */
static void test_pmf_assoc_request(void)
{
	int reassoc;

	for (reassoc = 0; reassoc < 2; reassoc++) {
		const char *what = reassoc ? "reassociation" : "association";
		struct sta_info *a;
		struct snap before;
		u32 flags;

		world();
		a = associated(STA_A, 1, 1);
		rtw_aid_alloc(&ad, a);
		a->capability = 0x0431;
		a->wpa2_pairwise_cipher = 0x10;
		flags = a->flags;
		before = snap(a);
		rx_assoc(STA_A, reassoc);
		CHECK(rtw_get_stainfo(sp, STA_A) == a && same(before, snap(a)) && a->state == (WIFI_FW_ASSOC_SUCCESS | _FW_LINKED),
		      "PMF station, %s request: state %x, was %x", what, a->state, before.state);
		CHECK(a->capability == 0x0431 && a->wpa2_pairwise_cipher == 0x10 && a->flags == flags && !a->passoc_req
		      && asoc.parsed == 0, "PMF station, %s request: the entry rewritten (%d elements parsed)", what, asoc.parsed);
		CHECK(a->cmn.aid == 1 && sp->sta_aid[0] == a, "PMF station, %s request: AID %u", what, a->cmn.aid);
		CHECK(asoc.rsp == 1 && asoc.rsp_status == _STATS_REFUSED_TEMPORARILY_
		      && asoc.rsp_type == (reassoc ? WIFI_REASSOCRSP : WIFI_ASSOCRSP),
		      "PMF station, %s request: %d answers, status %u", what, asoc.rsp, asoc.rsp_status);
		CHECK(out.sa_query_start == 1 && out.sa_query_sta == a && asoc.added == 0 && asoc.updated == 0,
		      "PMF station, %s request: SA Query %d, station added %d", what, out.sa_query_start, asoc.added);
		table_ok("PMF station, association request");
	}
}

/*
 * A request refused for what it carries leaves an association as it was:
 * associated (no state between), its AID its own (the table of AIDs still
 * leads to it). An authenticated station that is refused stays
 * authenticated and may ask again.
 */
static void test_refused_assoc_keeps_state(void)
{
	struct sta_info *b, *c;
	long held;

	world();
	b = associated(STA_B, 0, 0);
	rtw_aid_alloc(&ad, b);
	b->capability = 0x0431;
	b->wpa2_pairwise_cipher = 0x10;
	asoc.sec_status = 40;
	asoc.sec_sets_mfp = 1;
	held = live;
	rx_assoc(STA_B, 1);
	CHECK(rtw_get_stainfo(sp, STA_B) == b && b->state == (WIFI_FW_ASSOC_SUCCESS | _FW_LINKED) && ON_ASOC(b),
	      "associated station, refused request: state %x", b->state);
	/* what the request said went into the scratch entry, for which no memory was asked; nothing of it into the station's own */
	CHECK(asoc.parsed == 3 && asoc.into_entry == 0 && asoc.committed == 0 && asoc.scratch != b && live == held,
	      "associated station, refused request: %d of %d parsers handed the entry, %d commits, %ld allocations left",
	      asoc.into_entry, asoc.parsed, asoc.committed, live - held);
	CHECK(b->capability == 0x0431 && b->wpa2_pairwise_cipher == 0x10 && !(b->flags & WLAN_STA_MFP),
	      "associated station, refused request: the entry says what the request said (capability %#x, cipher %d, flags %#x)",
	      b->capability, b->wpa2_pairwise_cipher, b->flags);
	asoc.sec_sets_mfp = 0;
	CHECK(b->cmn.aid == 1 && sp->sta_aid[0] == b, "associated station, refused request: AID %u", b->cmn.aid);
	CHECK(asoc.rsp == 1 && asoc.rsp_status == 40 && asoc.added == 0, "associated station: refusal %d status %u",
	      asoc.rsp, asoc.rsp_status);

	rx_auth(STA_C, 0, 1);
	c = rtw_get_stainfo(sp, STA_C);
	rx_assoc(STA_C, 0);
	CHECK(c && (c->state & (WIFI_FW_AUTH_SUCCESS | WIFI_FW_ASSOC_STATE | WIFI_FW_ASSOC_SUCCESS)) == WIFI_FW_AUTH_SUCCESS,
	      "authenticated station, refused request: state %x", c ? c->state : 0);
	asoc.sec_status = _STATS_SUCCESSFUL_;
	rx_assoc(STA_C, 0);
	CHECK(c && (c->state & (WIFI_FW_AUTH_SUCCESS | WIFI_FW_ASSOC_STATE | WIFI_FW_ASSOC_SUCCESS)) == WIFI_FW_ASSOC_SUCCESS
	      && ON_ASOC(c) && !ON_AUTH(c) && c->cmn.aid == 2 && asoc.added == 1 && asoc.rsp_status == _STATS_SUCCESSFUL_,
	      "authenticated station, second request: not associated (state %x, deauth %d)", c ? c->state : 0, asoc.deauth);
	/* the entry took the scratch once, when it had its AID */
	CHECK(asoc.into_entry == 0 && asoc.committed == 1 && asoc.commit_aid == 2 && c && c->capability == 0x11,
	      "authenticated station, second request: %d parsers handed the entry, %d commits (AID %u)", asoc.into_entry,
	      asoc.committed, asoc.commit_aid);
	table_ok("refused association requests");
}

/*
 * A keyed station whose association was not protected asks again, its
 * request saying it can protect management frames: it is not protected
 * (that was decided on the entry as it was), so the request is a new
 * association like any other one. No SA Query, no refusal.
 */
static void test_unprotected_keyed_reassoc(void)
{
	struct sta_info *b;

	world();
	b = associated(STA_B, 0, 1);
	rtw_aid_alloc(&ad, b);
	asoc.sec_sets_mfp = 1;
	rx_assoc(STA_B, 1);
	CHECK(out.sa_query_start == 0 && asoc.rsp == 1 && asoc.rsp_status == _STATS_SUCCESSFUL_,
	      "keyed station without PMF, reassociation: SA Query %d, status %u", out.sa_query_start, asoc.rsp_status);
	CHECK(asoc.updated == 1 && asoc.added == 1 && (b->state & WIFI_FW_ASSOC_SUCCESS) && ON_ASOC(b) && b->passoc_req,
	      "keyed station without PMF, reassociation: not taken (updated %d, added %d)", asoc.updated, asoc.added);
	table_ok("keyed station without PMF, reassociation");

	/*
	 * A PMF station whose pairwise key is not in place yet (its 4-way
	 * handshake did not finish) has no protected association: an SA
	 * Query could not be protected either. Its request is taken.
	 */
	world();
	b = associated(STA_B, 1, 0);
	rtw_aid_alloc(&ad, b);
	rx_assoc(STA_B, 1);
	CHECK(out.sa_query_start == 0 && asoc.rsp == 1 && asoc.rsp_status == _STATS_SUCCESSFUL_,
	      "PMF station without its key, reassociation: SA Query %d, status %u", out.sa_query_start, asoc.rsp_status);
	CHECK(asoc.updated == 1 && asoc.added == 1 && (b->state & WIFI_FW_ASSOC_SUCCESS) && ON_ASOC(b) && b->passoc_req,
	      "PMF station without its key, reassociation: not taken (updated %d, added %d)", asoc.updated, asoc.added);
	table_ok("PMF station without its key, reassociation");
}

/*
 * The 802.1X port of an entry that authenticates. In a BSS with key
 * management it is closed from the authentication on, as the association
 * closes it: an entry made by one authentication frame has no key, and its
 * port must not read as open until an association that may never come. An
 * entry that is associated keeps its port whatever comes in its name.
 */
static void test_port_at_authentication(void)
{
	struct sta_info *b, *c;

	world();	/* WPA2 */
	rx_auth(STA_C, 0, 1);
	c = rtw_get_stainfo(sp, STA_C);
	CHECK(c && ON_AUTH(c) && c->ieee8021x_blocked == _TRUE, "WPA2: the port of an entry made by an authentication is open");

	/* authenticated before the BSS asked for keys (or made by anything else): its next authentication closes it */
	c->ieee8021x_blocked = _FALSE;
	rx_auth(STA_C, 0, 1);
	CHECK(rtw_get_stainfo(sp, STA_C) == c && ON_AUTH(c) && c->ieee8021x_blocked == _TRUE,
	      "WPA2: the port of an entry that authenticates again is open");

	/* an associated station with its key: the port is open and stays open */
	b = associated(STA_B, 0, 1);
	rtw_aid_alloc(&ad, b);
	rx_auth(STA_B, 0, 1);
	CHECK(rtw_get_stainfo(sp, STA_B) == b && ON_ASOC(b) && b->ieee8021x_blocked == _FALSE,
	      "WPA2: a frame in an associated station's name closed its port");
	rx_auth(STA_B, 0, 2);
	CHECK(rtw_get_stainfo(sp, STA_B) == b && ON_ASOC(b) && b->ieee8021x_blocked == _FALSE,
	      "WPA2: a refused frame in an associated station's name closed its port");
	table_ok("port, WPA2");

	/* a refused first frame leaves no entry, closed or not */
	rx_auth(STA_D, 0, 2);
	CHECK(rtw_get_stainfo(sp, STA_D) == NULL, "WPA2: a refused frame left an entry");

	/* an open AP: no key management, nothing to close */
	world();
	ad.securitypriv.dot11AuthAlgrthm = dot11AuthAlgrthm_Open;
	ad.securitypriv.dot11PrivacyAlgrthm = 0;
	rx_auth(STA_C, 0, 1);
	c = rtw_get_stainfo(sp, STA_C);
	CHECK(c && ON_AUTH(c) && (c->state & WIFI_FW_AUTH_SUCCESS) && c->ieee8021x_blocked == _FALSE,
	      "open AP: the port of an authenticated entry is closed");
	table_ok("port, open AP");

	/* shared key: no key management either */
	world();
	ad.securitypriv.dot11AuthAlgrthm = dot11AuthAlgrthm_Shared;
	ad.securitypriv.dot11PrivacyAlgrthm = _WEP40_;
	rx_auth(STA_C, 1, 1);
	c = rtw_get_stainfo(sp, STA_C);
	CHECK(c && ON_AUTH(c) && c->ieee8021x_blocked == _FALSE, "shared key: the port of an entry that authenticates is closed");
	table_ok("port, shared key");

	/* not an AP's BSS: the question is the AP's */
	CHECK(rtw_ap_bss_keyed(&ad) == 0, "shared key counted as key management");
	ad.securitypriv.dot11AuthAlgrthm = dot11AuthAlgrthm_8021X;
	CHECK(rtw_ap_bss_keyed(&ad) != 0, "an AP with 802.1X keys not counted as key management");
	ad.mlmepriv.fw_state = WIFI_ASOC_STATE;
	CHECK(rtw_ap_bss_keyed(&ad) == 0, "a station side counted as an AP's BSS");
}

/*
 * A data frame to this adapter, through the function its DS bits lead to in
 * validate_recv_data_frame(): to the DS, sta2ap_data_frame(); without DS
 * bits, sta2sta_data_frame(). The addresses as that function takes them out
 * of the header. fc0: the frame's first byte (0x08 data, 0x48 null, 0x88 QoS
 * data); a3: the third address (to the DS the destination, without DS bits
 * the BSSID); pm: the power management bit.
 */
struct rxd_res {
	sint ret;
	struct sta_info *sta;
};

static struct rxd_res rx_data_to(const u8 *a1, const u8 *ta, const u8 *a3, u8 fc0, int to_ds, int pm)
{
	u8 f[26] = { 0 };
	union recv_frame rf;
	struct rx_pkt_attrib *a = &rf.u.hdr.attrib;
	struct rxd_res r = { _FAIL, NULL };

	f[0] = fc0;
	f[1] = (to_ds ? 0x01 : 0) | (pm ? 0x10 : 0);
	memcpy(f + 4, a1, ETH_ALEN);
	memcpy(f + 10, ta, ETH_ALEN);
	memcpy(f + 16, a3, ETH_ALEN);
	memset(&rf, 0, sizeof(rf));
	rf.u.hdr.rx_data = f;
	rf.u.hdr.len = sizeof(f);
	memcpy(a->ra, f + 4, ETH_ALEN);
	memcpy(a->ta, f + 10, ETH_ALEN);
	memcpy(a->src, f + 10, ETH_ALEN);
	if (to_ds) {
		memcpy(a->dst, f + 16, ETH_ALEN);
		memcpy(a->bssid, f + 4, ETH_ALEN);
		r.ret = sta2ap_data_frame(&ad, &rf, &r.sta);
	} else {
		memcpy(a->dst, f + 4, ETH_ALEN);
		memcpy(a->bssid, f + 16, ETH_ALEN);
		r.ret = sta2sta_data_frame(&ad, &rf, &r.sta);
	}
	return r;
}

/* the same, to the adapter's own address */
static struct rxd_res rx_data(const u8 *ta, const u8 *a3, u8 fc0, int to_ds, int pm)
{
	return rx_data_to(AP, ta, a3, fc0, to_ds, pm);
}

#define GROUP_SLEEPS (sp->sta_dz_bitmap[0] & 1)

/* the next frames are counted from zero, with nobody asleep */
static void rxd_reset(void)
{
	memset(&rxd, 0, sizeof(rxd));
	memset(sp->sta_dz_bitmap, 0, sizeof(sp->sta_dz_bitmap));
	asoc.deauth = 0;
}

/*
 * An AP takes data frames only from an entry that is associated. One
 * open-system Authentication frame makes an entry on an AP with WPA2; it
 * has no association id, so its power-save state is the group's bit in the
 * map of sleeping stations, and its frames were taken as a station's.
 */
static void test_data_needs_an_association(void)
{
	struct sta_info *c, *g;
	struct rxd_res r;

	world();
	rx_auth(STA_C, 0, 1);
	c = rtw_get_stainfo(sp, STA_C);
	CHECK(c && ON_AUTH(c) && !ON_ASOC(c) && c->cmn.aid == 0 && (c->state & WIFI_FW_AUTH_SUCCESS),
	      "authenticated station: no entry on the authentication list");
	if (!c)
		return;

	/* a null frame with the power management bit: a class 3 frame, answered, and no power-save state */
	r = rx_data(STA_C, AP, 0x48, 1, 1);
	CHECK(rxd.pwrbit == 0 && !GROUP_SLEEPS,
	      "authenticated, not associated: a null frame reached the power-save processing (%d), group bit %d", rxd.pwrbit, GROUP_SLEEPS);
	CHECK(r.ret == RTW_RX_HANDLED && rxd.counted == 0, "authenticated, not associated: a null frame counted as a station's (%d)", r.ret);
	CHECK(asoc.deauth == 1 && asoc.deauth_reason == WLAN_REASON_CLASS3_FRAME_FROM_NONASSOC_STA && !memcmp(asoc.deauth_da, STA_C, ETH_ALEN),
	      "authenticated, not associated: a null frame not answered as a class 3 frame (%d, reason %u)", asoc.deauth, asoc.deauth_reason);

	/* data to the DS, plain and QoS: not taken */
	r = rx_data(STA_C, STA_A, 0x08, 1, 0);
	CHECK(r.ret == RTW_RX_HANDLED && asoc.deauth == 2 && rxd.pwrbit == 0, "authenticated, not associated: a data frame taken (%d)", r.ret);
	r = rx_data(STA_C, BCAST, 0x88, 1, 0);
	CHECK(r.ret == RTW_RX_HANDLED && asoc.deauth == 3 && rxd.wmmps == 0, "authenticated, not associated: a QoS data frame taken (%d)", r.ret);

	/* without DS bits, to the AP's address and with it as the BSSID: dropped, and no answer (no class 3 frame) */
	r = rx_data(STA_C, AP, 0x08, 0, 0);
	CHECK(r.ret == _FAIL && asoc.deauth == 3, "authenticated, not associated: a data frame without DS bits taken (%d)", r.ret);
	r = rx_data(STA_C, AP, 0x48, 0, 1);
	CHECK(r.ret == _FAIL && rxd.counted == 0 && asoc.deauth == 3, "authenticated, not associated: a null frame without DS bits counted (%d)", r.ret);

	/* the answer ends nothing here: the entry is still the station's, and its association request is taken */
	CHECK(rtw_get_stainfo(sp, STA_C) == c && ON_AUTH(c), "authenticated, not associated: the entry went with the class 3 frame");
	rx_assoc(STA_C, 0);
	CHECK(asoc.rsp == 1 && asoc.rsp_status == _STATS_SUCCESSFUL_ && ON_ASOC(c) && !ON_AUTH(c) && c->cmn.aid == 1
	      && (c->state & (WIFI_FW_ASSOC_SUCCESS | _FW_LINKED)) == (WIFI_FW_ASSOC_SUCCESS | _FW_LINKED),
	      "association: not taken (status %u, state %#x)", asoc.rsp_status, c->state);

	/* associated: the power-save state is its own (the bit of its association id), its frames are taken */
	rxd_reset();
	r = rx_data(STA_C, AP, 0x48, 1, 1);
	CHECK(r.ret == RTW_RX_HANDLED && r.sta == c && rxd.pwrbit == 1 && rxd.sta == c && rxd.counted == 1
	      && (sp->sta_dz_bitmap[0] & 2) && !GROUP_SLEEPS && asoc.deauth == 0,
	      "associated: a null frame with the power management bit not processed (%d, %d)", r.ret, rxd.pwrbit);
	r = rx_data(STA_C, AP, 0x48, 1, 0);
	CHECK(rxd.pwrbit == 2 && !(sp->sta_dz_bitmap[0] & 2), "associated: a null frame without the bit did not wake the station");
	r = rx_data(STA_C, STA_A, 0x08, 1, 0);
	CHECK(r.ret == _SUCCESS && r.sta == c && rxd.pwrbit == 3 && asoc.deauth == 0, "associated: a data frame refused (%d)", r.ret);
	r = rx_data(STA_C, STA_A, 0x88, 1, 0);
	CHECK(r.ret == _SUCCESS && r.sta == c && rxd.wmmps == 1, "associated: a QoS data frame refused (%d)", r.ret);
	r = rx_data(STA_C, AP, 0x08, 0, 0);
	CHECK(r.ret == _SUCCESS && r.sta == c && asoc.deauth == 0, "associated: a data frame without DS bits refused (%d)", r.ret);

	/*
	 * Nothing a station's later frames do to its entry takes a mark back:
	 * an Authentication frame in its name (the entry is kept as it is) and
	 * a second association request (accepted again) leave it associated,
	 * and its data is taken.
	 */
	rx_auth(STA_C, 0, 1);
	CHECK(rtw_ap_sta_associated(c) && ON_ASOC(c), "associated: an authentication frame took the association back (state %#x)", c->state);
	r = rx_data(STA_C, STA_A, 0x08, 1, 0);
	CHECK(r.ret == _SUCCESS && r.sta == c && asoc.deauth == 0, "associated, after an authentication frame: a data frame refused (%d)", r.ret);
	rx_assoc(STA_C, 0);
	CHECK(rtw_ap_sta_associated(c) && ON_ASOC(c), "associated: a second association request took the association back (state %#x)", c->state);
	r = rx_data(STA_C, STA_A, 0x08, 1, 0);
	CHECK(r.ret == _SUCCESS && r.sta == c && asoc.deauth == 0, "associated, after a second association request: a data frame refused (%d)", r.ret);

	/* the association ends: ap_free_sta() takes _FW_LINKED back, and the entry waits to be freed */
	c->state &= ~_FW_LINKED;
	rxd_reset();
	r = rx_data(STA_C, AP, 0x48, 1, 1);
	CHECK(r.ret == RTW_RX_HANDLED && rxd.pwrbit == 0 && asoc.deauth == 1, "association ended: a null frame processed (%d)", rxd.pwrbit);
	r = rx_data(STA_C, AP, 0x08, 0, 0);
	CHECK(r.ret == _FAIL && asoc.deauth == 1, "association ended: a data frame without DS bits taken (%d)", r.ret);

	/* a sender without an entry: answered to the DS, dropped without, as it was */
	rxd_reset();
	r = rx_data(STA_D, AP, 0x08, 1, 0);
	CHECK(r.ret == RTW_RX_HANDLED && asoc.deauth == 1 && !memcmp(asoc.deauth_da, STA_D, ETH_ALEN), "no entry: a data frame not answered (%d)", r.ret);
	r = rx_data(STA_D, AP, 0x08, 0, 0);
	CHECK(r.ret == _FAIL && asoc.deauth == 1, "no entry: a data frame without DS bits not dropped (%d)", r.ret);

	/*
	 * The entry of the group address has one of the two marks (update_bmc_sta()
	 * sets _FW_LINKED) and no association: never a sender. (A group address
	 * as transmitter is refused ahead of every lookup, validate_recv_frame();
	 * here the entry itself is asked.)
	 */
	g = rtw_get_stainfo(sp, BCAST);
	CHECK(g != NULL, "the entry of the group address");
	if (g) {
		g->state = _FW_LINKED;
		rxd_reset();
		r = rx_data(BCAST, AP, 0x48, 1, 1);
		CHECK(r.ret == RTW_RX_HANDLED && rxd.pwrbit == 0 && !GROUP_SLEEPS, "the group address's entry: a null frame in its name processed (%d)", rxd.pwrbit);
		r = rx_data(BCAST, AP, 0x08, 0, 0);
		CHECK(r.ret == _FAIL, "the group address's entry: a data frame in its name taken (%d)", r.ret);
	}
	table_ok("data frames by association");

	/*
	 * A station side's link and an IBSS are not asked an AP's question: the
	 * entry of the AP a station is linked to, and of an IBSS peer, has
	 * _FW_LINKED alone (update_sta_info()).
	 */
	world();
	ad.mlmepriv.fw_state = WIFI_ASOC_STATE | WIFI_STATION_STATE;
	memcpy(ad.mlmepriv.bssid, STA_A, ETH_ALEN);
	c = rtw_alloc_stainfo(sp, STA_A);
	CHECK(c != NULL, "station side: the AP's entry");
	if (c) {
		c->state = _FW_LINKED;
		r = rx_data(STA_A, STA_A, 0x08, 0, 0);
		CHECK(r.ret == _SUCCESS && r.sta == c, "station side: a frame of its AP without DS bits refused (%d)", r.ret);
	}
	world();
	ad.mlmepriv.fw_state = WIFI_ASOC_STATE | WIFI_ADHOC_STATE;
	memcpy(ad.mlmepriv.bssid, STA_B, ETH_ALEN);
	c = rtw_alloc_stainfo(sp, STA_A);
	CHECK(c != NULL, "IBSS: the peer's entry");
	if (c) {
		c->state = _FW_LINKED;
		r = rx_data(STA_A, STA_B, 0x08, 0, 0);
		CHECK(r.ret == _SUCCESS && r.sta == c, "IBSS: a peer's frame refused (%d)", r.ret);
	}
}

/*
 * Two action handlers that go on with the entry of a frame's sender: the block
 * ack actions (OnAction_back()) and the 20/40 coexistence report
 * (rtw_process_public_act_bsscoex()), which an AP takes from an associated
 * station only. What they call, as recorders.
 */
static struct {
	int addba_req, reorder_stop, beacon, sta_update;
	u8 addba_addr[ETH_ALEN];
	/* of the beacon updates: those of the HT operation element, and those sent out */
	int htinfo, sent;
	/* what rtw_ht_operation_update() says changed in the operation mode */
	int op_mode_changes;
} act;

/*
 * A peer's ADDBA request, from the frame to its answer: process_addba_req()
 * (the RX path) and add_ba_rsp_hdl() (the command thread) are the module's
 * own, and so is the record between them (struct rtw_addba_answer, on the
 * station's entry for the class). The command queue is this: what
 * rtw_addbarsp_cmd() was asked to queue, in order, until a case says the
 * thread's turn has come (ba_thread()). What the driver would accept, the
 * window and the answer's frame are recorders; each of them says whether the
 * class's queue lock was held where the driver's own would take it, or must
 * not find it taken.
 */
#define BA_QUEUE 8
static struct {
	int accept;			/* rtw_rx_ampdu_is_accept() */
	u8 size, sta_limit;		/* rtw_rx_ampdu_size(), rx_ampdu_size_sta_limit() */
	int fail;			/* the queue takes no command */
	int queued, lost;		/* commands that wait; commands the queue of the test had no room for */
	struct addBaRsp_parm q[BA_QUEUE];
	int queued_locked;		/* commands queued under the class's lock */
	int begins, begin_unlocked;	/* rtw_rx_reorder_begin(): calls; of them, outside the class's lock */
	u16 begin_seq;
	int stops, stop_locked, stop_ended;	/* rtw_rx_reorder_stop_ba(): calls; of them, under the class's lock; sessions ended */
	int stop_answers;		/* the answers that were out when the last of them came */
	int answers, waits;		/* answers sent; of them, with a wait for the ACK */
	int answer_locked;		/* answers sent under the class's lock */
	int answer_armed;		/* the class's window was on when the last answer went out */
	int tries, wait_ms;		/* what the last wait was asked for */
	u8 ans_addr[ETH_ALEN], ans_tid;
	struct rtw_addba_answer ans;	/* the last answer */
} bar;

static void ba_rx_reset(void)
{
	memset(&bar, 0, sizeof(bar));
	bar.accept = 1;
	bar.size = 64;
	bar.sta_limit = 64;
	ad.fix_rx_ampdu_size = RX_AMPDU_SIZE_INVALID;
}

/* is the queue lock of a class of @addr's entry held now? */
static int ba_tid_locked(const u8 *addr, u8 tid)
{
	struct sta_info *s = rtw_get_stainfo(sp, addr);

	return s && tid < TID_NUM && s->recvreorder_ctrl[tid].pending_recvframe_queue.lock != 0;
}

/* asked once by every request that reaches process_addba_req() and finds its sender's entry */
bool rtw_rx_ampdu_is_accept(_adapter *adapter)
{
	act.addba_req++;
	return bar.accept != 0;
}
u8 rtw_rx_ampdu_size(_adapter *adapter) { return bar.size; }
u8 rx_ampdu_size_sta_limit(_adapter *adapter, struct sta_info *sta) { return bar.sta_limit; }

u8 rtw_addbarsp_cmd(_adapter *padapter, u8 *addr, u16 tid)
{
	if (ba_tid_locked(addr, (u8)tid))
		bar.queued_locked++;
	if (bar.fail)
		return _FAIL;
	memcpy(act.addba_addr, addr, ETH_ALEN);
	if (bar.queued == BA_QUEUE) {
		bar.lost++;
		return _SUCCESS;
	}
	memset(&bar.q[bar.queued], 0, sizeof(bar.q[0]));
	bar.q[bar.queued].tid = tid;
	memcpy(bar.q[bar.queued].addr, addr, ETH_ALEN);
	bar.queued++;
	return _SUCCESS;
}

void rtw_rx_reorder_begin(struct recv_reorder_ctrl *preorder_ctrl, u16 ssn)
{
	bar.begins++;
	bar.begin_seq = ssn;
	if (!preorder_ctrl->pending_recvframe_queue.lock)
		bar.begin_unlocked++;
	preorder_ctrl->indicate_seq = ssn;
	preorder_ctrl->enable = _TRUE;
}

/* as the driver's: it takes the class's lock itself, and ends only the agreement it was given */
int rtw_rx_reorder_stop_ba(_adapter *adapter, struct sta_info *sta, u8 tid, u32 session, u32 gen, int forget_size)
{
	struct recv_reorder_ctrl *c = &sta->recvreorder_ctrl[tid];

	bar.stops++;
	bar.stop_answers = bar.answers;
	if (c->pending_recvframe_queue.lock)
		bar.stop_locked++;
	if (!rtw_sta_session_same(sta->session, session) || c->ba_gen != gen)
		return 0;
	c->enable = _FALSE;
	bar.stop_ended++;
	return 1;
}

static void ba_answer(const u8 *ra, u8 tid, const struct rtw_addba_answer *ans)
{
	struct sta_info *s = rtw_get_stainfo(sp, ra);

	bar.answers++;
	if (ba_tid_locked(ra, tid))
		bar.answer_locked++;
	bar.answer_armed = s && tid < TID_NUM && s->recvreorder_ctrl[tid].enable == _TRUE;
	memcpy(bar.ans_addr, ra, ETH_ALEN);
	bar.ans_tid = tid;
	bar.ans = *ans;
}

void issue_addba_rsp(_adapter *adapter, unsigned char *ra, u8 tid, struct rtw_addba_answer *ans)
{
	ba_answer(ra, tid, ans);
}

/* the answer with a wait for its ACK: the command thread sleeps in it */
u8 issue_addba_rsp_wait_ack(_adapter *adapter, unsigned char *ra, u8 tid, struct rtw_addba_answer *ans, int try_cnt, int wait_ms)
{
	ba_answer(ra, tid, ans);
	bar.waits++;
	bar.tries = try_cnt;
	bar.wait_ms = wait_ms;
	return _SUCCESS;
}

/* the command thread's turn: the first @n commands that wait, in order, each through its handler */
static void ba_thread_n(int n)
{
	struct addBaRsp_parm parm;
	int i;

	if (n > bar.queued)
		n = bar.queued;
	for (i = 0; i < n; i++) {
		parm = bar.q[i];
		CHECK(add_ba_rsp_hdl(&ad, (unsigned char *)&parm) == H2C_SUCCESS, "the handler of an ADDBA request's answer failed its command");
	}
	memmove(&bar.q[0], &bar.q[n], (size_t)(bar.queued - n) * sizeof(bar.q[0]));
	bar.queued -= n;
}

static void ba_thread(void)
{
	ba_thread_n(bar.queued);
}
void rtw_rx_reorder_stop(_adapter *adapter, struct recv_reorder_ctrl *preorder_ctrl) { act.reorder_stop++; }

/* the data path's request for aggregation (rtw_issue_addbareq_cmd()) queues its command here: @fail, it cannot */
static struct {
	int calls, fail;
	u8 tid;
} addbareq;
u8 rtw_addbareq_cmd(_adapter *padapter, u8 tid, u8 *addr)
{
	addbareq.calls++;
	addbareq.tid = tid;
	return addbareq.fail ? _FAIL : _SUCCESS;
}
void update_beacon(_adapter *padapter, u8 ie_id, u8 *oui, u8 tx, u8 flags)
{
	act.beacon++;
	if (ie_id == _HT_ADD_INFO_IE_)
		act.htinfo++;
	if (tx)
		act.sent++;
}
int rtw_ht_operation_update(_adapter *padapter) { return act.op_mode_changes; }
bool rtw_tim_map_is_set(_adapter *padapter, const u8 *map, u8 id)
{
	return id / 8 < (int)sizeof(padapter->stapriv.tim_bitmap) && (map[id / 8] & (1 << (id % 8)));
}
void associated_stainfo_update(_adapter *padapter, struct sta_info *psta, u32 sta_info_type) { act.sta_update++; }

/*
 * A block ack action to this adapter: category 3, the action, and three of the
 * bytes the handler reads behind it. b2: the dialog token of an ADDBA
 * response. b3: the low byte of an ADDBA response's
 * status, or the byte of a DELBA that holds its initiator bit (0x08) and
 * TID. b5: the byte of an ADDBA response that holds its TID.
 */
static void rx_back_tok(const u8 *ta, u8 action, u8 b2, u8 b3, u8 b5)
{
	u8 f[24 + 9] = { 0xd0 };
	union recv_frame rf;

	memcpy(f + 4, ad.mac_addr, ETH_ALEN);
	memcpy(f + 10, ta, ETH_ALEN);
	memcpy(f + 16, ad.mlmepriv.bssid, ETH_ALEN);
	f[24] = RTW_WLAN_CATEGORY_BACK;
	f[25] = action;
	f[24 + 2] = b2;
	f[24 + 3] = b3;
	f[24 + 5] = b5;
	memset(&rf, 0, sizeof(rf));
	rf.u.hdr.rx_data = f;
	rf.u.hdr.len = sizeof(f);
	OnAction_back(&ad, &rf);
}

static void rx_back(const u8 *ta, u8 action, u8 b3, u8 b5)
{
	rx_back_tok(ta, action, 0, b3, b5);
}

/* an ADDBA response of @ta: its dialog token, its status, the class it names and its A-MSDU bit */
static void rx_addba_rsp(const u8 *ta, u8 token, u8 status, u8 tid, u8 amsdu)
{
	rx_back_tok(ta, RTW_WLAN_ACTION_ADDBA_RESP, token, status, (u8)(tid << 2 | amsdu));
}

/*
 * An ADDBA request of ours for a class goes out to a station, as the driver
 * sends one: the data path marks the class and queues the request
 * (rtw_issue_addbareq_cmd()), an AP's check of a silent station marks it
 * and sends at once (expire_timeout_chk()), and the builder of the frame
 * (issue_action_ba()) says with which token it goes out
 * (rtw_addba_req_sent()). @marked: the mark is still there when the frame is
 * built; the retry timer of another class's request may have taken it.
 */
static void ba_request(struct sta_info *sta, u8 tid, u8 token, int marked)
{
	if (marked)
		rtw_addba_req_queued(&sta->htpriv.candidate_tid_bitmap, sta->htpriv.addba_req_token, tid);
	rtw_addba_req_sent(&sta->htpriv.candidate_tid_bitmap, sta->htpriv.addba_req_token, tid, token);
}

/* the retry timer gives up (addba_timer_hdl()): no class of the station waits any more */
static void ba_timer_gives_up(struct sta_info *sta)
{
	sta->htpriv.candidate_tid_bitmap = 0;
}

/* what an ADDBA response can change in a station's entry */
struct ba_state {
	u8 agg, waiting, amsdu;
	u32 state;
	int expire_to;
};

static struct ba_state ba_snap(const struct sta_info *sta)
{
	struct ba_state b = { sta->htpriv.agg_enable_bitmap, sta->htpriv.candidate_tid_bitmap, sta->htpriv.tx_amsdu_enable,
			      sta->state, sta->expire_to };

	return b;
}

static int ba_same(const struct sta_info *sta, const struct ba_state *b)
{
	return sta->htpriv.agg_enable_bitmap == b->agg && sta->htpriv.candidate_tid_bitmap == b->waiting
	       && sta->htpriv.tx_amsdu_enable == b->amsdu && sta->state == b->state && sta->expire_to == b->expire_to;
}

/*
 * A 20/40 coexistence report (a public action) to this adapter: the
 * coexistence element with the bits of its information byte, and with ch an
 * intolerant channel report behind it (an operating class and channel ch).
 * The frame is in a buffer of its own size; the handler is told len bytes,
 * the frame's own length when len is 0.
 */
static void rx_coex(const u8 *ta, u8 bits, u8 ch, uint len)
{
	u8 f[24 + 9] = { 0xd0 };
	uint n = ch ? 24 + 9 : 24 + 5;
	u8 *b;

	memcpy(f + 4, ad.mac_addr, ETH_ALEN);
	memcpy(f + 10, ta, ETH_ALEN);
	memcpy(f + 16, ad.mlmepriv.bssid, ETH_ALEN);
	f[24] = 4;
	f[26] = EID_BSSCoexistence;
	f[27] = 1;
	f[28] = bits;
	if (ch) {
		f[29] = EID_BSSIntolerantChlReport;
		f[30] = 2;
		f[31] = 81;
		f[32] = ch;
	}
	b = malloc(n);
	memcpy(b, f, n);
	rtw_process_public_act_bsscoex(&ad, b, len ? len : n);
	free(b);
}
#define COEX_INTOL RTW_WLAN_20_40_BSS_COEX_40MHZ_INTOL
#define COEX_20MHZ RTW_WLAN_20_40_BSS_COEX_20MHZ_WIDTH_REQ

/*
 * An AP takes these action frames only from an entry that is associated.
 * One open-system Authentication frame makes an entry. An ADDBA response in
 * its name met the test of a station that is being checked for life, whose
 * bit of the state is, in such an entry, the mark of its authentication: the
 * response took the authentication back, and the station's association
 * request was then answered as a class 2 frame.
 */
static void test_action_needs_an_association(void)
{
	struct sta_info *c;

	world();
	ad.mlmeextpriv.mlmext_info.HT_enable = 1;
	memset(&act, 0, sizeof(act));
	ba_rx_reset();
	rx_auth(STA_C, 0, 1);
	c = rtw_get_stainfo(sp, STA_C);
	CHECK(c && ON_AUTH(c) && (c->state & WIFI_FW_AUTH_SUCCESS) && c->expire_to == sp->assoc_to,
	      "authenticated station: no entry on the authentication list with its expiry");
	if (!c)
		return;

	/* the answer to a request, which an associated station's would be taken as */
	ba_request(c, 0, 0x11, 1);
	rx_addba_rsp(STA_C, 0x11, 0, 0, 0);
	CHECK((c->state & WIFI_FW_AUTH_SUCCESS) && c->expire_to == sp->assoc_to,
	      "authenticated, not associated: an ADDBA response took the authentication back (state %#x, expiry %d)", c->state, c->expire_to);
	CHECK(c->htpriv.agg_enable_bitmap == 0, "authenticated, not associated: an ADDBA response enabled aggregation (%#x)", c->htpriv.agg_enable_bitmap);
	c->htpriv.candidate_tid_bitmap = 0;
	rx_back(STA_C, RTW_WLAN_ACTION_ADDBA_REQ, 0, 0);
	CHECK(act.addba_req == 0, "authenticated, not associated: an ADDBA request processed (%d)", act.addba_req);
	rx_back(STA_C, RTW_WLAN_ACTION_DELBA, 0x08, 0);
	CHECK(act.reorder_stop == 0, "authenticated, not associated: a DELBA stopped a reordering window (%d)", act.reorder_stop);

	/* and its association request is taken, as it is without those frames */
	rx_assoc(STA_C, 0);
	CHECK(asoc.rsp == 1 && asoc.rsp_status == _STATS_SUCCESSFUL_ && asoc.deauth == 0 && rtw_ap_sta_associated(c),
	      "association after the action frames: not taken (status %u, deauth %d, state %#x)", asoc.rsp_status, asoc.deauth, c->state);

	/* associated: the same frames are the station's */
	rx_back(STA_C, RTW_WLAN_ACTION_ADDBA_REQ, 0, 0);
	CHECK(act.addba_req == 1 && !memcmp(act.addba_addr, STA_C, ETH_ALEN), "associated: an ADDBA request not processed (%d)", act.addba_req);
	ba_request(c, 0, 0x12, 1);
	rx_addba_rsp(STA_C, 0x12, 0, 0, 0);
	CHECK(c->htpriv.agg_enable_bitmap == 1, "associated: an ADDBA response not taken (%#x)", c->htpriv.agg_enable_bitmap);
	rx_back(STA_C, RTW_WLAN_ACTION_DELBA, 0x08, 0);
	CHECK(act.reorder_stop == 1, "associated: a DELBA not taken (%d)", act.reorder_stop);

	/* the association ended and the entry waits to be freed: no station any more */
	c->state &= ~_FW_LINKED;
	rx_back(STA_C, RTW_WLAN_ACTION_ADDBA_REQ, 0, 0);
	CHECK(act.addba_req == 1, "association ended: an ADDBA request processed (%d)", act.addba_req);
	table_ok("action frames by association");

	/* a station side is not asked an AP's question: the entry of its AP has _FW_LINKED alone (update_sta_info()) */
	world();
	ad.mlmeextpriv.mlmext_info.HT_enable = 1;
	ad.mlmeextpriv.mlmext_info.state = 0x02 | WIFI_FW_ASSOC_SUCCESS; /* _HW_STATE_STATION_ */
	ad.mlmepriv.fw_state = WIFI_ASOC_STATE | WIFI_STATION_STATE;
	memcpy(ad.mlmepriv.bssid, STA_A, ETH_ALEN);
	memset(&act, 0, sizeof(act));
	ba_rx_reset();
	c = rtw_alloc_stainfo(sp, STA_A);
	CHECK(c != NULL, "station side: the AP's entry");
	if (c) {
		c->state = _FW_LINKED;
		rx_back(STA_A, RTW_WLAN_ACTION_ADDBA_REQ, 0, 0);
		CHECK(act.addba_req == 1, "station side: an ADDBA request of its AP not processed (%d)", act.addba_req);
	}
}

/*
 * A peer of a block ack exchange, in each role: an AP's associated station
 * (@role 0), and the AP of a station (@role 1). Its address goes to @peer.
 */
static struct sta_info *ba_world(int role, const u8 **peer)
{
	struct sta_info *c;

	world();
	ad.mlmeextpriv.mlmext_info.HT_enable = 1;
	ad.registrypriv.tx_ampdu_amsdu = 2;	/* the default: A-MSDU in an A-MPDU as the response says */
	memset(&act, 0, sizeof(act));
	ba_rx_reset();
	if (role == 0) {
		*peer = STA_C;
		rx_auth(STA_C, 0, 1);
		rx_assoc(STA_C, 0);
		c = rtw_get_stainfo(sp, STA_C);
		CHECK(c && rtw_ap_sta_associated(c) && !(c->state & WIFI_STA_ALIVE_CHK_STATE), "AP: no associated station to exchange with");
		return c;
	}
	*peer = STA_A;
	ad.mlmeextpriv.mlmext_info.state = 0x02 | WIFI_FW_ASSOC_SUCCESS; /* _HW_STATE_STATION_ */
	ad.mlmepriv.fw_state = WIFI_ASOC_STATE | WIFI_STATION_STATE;
	memcpy(ad.mlmepriv.bssid, STA_A, ETH_ALEN);
	c = rtw_alloc_stainfo(sp, STA_A);
	CHECK(c != NULL, "station: no entry of its AP");
	if (c)
		c->state = _FW_LINKED;
	return c;
}

/*
 * An ADDBA request of @ta for a class, through the handler: its dialog token,
 * its timeout and its starting sequence number. It asks for an immediate
 * block ack with 64 buffers (ba_req_para() is what its parameter set reads).
 */
static u16 ba_req_para(u8 tid)
{
	return (u16)(0x1002 | tid << 2);
}

static void rx_addba_req(const u8 *ta, u8 token, u8 tid, u16 timeout, u16 ssn)
{
	u8 f[24 + 9] = { 0xd0 };
	union recv_frame rf;

	memcpy(f + 4, ad.mac_addr, ETH_ALEN);
	memcpy(f + 10, ta, ETH_ALEN);
	memcpy(f + 16, ad.mlmepriv.bssid, ETH_ALEN);
	f[24] = RTW_WLAN_CATEGORY_BACK;
	f[25] = RTW_WLAN_ACTION_ADDBA_REQ;
	f[26] = token;
	f[27] = (u8)ba_req_para(tid);
	f[28] = (u8)(ba_req_para(tid) >> 8);
	f[29] = (u8)timeout;
	f[30] = (u8)(timeout >> 8);
	f[31] = (u8)(ssn << 4);
	f[32] = (u8)(ssn >> 4);
	memset(&rf, 0, sizeof(rf));
	rf.u.hdr.rx_data = f;
	rf.u.hdr.len = sizeof(f);
	OnAction_back(&ad, &rf);
}

/* what the handler of an answer may change in a class's reordering state */
struct ba_win {
	u8 enable, ampdu_size, pending;
	u16 indicate_seq;
	u32 ba_gen;
};

static struct ba_win ba_win_snap(const struct recv_reorder_ctrl *rc)
{
	struct ba_win w = { rc->enable, rc->ampdu_size, rc->addba_rsp.pending, rc->indicate_seq, rc->ba_gen };

	return w;
}

static int ba_win_same(const struct recv_reorder_ctrl *rc, const struct ba_win *w)
{
	return rc->enable == w->enable && rc->ampdu_size == w->ampdu_size && rc->addba_rsp.pending == w->pending
	       && rc->indicate_seq == w->indicate_seq && rc->ba_gen == w->ba_gen;
}

/* what happens at the class's lock in two of the cases below (enter_hook) */
static const u8 *ba_hook_peer;
static struct sta_info *ba_hook_sta;
static int ba_hook_role;

static void ba_a_request_comes_again(void)
{
	rx_addba_req(ba_hook_peer, 0x92, 7, 91, 0x901);
}

static void ba_the_association_ends(void)
{
	rtw_sta_session_restart(&ad, ba_hook_sta, ba_hook_role == 0);
}

/*
 * The answer to a peer's ADDBA request goes out from a command
 * (add_ba_rsp_hdl()), which runs between the steps of a scan too. While the
 * radio is away from the operating channel it sends nothing and arms
 * nothing, and it takes the answer all the same: the peer, which got no
 * answer, asks again, and that request queues a command again and is
 * answered on the operating channel. A request of a session that runs
 * keeps its window either way.
 */
static void test_addba_answer_away_from_the_channel(void)
{
	static const char *const who[] = { "AP", "station" };
	struct recv_reorder_ctrl *rc;
	struct sta_info *c;
	const u8 *peer;
	int role;

	for (role = 0; role < 2; role++) {
		c = ba_world(role, &peer);
		if (!c)
			continue;
		rc = &c->recvreorder_ctrl[5];
		rx_addba_req(peer, 0x31, 5, 0x1234, 0x0abc);
		CHECK(bar.queued == 1 && rc->addba_rsp.pending, "%s: the request queued no command", who[role]);

		radio_away = 1;
		ba_thread();
		radio_away = 0;
		CHECK(bar.answers == 0 && bar.begins == 0 && rc->enable != _TRUE && !rc->addba_rsp.pending,
		      "%s: away from the channel: answered (%d), window armed (%d) or the answer left waiting (%d)",
		      who[role], bar.answers, bar.begins, rc->addba_rsp.pending);

		rx_addba_req(peer, 0x32, 5, 0x1234, 0x0abc);
		CHECK(bar.queued == 1, "%s: the peer's next request queued no command (%d)", who[role], bar.queued);
		ba_thread();
		CHECK(bar.answers == 1 && bar.ans.status == 0 && bar.ans.token == 0x32 && rc->enable == _TRUE,
		      "%s: back on the channel: not answered (%d, status %u, token %#x) or window not armed",
		      who[role], bar.answers, bar.ans.status, bar.ans.token);
		table_ok("ADDBA answer away");
	}
}

/*
 * The ADDBA request of our own goes out from a command the data path queued
 * (add_ba_hdl()), which runs between the steps of a scan too. While the
 * radio is away from the operating channel it sends no request and arms no
 * retry timer, and the class is no longer marked as waiting, as when the
 * command finds no link to ask on: the data path asks again with its next
 * frame. Back on the channel the command sends the request and arms the
 * timer, as before.
 */
static struct { int req, timer; u8 tid; } own;
void issue_addba_req(_adapter *adapter, unsigned char *ra, u8 tid) { own.req++; own.tid = tid; }
bool rtw_sta_set_timer(_adapter *padapter, struct sta_info *psta, const u8 *addr, _timer *timer, u32 *session, u32 ms)
{
	own.timer++;
	return _TRUE;
}

static void test_addba_own_request_away_from_the_channel(void)
{
	static const char *const who[] = { "AP", "station" };
	struct addBaReq_parm parm;
	struct sta_info *c;
	const u8 *peer;
	int role;

	for (role = 0; role < 2; role++) {
		c = ba_world(role, &peer);
		if (!c)
			continue;
		memset(&own, 0, sizeof(own));
		memset(&parm, 0, sizeof(parm));
		memcpy(parm.addr, peer, ETH_ALEN);
		parm.tid = 3;
		rtw_addba_req_queued(&c->htpriv.candidate_tid_bitmap, c->htpriv.addba_req_token, 3);

		radio_away = 1;
		CHECK(add_ba_hdl(&ad, (unsigned char *)&parm) == H2C_SUCCESS, "%s: the command failed away", who[role]);
		radio_away = 0;
		CHECK(own.req == 0 && own.timer == 0 && !(c->htpriv.candidate_tid_bitmap & BIT(3)),
		      "%s: away from the channel: request sent (%d), timer armed (%d) or the class left waiting (%#x)",
		      who[role], own.req, own.timer, c->htpriv.candidate_tid_bitmap);

		rtw_addba_req_queued(&c->htpriv.candidate_tid_bitmap, c->htpriv.addba_req_token, 3);
		CHECK(add_ba_hdl(&ad, (unsigned char *)&parm) == H2C_SUCCESS, "%s: the command failed", who[role]);
		CHECK(own.req == 1 && own.tid == 3 && own.timer == 1 && (c->htpriv.candidate_tid_bitmap & BIT(3)),
		      "%s: back on the channel: request not sent (%d), timer not armed (%d) or the class not waiting (%#x)",
		      who[role], own.req, own.timer, c->htpriv.candidate_tid_bitmap);
		table_ok("own ADDBA request away");
	}
}

/*
 * One answer waits per peer and class, and one command sends it. Every ADDBA
 * request of a peer queued a command of its own before, with no look at
 * whether the answer for that peer and class waited already, and each command
 * held the command thread asleep for an ACK the module's build cannot learn
 * of: requests that came faster than the thread answered them grew its queue
 * without bound, and everything else the thread does waited behind them.
 *
 * Now: a request for a class whose answer waits queues nothing and replaces
 * what the answer is built from, so the one answer is the last request's; the
 * handler takes the answer under the class's lock and a command that finds
 * none does nothing; the answer ends with the association; a command that
 * could not be queued leaves nothing behind; and the thread does not wait
 * for the ACK in a build without CONFIG_XMIT_ACK (with it, it does: the
 * second binary).
 *
 * What must stay as it is: one request gives one answer with the fields the
 * request and the driver's limits give it, an accepted request arms its
 * window before the answer goes out, a request for a session that runs is
 * answered again and leaves the window where it is, and a refusal ends a
 * running session after its answer.
 */
static void test_addba_request_one_answer_pending(void)
{
	static const char *const who[] = { "AP", "station" };
	struct recv_reorder_ctrl *rc;
	struct addBaRsp_parm left;
	struct sta_info *c;
	struct ba_win was;
	const u8 *peer;
	int role, n;

	for (role = 0; role < 2; role++) {
		c = ba_world(role, &peer);
		if (!c)
			continue;

		/* one request: one command for its peer and class, nothing done on the RX path */
		rc = &c->recvreorder_ctrl[5];
		bar.sta_limit = 32;
		rx_addba_req(peer, 0x31, 5, 0x1234, 0x0abc);
		CHECK(act.addba_req == 1 && bar.queued == 1 && bar.q[0].tid == 5 && !memcmp(bar.q[0].addr, peer, ETH_ALEN) && rc->addba_rsp.pending,
		      "%s: a request queued no command for its peer and class (processed %d, queued %d, pending %u)", who[role], act.addba_req,
		      bar.queued, rc->addba_rsp.pending);
		CHECK(bar.answers == 0 && bar.begins == 0 && rc->enable == _FALSE && rc->ba_gen == 0,
		      "%s: a request was answered, or its window armed, before its command ran (answers %d, begun %d)", who[role], bar.answers, bar.begins);
		/* the command's turn: one answer with the request's fields, the window armed before it */
		ba_thread();
		CHECK(bar.answers == 1 && bar.ans_tid == 5 && !memcmp(bar.ans_addr, peer, ETH_ALEN),
		      "%s: one request did not give one answer to its peer for its class (answers %d, class %u)", who[role], bar.answers, bar.ans_tid);
		CHECK(bar.ans.status == 0 && bar.ans.size == 32 && bar.ans.token == 0x31 && bar.ans.para == ba_req_para(5)
		      && bar.ans.timeout == 0x1234 && bar.ans.start_seq == 0x0abc,
		      "%s: the answer's fields are not the request's (status %u, size %u, token %#x, parameters %#x, timeout %#x, start %#x)", who[role],
		      bar.ans.status, bar.ans.size, bar.ans.token, bar.ans.para, bar.ans.timeout, bar.ans.start_seq);
		CHECK(bar.begins == 1 && bar.begin_seq == 0x0abc && bar.answer_armed && rc->enable == _TRUE && rc->ba_gen == 1 && rc->ampdu_size == 32,
		      "%s: an accepted request did not arm its window before the answer (begun %d at %#x, armed at the answer %d, agreement %u)", who[role],
		      bar.begins, bar.begin_seq, bar.answer_armed, rc->ba_gen);
		CHECK(!rc->addba_rsp.pending && bar.stops == 0 && bar.queued == 0, "%s: an answered request left its answer pending, or stopped a window (%u, %d)",
		      who[role], rc->addba_rsp.pending, bar.stops);
#ifdef SHIM_XMIT_ACK
		CHECK(bar.waits == 1 && bar.tries == 3 && bar.wait_ms == 50, "%s: a build with the ACK's report did not wait for it as before (%d waits, %d tries, %d ms)",
		      who[role], bar.waits, bar.tries, bar.wait_ms);
#else
		CHECK(bar.waits == 0, "%s: the command thread waited for an ACK this build cannot learn of (%d)", who[role], bar.waits);
#endif
		bar.sta_limit = 64;

		/* requests again while the answer waits: no command of their own, and the one answer is the last request's */
		rc = &c->recvreorder_ctrl[2];
		rx_addba_req(peer, 0x41, 2, 100, 0x100);
		rx_addba_req(peer, 0x42, 2, 200, 0x200);
		rx_addba_req(peer, 0x43, 2, 300, 0x300);
		CHECK(act.addba_req == 4 && bar.queued == 1, "%s: requests for a class whose answer waits queued commands of their own (processed %d, queued %d)",
		      who[role], act.addba_req, bar.queued);
		ba_thread();
		CHECK(bar.answers == 2 && bar.ans_tid == 2 && bar.ans.token == 0x43 && bar.ans.timeout == 300 && bar.ans.start_seq == 0x300 && bar.ans.size == 64
		      && bar.begins == 2 && bar.begin_seq == 0x300 && rc->indicate_seq == 0x300,
		      "%s: the answer that waited is not the last request's (answers %d, token %#x, timeout %u, start %#x, window at %#x)", who[role],
		      bar.answers, bar.ans.token, bar.ans.timeout, bar.ans.start_seq, rc->indicate_seq);

		/* a command with nothing pending, as one left from before is: nothing sent, nothing changed */
		was = ba_win_snap(rc);
		memset(&left, 0, sizeof(left));
		left.tid = 2;
		memcpy(left.addr, peer, ETH_ALEN);
		add_ba_rsp_hdl(&ad, (unsigned char *)&left);
		CHECK(bar.answers == 2 && bar.begins == 2 && bar.stops == 0 && ba_win_same(rc, &was),
		      "%s: a command with nothing pending answered, or changed its class (answers %d, begun %d, stopped %d, agreement %u)", who[role],
		      bar.answers, bar.begins, bar.stops, rc->ba_gen);
		/* nor does one for an address that has no entry */
		memcpy(left.addr, STA_D, ETH_ALEN);
		add_ba_rsp_hdl(&ad, (unsigned char *)&left);
		CHECK(bar.answers == 2 && bar.begins == 2 && bar.stops == 0, "%s: a command for a station that has no entry answered (answers %d)", who[role], bar.answers);

		/* the answer went out, so the next request queues again; its session runs: answered again, the window stays */
		rx_addba_req(peer, 0x44, 2, 301, 0x900);
		CHECK(bar.queued == 1, "%s: the request after an answer went out queued no command (queued %d, pending %u)", who[role], bar.queued,
		      rc->addba_rsp.pending);
		ba_thread();
		CHECK(bar.answers == 3 && bar.ans.token == 0x44 && bar.ans.status == 0 && bar.begins == 2 && rc->enable == _TRUE && rc->indicate_seq == 0x300
		      && rc->ba_gen == 2,
		      "%s: a request for a session that runs: not answered again, or its window moved (answers %d, token %#x, begun %d, window at %#x, agreement %u)",
		      who[role], bar.answers, bar.ans.token, bar.begins, rc->indicate_seq, rc->ba_gen);

		/* two classes wait at once, the last of the sixteen among them: a command and an answer each, with its own request's token */
		rx_addba_req(peer, 0x51, 1, 11, 0x011);
		rx_addba_req(peer, 0x52, 15, 12, 0x012);
		CHECK(bar.queued == 2 && bar.q[0].tid == 1 && bar.q[1].tid == 15, "%s: two classes did not queue a command each (%d)", who[role], bar.queued);
		ba_thread_n(1);
		CHECK(bar.answers == 4 && bar.ans_tid == 1 && bar.ans.token == 0x51 && bar.ans.timeout == 11 && bar.ans.para == ba_req_para(1)
		      && c->recvreorder_ctrl[15].addba_rsp.pending,
		      "%s: the answer for class 1 is not its own request's (answers %d, class %u, token %#x)", who[role], bar.answers, bar.ans_tid, bar.ans.token);
		ba_thread();
		CHECK(bar.answers == 5 && bar.ans_tid == 15 && bar.ans.token == 0x52 && bar.ans.start_seq == 0x012 && c->recvreorder_ctrl[15].enable == _TRUE,
		      "%s: the answer for class 15 is not its own request's (answers %d, class %u, token %#x)", who[role], bar.answers, bar.ans_tid, bar.ans.token);

		/* a refused request is answered with the refusal and arms nothing; for a session that runs, it ends it, after the answer */
		rc = &c->recvreorder_ctrl[5];
		n = bar.begins;
		bar.accept = 0;
		rx_addba_req(peer, 0xa1, 5, 0, 0xa00);
		ba_thread();
		CHECK(bar.answers == 6 && bar.ans_tid == 5 && bar.ans.status == 37 && bar.ans.token == 0xa1 && bar.begins == n && rc->ba_gen == 1,
		      "%s: a refused request: not answered with the refusal, or a window armed (answers %d, status %u, begun %d)", who[role], bar.answers,
		      bar.ans.status, bar.begins - n);
		CHECK(bar.stops == 1 && bar.stop_ended == 1 && bar.stop_answers == 6 && rc->enable == _FALSE,
		      "%s: a refusal did not end the session that ran, after its answer (stops %d, ended %d, answers out %d)", who[role], bar.stops,
		      bar.stop_ended, bar.stop_answers);
		bar.accept = 1;

		/* the association ends while an answer waits: the answer ends with it, and the next one's first request queues a command */
		rc = &c->recvreorder_ctrl[6];
		rx_addba_req(peer, 0x61, 6, 60, 0x600);
		CHECK(bar.queued == 1 && rc->addba_rsp.pending, "%s: a request for class 6 queued no command (%d)", who[role], bar.queued);
		rtw_sta_session_restart(&ad, c, role == 0);
		CHECK(!rc->addba_rsp.pending, "%s: the end of the association left an answer pending", who[role]);
		rx_addba_req(peer, 0x62, 6, 61, 0x601);
		CHECK(bar.queued == 2 && rc->addba_rsp.pending, "%s: the first request of the next association queued no command (queued %d, pending %u)", who[role],
		      bar.queued, rc->addba_rsp.pending);
		/* the command left from the association before and the new one: one answer between them, the new request's */
		ba_thread();
		CHECK(bar.answers == 7 && bar.ans_tid == 6 && bar.ans.token == 0x62 && bar.ans.start_seq == 0x601 && !rc->addba_rsp.pending,
		      "%s: a command left from the association before and the next one's did not give one answer, the new request's (answers %d, token %#x)",
		      who[role], bar.answers, bar.ans.token);

		/* a command that cannot be queued leaves no answer pending: the next request queues one */
		rc = &c->recvreorder_ctrl[4];
		bar.fail = 1;
		rx_addba_req(peer, 0x81, 4, 80, 0x800);
		CHECK(bar.queued == 0 && !rc->addba_rsp.pending, "%s: a command that could not be queued left its answer pending (queued %d, pending %u)",
		      who[role], bar.queued, rc->addba_rsp.pending);
		bar.fail = 0;
		rx_addba_req(peer, 0x82, 4, 81, 0x801);
		CHECK(bar.queued == 1, "%s: the request after one whose command could not be queued queued none (%d)", who[role], bar.queued);
		ba_thread();
		CHECK(bar.answers == 8 && bar.ans_tid == 4 && bar.ans.token == 0x82, "%s: the request after one whose command could not be queued got no answer of its own (answers %d, token %#x)",
		      who[role], bar.answers, bar.ans.token);

		/* a request comes again as the command reaches the class's lock: the answer is taken under it, so it is that request's, and no command is left */
		rc = &c->recvreorder_ctrl[7];
		rx_addba_req(peer, 0x91, 7, 90, 0x900);
		ba_hook_peer = peer;
		enter_hook_at = &rc->pending_recvframe_queue.lock;
		enter_hook = ba_a_request_comes_again;
		ba_thread();
		CHECK(enter_hook == NULL && enter_hook_at == NULL && bar.answers == 9 && bar.ans.token == 0x92 && bar.ans.start_seq == 0x901 && bar.queued == 0
		      && !rc->addba_rsp.pending,
		      "%s: a request that came as its class's answer was taken: the answer is not its own, or a command is left (answers %d, token %#x, queued %d, pending %u)",
		      who[role], bar.answers, bar.ans.token, bar.queued, rc->addba_rsp.pending);

		/* the association ends between a request's lookup and the class's lock: nothing is stored behind the end, nothing queued */
		rc = &c->recvreorder_ctrl[0];
		ba_hook_sta = c;
		ba_hook_role = role;
		enter_hook_at = &rc->pending_recvframe_queue.lock;
		enter_hook = ba_the_association_ends;
		rx_addba_req(peer, 0xb1, 0, 0, 0xb00);
		CHECK(enter_hook == NULL && enter_hook_at == NULL && bar.queued == 0 && !rc->addba_rsp.pending,
		      "%s: a request whose association ended before its answer was stored: stored, or queued (queued %d, pending %u)", who[role], bar.queued,
		      rc->addba_rsp.pending);
		/* and the request after it, of the association that began, is answered */
		rx_addba_req(peer, 0xb2, 0, 0, 0xb01);
		ba_thread();
		CHECK(bar.answers == 10 && bar.ans_tid == 0 && bar.ans.token == 0xb2, "%s: the first request of the association that began got no answer (answers %d, token %#x)",
		      who[role], bar.answers, bar.ans.token);

		/* a command is dropped unrun (the thread stops, the hardware is down): its mark goes with it, and the next request queues one */
		rc = &c->recvreorder_ctrl[3];
		rx_addba_req(peer, 0xc1, 3, 0, 0xc00);
		rx_addba_req(peer, 0xc3, 9, 0, 0xc30);
		CHECK(bar.queued == 2 && bar.q[0].tid == 3 && rc->addba_rsp.pending, "%s: a request for class 3 queued no command (%d)", who[role], bar.queued);
		rtw_addbarsp_cmd_not_run(&ad, &bar.q[0]);
		CHECK(!rc->addba_rsp.pending && c->recvreorder_ctrl[9].addba_rsp.pending && bar.answers == 10,
		      "%s: a command dropped unrun left its answer pending, or took another class's (class 3 %u, class 9 %u)", who[role],
		      rc->addba_rsp.pending, c->recvreorder_ctrl[9].addba_rsp.pending);
		bar.q[0] = bar.q[1];
		bar.queued = 1;
		rx_addba_req(peer, 0xc2, 3, 0, 0xc01);
		CHECK(bar.queued == 2 && bar.q[1].tid == 3, "%s: the request after a command was dropped unrun queued none (%d)", who[role], bar.queued);
		ba_thread();
		CHECK(bar.answers == 12 && bar.ans_tid == 3 && bar.ans.token == 0xc2 && bar.ans.start_seq == 0xc01,
		      "%s: the request after a command was dropped unrun got no answer of its own (answers %d, token %#x)", who[role], bar.answers,
		      bar.ans.token);
		/* one for a station that has no entry does nothing */
		memset(&left, 0, sizeof(left));
		left.tid = 3;
		memcpy(left.addr, STA_D, ETH_ALEN);
		rtw_addbarsp_cmd_not_run(&ad, &left);
		CHECK(bar.answers == 12 && bar.queued == 0, "%s: a dropped command for a station that has no entry sent or queued something", who[role]);

#ifdef SHIM_XMIT_ACK
		CHECK(bar.waits == bar.answers, "%s: a build with the ACK's report did not wait for every answer (%d of %d)", who[role], bar.waits, bar.answers);
#else
		CHECK(bar.waits == 0, "%s: the command thread waited for an ACK this build cannot learn of (%d of %d answers)", who[role], bar.waits, bar.answers);
#endif
		CHECK(bar.queued_locked == 0 && bar.answer_locked == 0 && bar.stop_locked == 0 && bar.begin_unlocked == 0 && bar.lost == 0,
		      "%s: a command queued, an answer sent or a session stopped under the class's lock, or a window begun outside it (%d, %d, %d, %d)", who[role],
		      bar.queued_locked, bar.answer_locked, bar.stop_locked, bar.begin_unlocked);
		table_ok("a peer's ADDBA requests");
	}
}

/*
 * An ADDBA response is the answer to a request of ours, or it changes
 * nothing. The handler took every response of the peer's address for the
 * class it named: with no request sent, with any dialog token, for a class
 * above 7 as the class its low three bits give. It set or cleared the
 * class's aggregation bit and the A-MSDU flag from it, and gave a station
 * that an AP was checking for life its expiry back.
 *
 * What must stay as it is: the answer to a request that waits switches
 * aggregation on, on both sides of a link, for a first request, for one
 * sent again after the retry timer gave up, and for one whose mark that
 * timer took before the frame was built; and the answer to an AP's probe of
 * a silent station counts as a sign of life.
 */
/*
 * The data path asks for aggregation (rtw_issue_addbareq_cmd(), the module's
 * own): it marks the class with no token yet and queues the request. The
 * answer to a request the timer gave up before is no answer while the new
 * one waits to be built; and a request that could not be queued leaves no
 * mark, or the class would never ask again (no request, no timer to clear it).
 */
static void test_addba_data_path_request(void)
{
	static const char *const who[] = { "AP", "station" };
	struct addBaReq_parm dropped;
	struct xmit_frame xf;
	struct sta_info *c;
	struct ba_state was;
	const u8 *peer;
	int role;

	for (role = 0; role < 2; role++) {
		c = ba_world(role, &peer);
		if (!c)
			continue;
		c->state |= _FW_LINKED;
		c->htpriv.ht_option = _TRUE;
		c->htpriv.ampdu_enable = _TRUE;
		ad.mlmepriv.LinkDetectInfo.NumTxOkInPeriod = 100;
		memset(&xf, 0, sizeof(xf));
		memcpy(xf.attrib.ra, peer, ETH_ALEN);
		xf.attrib.psta = c;
		xf.attrib.priority = 3;
		memset(&addbareq, 0, sizeof(addbareq));

		/* a request for class 3 is given up; the data path marks the class again */
		ba_request(c, 3, 0x23, 1);
		ba_timer_gives_up(c);
		rtw_issue_addbareq_cmd(&ad, &xf);
		CHECK(addbareq.calls == 1 && addbareq.tid == 3 && (c->htpriv.candidate_tid_bitmap & BIT(3)),
		      "%s: the data path did not ask for class 3 (queued %d, waiting %#x)", who[role], addbareq.calls, c->htpriv.candidate_tid_bitmap);
		was = ba_snap(c);
		rx_addba_rsp(peer, 0x23, 0, 3, 0);
		CHECK(ba_same(c, &was), "%s: a late answer to a given-up request was taken before the next request was built (aggregation %#x)",
		      who[role], c->htpriv.agg_enable_bitmap);
		ba_request(c, 3, 0x24, 0);
		rx_addba_rsp(peer, 0x24, 0, 3, 0);
		CHECK(c->htpriv.agg_enable_bitmap & BIT(3), "%s: the answer to the data path's request was not taken (aggregation %#x)",
		      who[role], c->htpriv.agg_enable_bitmap);

		/* a request that cannot be queued leaves no mark: the next frame asks again */
		xf.attrib.priority = 6;
		addbareq.fail = 1;
		rtw_issue_addbareq_cmd(&ad, &xf);
		CHECK(addbareq.calls == 2 && !(c->htpriv.candidate_tid_bitmap & BIT(6)),
		      "%s: a request that could not be queued left its class marked (queued %d, waiting %#x)", who[role], addbareq.calls,
		      c->htpriv.candidate_tid_bitmap);
		addbareq.fail = 0;
		rtw_issue_addbareq_cmd(&ad, &xf);
		CHECK(addbareq.calls == 3 && (c->htpriv.candidate_tid_bitmap & BIT(6)),
		      "%s: the class did not ask again after a request that could not be queued (queued %d, waiting %#x)", who[role],
		      addbareq.calls, c->htpriv.candidate_tid_bitmap);

		/* its command is dropped unrun (the thread stops, the hardware is down): the class waits for no answer, and the next frame asks again */
		memset(&dropped, 0, sizeof(dropped));
		dropped.tid = 6;
		memcpy(dropped.addr, peer, ETH_ALEN);
		rtw_addbareq_cmd_not_run(&ad, &dropped);
		CHECK(!(c->htpriv.candidate_tid_bitmap & BIT(6)) && (c->htpriv.agg_enable_bitmap & BIT(3)),
		      "%s: a request whose command was dropped unrun left its class marked, or another class changed (waiting %#x, aggregation %#x)",
		      who[role], c->htpriv.candidate_tid_bitmap, c->htpriv.agg_enable_bitmap);
		rtw_issue_addbareq_cmd(&ad, &xf);
		CHECK(addbareq.calls == 4 && (c->htpriv.candidate_tid_bitmap & BIT(6)),
		      "%s: the class did not ask again after its command was dropped unrun (queued %d, waiting %#x)", who[role], addbareq.calls,
		      c->htpriv.candidate_tid_bitmap);
		/* one for a station that has no entry does nothing */
		memcpy(dropped.addr, STA_D, ETH_ALEN);
		rtw_addbareq_cmd_not_run(&ad, &dropped);
		CHECK(c->htpriv.candidate_tid_bitmap & BIT(6), "%s: a dropped command for a station that has no entry changed another's class", who[role]);
		table_ok("the data path's ADDBA request");
	}
}

static void test_addba_response_answers_a_request(void)
{
	static const char *const who[] = { "AP", "station" };
	struct sta_info *c;
	struct ba_state was;
	const u8 *peer;
	u8 waiting = 0, tok[RTW_ADDBA_TIDS] = { 0 }, tid;
	int role;

	_Static_assert(sizeof(c->htpriv.addba_req_token) == RTW_ADDBA_TIDS, "the shim's tokens: one per class, as the driver's");

	/* the header's two functions by themselves */
	CHECK(!rtw_addba_rsp_awaited(0, tok, 0, 0), "nothing sent: a response with token 0 is an answer");
	rtw_addba_req_sent(&waiting, tok, 3, 9);
	CHECK(waiting == BIT(3) && tok[3] == 9, "a request sent: class 3 does not wait with its token (%#x, %u)", waiting, tok[3]);
	CHECK(rtw_addba_rsp_awaited(waiting, tok, 3, 9), "the answer to the request is not one");
	CHECK(!rtw_addba_rsp_awaited(waiting, tok, 3, 8), "another token is an answer");
	CHECK(!rtw_addba_rsp_awaited(waiting, tok, 2, 9), "another class is an answer");
	CHECK(!rtw_addba_rsp_awaited(waiting, tok, 3 + 8, 9), "class 11 is the answer to class 3's request");
	CHECK(!rtw_addba_rsp_awaited(0, tok, 3, 9), "a class that does not wait has an answer");
	tok[3] = 0;
	CHECK(!rtw_addba_rsp_awaited(waiting, tok, 3, 0), "an answered request has an answer with token 0");
	waiting = 0;
	for (tid = RTW_ADDBA_TIDS; tid < 16; tid++)
		rtw_addba_req_sent(&waiting, tok, tid, 9);	/* past the classes: stores nothing (the sanitizer watches tok) */
	CHECK(waiting == 0, "a request for a class above 7 made a class wait (%#x)", waiting);

	for (role = 0; role < 2; role++) {
		c = ba_world(role, &peer);
		if (!c)
			continue;

		/* no request sent: no response is an answer, whatever class and token it names */
		was = ba_snap(c);
		for (tid = 0; tid < 16; tid++) {
			rx_addba_rsp(peer, 0, 0, tid, 1);
			rx_addba_rsp(peer, 1, 0, tid, 1);
			rx_addba_rsp(peer, 0xff, 37, tid, 0);
			CHECK(ba_same(c, &was), "%s: an ADDBA response for class %u that answers no request changed the entry (aggregation %#x, A-MSDU %u)",
			      who[role], tid, c->htpriv.agg_enable_bitmap, c->htpriv.tx_amsdu_enable);
		}

		/* a first request and its answer: aggregation on, the A-MSDU flag as the answer says */
		ba_request(c, 3, 0x21, 1);
		rx_addba_rsp(peer, 0x21, 0, 3, 1);
		CHECK(c->htpriv.agg_enable_bitmap == BIT(3) && !(c->htpriv.candidate_tid_bitmap & BIT(3)) && c->htpriv.tx_amsdu_enable == _TRUE,
		      "%s: the answer to a request did not switch aggregation on (aggregation %#x, waiting %#x, A-MSDU %u)",
		      who[role], c->htpriv.agg_enable_bitmap, c->htpriv.candidate_tid_bitmap, c->htpriv.tx_amsdu_enable);

		/* the session stands; a refusal that answers nothing does not take it back, with the old token or another */
		was = ba_snap(c);
		rx_addba_rsp(peer, 0x21, 37, 3, 0);
		rx_addba_rsp(peer, 0x22, 37, 3, 0);
		CHECK(ba_same(c, &was), "%s: a refusal that answers no request switched a session's aggregation off (%#x)", who[role], c->htpriv.agg_enable_bitmap);

		/* a request waits: a response with another token is not its answer, and does not use the request up */
		ba_request(c, 0, 0x30, 1);
		was = ba_snap(c);
		rx_addba_rsp(peer, 0x31, 0, 0, 0);
		rx_addba_rsp(peer, 0, 0, 0, 0);
		CHECK(ba_same(c, &was), "%s: a response with another dialog token was taken (aggregation %#x)", who[role], c->htpriv.agg_enable_bitmap);
		rx_addba_rsp(peer, 0x30, 0, 0, 0);
		CHECK((c->htpriv.agg_enable_bitmap & BIT(0)) && !(c->htpriv.candidate_tid_bitmap & BIT(0)),
		      "%s: the answer after a response with another token was not taken (aggregation %#x)", who[role], c->htpriv.agg_enable_bitmap);

		/* nor is one for another class, class 13 for a request of class 5 among them */
		ba_request(c, 5, 0x40, 1);
		was = ba_snap(c);
		rx_addba_rsp(peer, 0x40, 0, 4, 0);
		rx_addba_rsp(peer, 0x40, 0, 5 + 8, 0);
		CHECK(ba_same(c, &was), "%s: a response for another class was taken (aggregation %#x)", who[role], c->htpriv.agg_enable_bitmap);
		rx_addba_rsp(peer, 0x40, 0, 5, 0);
		CHECK(c->htpriv.agg_enable_bitmap & BIT(5), "%s: the answer for class 5 was not taken (aggregation %#x)", who[role], c->htpriv.agg_enable_bitmap);

		/*
		 * The retry timer gives up and the next data frame asks again, with a
		 * new token: the late answer to the first request is none any more,
		 * before the second request and after it; the second one's is.
		 */
		ba_request(c, 6, 0x50, 1);
		ba_timer_gives_up(c);
		was = ba_snap(c);
		rx_addba_rsp(peer, 0x50, 0, 6, 0);
		CHECK(ba_same(c, &was), "%s: a response after the retry timer gave up was taken (aggregation %#x)", who[role], c->htpriv.agg_enable_bitmap);
		ba_request(c, 6, 0x51, 1);
		was = ba_snap(c);
		rx_addba_rsp(peer, 0x50, 0, 6, 0);
		CHECK(ba_same(c, &was), "%s: the answer to the request before was taken for the one sent again (aggregation %#x)", who[role], c->htpriv.agg_enable_bitmap);
		rx_addba_rsp(peer, 0x51, 0, 6, 0);
		CHECK(c->htpriv.agg_enable_bitmap & BIT(6), "%s: the answer to a request sent again was not taken (aggregation %#x)", who[role], c->htpriv.agg_enable_bitmap);

		/* the timer of another class's request takes the mark between the data path and the builder: the request still waits */
		c->htpriv.candidate_tid_bitmap |= BIT(7);
		ba_timer_gives_up(c);
		ba_request(c, 7, 0x60, 0);
		rx_addba_rsp(peer, 0x60, 0, 7, 0);
		CHECK(c->htpriv.agg_enable_bitmap & BIT(7), "%s: the answer to a request whose mark the timer took was not taken (aggregation %#x)",
		      who[role], c->htpriv.agg_enable_bitmap);

		/*
		 * The timer gave a request up, and the class is marked again before
		 * the next request is built (the data path queued it; an AP's check
		 * of a silent station): the mark carries no token yet, so a late
		 * answer to the request given up is no answer. The next request's
		 * answer is.
		 */
		c->htpriv.agg_enable_bitmap &= ~BIT(5);
		ba_request(c, 5, 0x45, 1);
		ba_timer_gives_up(c);
		rtw_addba_req_queued(&c->htpriv.candidate_tid_bitmap, c->htpriv.addba_req_token, 5);
		was = ba_snap(c);
		rx_addba_rsp(peer, 0x45, 0, 5, 0);
		CHECK(ba_same(c, &was), "%s: a late answer to a given-up request was taken after the class was marked again (aggregation %#x)",
		      who[role], c->htpriv.agg_enable_bitmap);
		ba_request(c, 5, 0x46, 0);
		rx_addba_rsp(peer, 0x46, 0, 5, 0);
		CHECK(c->htpriv.agg_enable_bitmap & BIT(5), "%s: the answer to the request after a given-up one was not taken (aggregation %#x)",
		      who[role], c->htpriv.agg_enable_bitmap);

		/*
		 * A refusal that is the answer: aggregation stays off and the class
		 * keeps its mark, which holds the next request off until the timer,
		 * as before. The request is answered: a second response to it, or
		 * one with token 0, is none.
		 */
		ba_request(c, 2, 0x70, 1);
		rx_addba_rsp(peer, 0x70, 37, 2, 0);
		CHECK(!(c->htpriv.agg_enable_bitmap & BIT(2)) && (c->htpriv.candidate_tid_bitmap & BIT(2)),
		      "%s: a refused request: aggregation %#x, waiting %#x", who[role], c->htpriv.agg_enable_bitmap, c->htpriv.candidate_tid_bitmap);
		was = ba_snap(c);
		rx_addba_rsp(peer, 0x70, 0, 2, 0);
		rx_addba_rsp(peer, 0, 0, 2, 0);
		CHECK(ba_same(c, &was), "%s: a second response to an answered request was taken (aggregation %#x)", who[role], c->htpriv.agg_enable_bitmap);

		/* two classes wait at once and are answered in the other order */
		ba_request(c, 1, 0x80, 1);
		ba_request(c, 4, 0x81, 1);
		rx_addba_rsp(peer, 0x81, 0, 4, 0);
		CHECK((c->htpriv.agg_enable_bitmap & (BIT(1) | BIT(4))) == BIT(4) && (c->htpriv.candidate_tid_bitmap & BIT(1)),
		      "%s: two requests, the second answered first: aggregation %#x, waiting %#x", who[role], c->htpriv.agg_enable_bitmap, c->htpriv.candidate_tid_bitmap);
		rx_addba_rsp(peer, 0x80, 0, 1, 0);
		CHECK((c->htpriv.agg_enable_bitmap & (BIT(1) | BIT(4))) == (BIT(1) | BIT(4)),
		      "%s: two requests, both answered: aggregation %#x", who[role], c->htpriv.agg_enable_bitmap);
		table_ok("ADDBA responses");
	}

	/*
	 * An AP checks a silent station for life with an ADDBA request for class
	 * 1 (expire_timeout_chk()): the answer to it is the sign of life, gives
	 * the station its expiry back and leaves the class without aggregation,
	 * as before. A response that is not the answer is no sign of life.
	 */
	c = ba_world(0, &peer);
	if (!c)
		return;
	c->expire_to = 1;
	c->state |= WIFI_STA_ALIVE_CHK_STATE;
	ba_request(c, 1, 0x90, 1);
	was = ba_snap(c);
	rx_addba_rsp(peer, 0x91, 0, 1, 0);
	rx_addba_rsp(peer, 0x90, 0, 1 + 8, 0);
	CHECK(ba_same(c, &was), "life check: a response that is not the probe's answer counted (state %#x, expiry %d)", c->state, c->expire_to);
	rx_addba_rsp(peer, 0x90, 0, 1, 0);
	CHECK(!(c->state & WIFI_STA_ALIVE_CHK_STATE) && c->expire_to == sp->expire_to && rtw_ap_sta_associated(c),
	      "life check: the probe's answer did not count (state %#x, expiry %d)", c->state, c->expire_to);
	CHECK(c->htpriv.agg_enable_bitmap == 0 && c->htpriv.candidate_tid_bitmap == 0,
	      "life check: the probe's answer left aggregation %#x, waiting %#x", c->htpriv.agg_enable_bitmap, c->htpriv.candidate_tid_bitmap);

	/* a sleeping station is checked by its TIM bit, with no request: no ADDBA response is the sign of life */
	c->expire_to = 5;
	c->state |= WIFI_STA_ALIVE_CHK_STATE;
	was = ba_snap(c);
	rx_addba_rsp(peer, 0x90, 0, 1, 0);
	rx_addba_rsp(peer, 0, 37, 0, 0);
	CHECK(ba_same(c, &was), "life check without a request: an ADDBA response counted (state %#x, expiry %d)", c->state, c->expire_to);
	table_ok("ADDBA responses and the life check");
}

/*
 * A 20/40 coexistence report narrows the BSS for as long as its sender is
 * one of the BSS's stations: an AP counts it only from an associated
 * station, each kind once per station, in the station's own marks beside
 * the BSS's counts (40 MHz intolerant, the 20 MHz request, an intolerant
 * channel report), and takes each mark back when the station leaves
 * (bss_cap_update_on_sta_leave()), with the HT operation element refreshed
 * so that its way back to 40 MHz is taken. An entry that only authenticated
 * is freed without a leave: it reaches none of the counts. Each byte of the
 * frame the handler reads is inside the length it was given.
 */
#define COEX_COUNTS(m) (m).num_sta_40mhz_intolerant, (m).num_sta_20mhz_width_req, (m).num_sta_intolerant_ch_report
static void test_coexistence_report_of_associated_stations(void)
{
	struct sta_info *a, *c, *d;
	struct mlme_priv *m = &ad.mlmepriv;
	u8 r;

	world();
	memset(&act, 0, sizeof(act));

	/* no entry: nothing, and none is made */
	rx_coex(STA_D, COEX_INTOL, 0, 0);
	CHECK(m->num_sta_40mhz_intolerant == 0 && act.beacon == 0 && act.sta_update == 0 && rtw_get_stainfo(sp, STA_D) == NULL,
	      "no entry: a coexistence report counted (%d, beacon %d)", m->num_sta_40mhz_intolerant, act.beacon);

	/* an entry made by an authentication alone: none of the three */
	rx_auth(STA_C, 0, 1);
	c = rtw_get_stainfo(sp, STA_C);
	CHECK(c && ON_AUTH(c) && !rtw_ap_sta_associated(c), "authenticated station: no entry on the authentication list");
	if (!c)
		return;
	rx_coex(STA_C, COEX_INTOL, 0, 0);
	rx_coex(STA_C, COEX_20MHZ, 0, 0);
	rx_coex(STA_C, 0, 6, 0);
	CHECK(m->num_sta_40mhz_intolerant == 0 && m->num_sta_20mhz_width_req == 0 && m->num_sta_intolerant_ch_report == 0,
	      "authenticated, not associated: a coexistence report counted (%d %d %d)", COEX_COUNTS(*m));
	CHECK(!c->ht_40mhz_intolerant && !c->ht_20mhz_width_req && !c->ht_intolerant_ch_report && act.beacon == 0 && act.sta_update == 0,
	      "authenticated, not associated: a coexistence report marked the entry or the beacon (beacon %d, update %d)", act.beacon, act.sta_update);

	/* an associated station: each kind counted once, as its own mark */
	rx_auth(STA_D, 0, 1);
	rx_assoc(STA_D, 0);
	d = rtw_get_stainfo(sp, STA_D);
	CHECK(d && rtw_ap_sta_associated(d), "associated station: no associated entry");
	if (!d)
		return;
	rx_coex(STA_D, COEX_INTOL, 0, 0);
	CHECK(m->num_sta_40mhz_intolerant == 1 && d->ht_40mhz_intolerant == 1 && act.beacon == 1 && act.sta_update == 1,
	      "associated: a 40 MHz intolerant report not counted (%d, beacon %d)", m->num_sta_40mhz_intolerant, act.beacon);
	rx_coex(STA_D, COEX_INTOL, 0, 0);
	CHECK(m->num_sta_40mhz_intolerant == 1 && act.beacon == 1 && act.sta_update == 1,
	      "associated: a second 40 MHz intolerant report counted again (%d, beacon %d)", m->num_sta_40mhz_intolerant, act.beacon);
	/* the intolerant bit beside the request is taken alone, as before */
	rx_coex(STA_D, COEX_INTOL | COEX_20MHZ, 0, 0);
	CHECK(m->num_sta_20mhz_width_req == 0 && !d->ht_20mhz_width_req, "associated: the 20 MHz request taken beside the intolerant bit (%d)", m->num_sta_20mhz_width_req);
	rx_coex(STA_D, COEX_20MHZ, 0, 0);
	rx_coex(STA_D, COEX_20MHZ, 0, 0);
	CHECK(m->num_sta_20mhz_width_req == 1 && d->ht_20mhz_width_req == 1 && act.beacon == 2,
	      "associated: a 20 MHz request not counted once (%d, beacon %d)", m->num_sta_20mhz_width_req, act.beacon);
	rx_coex(STA_D, 0, 6, 0);
	rx_coex(STA_D, 0, 6, 0);
	CHECK(m->num_sta_intolerant_ch_report == 1 && d->ht_intolerant_ch_report == 1 && act.beacon == 3,
	      "associated: an intolerant channel report not counted once (%d, beacon %d)", m->num_sta_intolerant_ch_report, act.beacon);

	/* a second associated station: counted beside the first */
	rx_auth(STA_A, 0, 1);
	rx_assoc(STA_A, 0);
	a = rtw_get_stainfo(sp, STA_A);
	CHECK(a && rtw_ap_sta_associated(a), "second associated station: no associated entry");
	if (!a)
		return;
	rx_coex(STA_A, COEX_20MHZ, 0, 0);
	CHECK(m->num_sta_20mhz_width_req == 2 && a->ht_20mhz_width_req == 1, "second station: its 20 MHz request not counted (%d)", m->num_sta_20mhz_width_req);

	/*
	 * The leave of an associated station (ap_free_sta_locked(): the linked
	 * state goes, then this) gives each of its marks back once and refreshes
	 * the HT operation element, with the beacon sent.
	 */
	memset(&act, 0, sizeof(act));
	d->state &= ~_FW_LINKED;
	r = bss_cap_update_on_sta_leave(&ad, d);
	CHECK(m->num_sta_40mhz_intolerant == 0 && m->num_sta_20mhz_width_req == 1 && m->num_sta_intolerant_ch_report == 0,
	      "leave: the station's coexistence marks not given back (%d %d %d)", COEX_COUNTS(*m));
	CHECK(!d->ht_40mhz_intolerant && !d->ht_20mhz_width_req && !d->ht_intolerant_ch_report, "leave: the station's coexistence marks left on its entry");
	CHECK(act.htinfo == 1 && act.sent == 1 && r == _TRUE, "leave: the HT operation element not refreshed and sent (htinfo %d, sent %d, %u)", act.htinfo, act.sent, r);
	/* once: a second leave and a report of the station that left take nothing */
	r = bss_cap_update_on_sta_leave(&ad, d);
	rx_coex(STA_D, COEX_20MHZ, 6, 0);
	CHECK(m->num_sta_20mhz_width_req == 1 && m->num_sta_intolerant_ch_report == 0 && !d->ht_20mhz_width_req && act.htinfo == 1 && r == _FALSE,
	      "left: a second leave or a report given or taken again (%d %d %d, htinfo %d)", COEX_COUNTS(*m), act.htinfo);
	/*
	 * A frame told shorter than what the handler reads: nothing taken, and
	 * nothing read past the end of the frame (the buffer is its own size,
	 * so a read past it is a sanitizer report).
	 */
	rx_coex(STA_A, COEX_INTOL, 0, 20);
	rx_coex(STA_A, 0, 6, 20);
	CHECK(!a->ht_40mhz_intolerant && !a->ht_intolerant_ch_report && m->num_sta_40mhz_intolerant == 0 && m->num_sta_intolerant_ch_report == 0,
	      "a frame shorter than its header: taken (%d %d %d)", COEX_COUNTS(*m));
	rx_coex(STA_A, COEX_INTOL, 0, 24 + 4);
	CHECK(!a->ht_40mhz_intolerant && m->num_sta_40mhz_intolerant == 0, "a body without the information byte: taken (%d)", m->num_sta_40mhz_intolerant);
	rx_coex(STA_A, 0, 6, 24 + 8);
	CHECK(!a->ht_intolerant_ch_report && m->num_sta_intolerant_ch_report == 0, "a channel report without its channel: taken (%d)", m->num_sta_intolerant_ch_report);
	rx_coex(STA_A, COEX_INTOL, 0, 24 + 5);
	CHECK(a->ht_40mhz_intolerant && m->num_sta_40mhz_intolerant == 1, "a body that holds the information byte: not taken (%d)", m->num_sta_40mhz_intolerant);

	/* the last reporter leaves: none left */
	memset(&act, 0, sizeof(act));
	a->state &= ~_FW_LINKED;
	bss_cap_update_on_sta_leave(&ad, a);
	CHECK(m->num_sta_40mhz_intolerant == 0 && m->num_sta_20mhz_width_req == 0 && m->num_sta_intolerant_ch_report == 0 && act.htinfo == 1,
	      "the last reporter left: counts or refreshes wrong (%d %d %d, htinfo %d)", COEX_COUNTS(*m), act.htinfo);
	/* a station without a coexistence mark: no refresh for it */
	r = bss_cap_update_on_sta_leave(&ad, c);
	CHECK(act.htinfo == 1 && r == _FALSE, "leave without a coexistence mark: the HT operation element refreshed (%d)", act.htinfo);
	/* a leave that changed only the operation mode: both HT elements, not sent, as before */
	memset(&act, 0, sizeof(act));
	act.op_mode_changes = 1;
	r = bss_cap_update_on_sta_leave(&ad, c);
	CHECK(act.beacon == 2 && act.htinfo == 1 && act.sent == 0 && r == _FALSE,
	      "a leave that changed the operation mode: beacon %d, htinfo %d, sent %d, %d", act.beacon, act.htinfo, act.sent, r);
	act.op_mode_changes = 0;

	/* the one question of the narrowing and its way back: any of the four, and none */
	CHECK(!rtw_ap_ht40_blocked(m), "none left: 40 MHz still blocked");
	m->num_sta_40mhz_intolerant = 1;
	CHECK(rtw_ap_ht40_blocked(m), "a 40 MHz intolerant station: 40 MHz not blocked");
	m->num_sta_40mhz_intolerant = 0;
	m->num_sta_20mhz_width_req = 1;
	CHECK(rtw_ap_ht40_blocked(m), "a 20 MHz request: 40 MHz not blocked");
	m->num_sta_20mhz_width_req = 0;
	m->num_sta_intolerant_ch_report = 1;
	CHECK(rtw_ap_ht40_blocked(m), "an intolerant channel report: 40 MHz not blocked");
	m->num_sta_intolerant_ch_report = 0;
	ATOMIC_SET(&m->olbc, _TRUE);
	CHECK(rtw_ap_ht40_blocked(m), "an overlapping legacy BSS: 40 MHz not blocked");
	ATOMIC_SET(&m->olbc, _FALSE);
	CHECK(!rtw_ap_ht40_blocked(m), "none left again: 40 MHz still blocked");
	table_ok("coexistence report");
}

/*
 * A data frame to the AP on its way to the stack, through the module's own
 * functions in the order the receive walk has them: the sender's entry by
 * its association (sta2ap_data_frame(), from validate_recv_data_frame());
 * what the link's key says about the frame once it passed decryption
 * (rtw_rx_frame_trust()); the gate its MSDU passes with its Ethernet header
 * (rtw_rx_gate()). A frame that is refused at one does not reach the next.
 */
struct dlv {
	sint lookup;	/* of sta2ap_data_frame() */
	int trust;	/* of rtw_rx_frame_trust(); -1: not reached */
	int gate;	/* of rtw_rx_gate(); -1: not reached */
};

/* encrypt: the cipher the frame was protected with and passed decryption under, or _NO_PRIVACY_ */
static struct dlv deliver(const u8 *ta, u16 ethertype, u8 encrypt)
{
	u8 f[26] = { 0x08, 0x01 };
	u8 eth[14];
	union recv_frame rf;
	struct rx_pkt_attrib *a = &rf.u.hdr.attrib;
	struct dlv r = { _FAIL, -1, -1 };
	struct sta_info *sta = NULL;

	memcpy(f + 4, AP, ETH_ALEN);
	memcpy(f + 10, ta, ETH_ALEN);
	memcpy(f + 16, AP, ETH_ALEN);
	memset(&rf, 0, sizeof(rf));
	rf.u.hdr.rx_data = f;
	rf.u.hdr.len = sizeof(f);
	memcpy(a->ra, AP, ETH_ALEN);
	memcpy(a->ta, ta, ETH_ALEN);
	memcpy(a->src, ta, ETH_ALEN);
	memcpy(a->dst, AP, ETH_ALEN);
	memcpy(a->bssid, AP, ETH_ALEN);
	a->encrypt = encrypt;
	memset(&dropped, 0, sizeof(dropped));
	r.lookup = sta2ap_data_frame(&ad, &rf, &sta);
	if (r.lookup != _SUCCESS)
		return r;
	rf.u.hdr.psta = sta;
	r.trust = rtw_rx_frame_trust(&ad, &rf);
	memcpy(eth, AP, ETH_ALEN);
	memcpy(eth + 6, ta, ETH_ALEN);
	eth[12] = ethertype >> 8;
	eth[13] = ethertype & 0xff;
	r.gate = rtw_rx_gate(&ad, &rf, eth);
	return r;
}

#define T_EAPOL 0x888e
#define T_IP 0x0800
#define REFUSED_AS(r, why) ((r).lookup == _SUCCESS && (r).gate == _FAIL && dropped.n == 1 && dropped.reason == (why))
#define DELIVERED(r, how) ((r).lookup == _SUCCESS && (r).trust == (how) && (r).gate == _SUCCESS && dropped.n == 0)

/*
 * The key handshake runs before there is a key: on a BSS with key management
 * the unprotected EAPOL frame of an associated station is delivered (to the
 * 802.1X port, for the authenticator), although no key vouches for it, and
 * nothing else of that station is. The same frame from an entry that is not
 * associated ends where its sender is looked up. An open network and one
 * with WEP beside it, as they were.
 */
static void test_handshake_before_the_key(void)
{
	struct sta_info *c, *d;
	struct dlv r;
	int n;

	world();
	rx_auth(STA_C, 0, 1);
	rx_assoc(STA_C, 0);
	c = rtw_get_stainfo(sp, STA_C);
	CHECK(c && rtw_ap_sta_associated(c) && c->ieee8021x_blocked && c->dot118021XPrivacy == _NO_PRIVACY_,
	      "associated station before its key: not associated, its port open or a cipher in its entry");
	if (!c)
		return;

	/* the first handshake (and WPS, which is EAPOL too) */
	r = deliver(STA_C, T_EAPOL, _NO_PRIVACY_);
	CHECK(DELIVERED(r, RTW_RX_UNVOUCHED),
	      "associated, no key yet: the handshake's EAPOL frame not delivered (lookup %d, trust %d, gate %d)", r.lookup, r.trust, r.gate);
	/* nothing else: the port is closed */
	r = deliver(STA_C, T_IP, _NO_PRIVACY_);
	CHECK(r.trust == RTW_RX_UNVOUCHED && REFUSED_AS(r, RTW_RX_DROP_PORT),
	      "associated, no key yet: a data frame passed the closed port (trust %d, gate %d, reason %d)", r.trust, r.gate, dropped.reason);
	/* nor through an open port while the entry has no cipher: not protected, on a BSS with key management */
	c->ieee8021x_blocked = 0;
	r = deliver(STA_C, T_IP, _NO_PRIVACY_);
	CHECK(r.trust == RTW_RX_UNVOUCHED && REFUSED_AS(r, RTW_RX_DROP_PLAINTEXT),
	      "associated, no cipher in the entry: an unprotected data frame delivered (trust %d, gate %d, reason %d)", r.trust, r.gate, dropped.reason);

	/* the key set: what it protects is the station's, a later handshake (a rekey) included; what it does not is anyone's */
	c->dot118021XPrivacy = _AES_;
	r = deliver(STA_C, T_EAPOL, _AES_);
	CHECK(DELIVERED(r, RTW_RX_TRUSTED), "key set: a protected EAPOL frame not delivered (trust %d, gate %d)", r.trust, r.gate);
	r = deliver(STA_C, T_IP, _AES_);
	CHECK(DELIVERED(r, RTW_RX_TRUSTED), "key set: a protected data frame not delivered (trust %d, gate %d)", r.trust, r.gate);
	r = deliver(STA_C, T_IP, _NO_PRIVACY_);
	CHECK(r.trust == RTW_RX_UNVOUCHED && REFUSED_AS(r, RTW_RX_DROP_PLAINTEXT),
	      "key set: an unprotected data frame delivered (trust %d, gate %d, reason %d)", r.trust, r.gate, dropped.reason);

	/* the handshake's frame from an entry that is not associated: a class 3 frame, and neither the key nor the gate is asked */
	rx_auth(STA_D, 0, 1);
	d = rtw_get_stainfo(sp, STA_D);
	CHECK(d && ON_AUTH(d) && !rtw_ap_sta_associated(d), "authenticated station: no entry on the authentication list");
	n = asoc.deauth;
	r = deliver(STA_D, T_EAPOL, _NO_PRIVACY_);
	CHECK(r.lookup == RTW_RX_HANDLED && r.trust == -1 && r.gate == -1,
	      "authenticated, not associated: the handshake's EAPOL frame taken (lookup %d, trust %d, gate %d)", r.lookup, r.trust, r.gate);
	CHECK(asoc.deauth == n + 1 && asoc.deauth_reason == WLAN_REASON_CLASS3_FRAME_FROM_NONASSOC_STA && !memcmp(asoc.deauth_da, STA_D, ETH_ALEN),
	      "authenticated, not associated: the EAPOL frame not answered as a class 3 frame (%d, reason %u)", asoc.deauth - n, asoc.deauth_reason);
	/* and from an address without an entry */
	r = deliver(STA_B, T_EAPOL, _NO_PRIVACY_);
	CHECK(r.lookup == RTW_RX_HANDLED && r.gate == -1, "no entry: the handshake's EAPOL frame taken (lookup %d)", r.lookup);
	table_ok("handshake before the key");

	/* an open network: no key to tell a frame by, no port */
	world();
	ad.securitypriv.dot11AuthAlgrthm = dot11AuthAlgrthm_Open;
	ad.securitypriv.dot11PrivacyAlgrthm = _NO_PRIVACY_;
	rx_auth(STA_C, 0, 1);
	rx_assoc(STA_C, 0);
	c = rtw_get_stainfo(sp, STA_C);
	CHECK(c && rtw_ap_sta_associated(c) && !c->ieee8021x_blocked, "open network: no associated station with an open port");
	r = deliver(STA_C, T_IP, _NO_PRIVACY_);
	CHECK(DELIVERED(r, RTW_RX_TRUSTED), "open network: an associated station's data frame not delivered (lookup %d, trust %d, gate %d)", r.lookup, r.trust, r.gate);
	/* the port is a matter of key management: a flag left in the entry closes nothing here */
	c->ieee8021x_blocked = 1;
	r = deliver(STA_C, T_IP, _NO_PRIVACY_);
	CHECK(DELIVERED(r, RTW_RX_TRUSTED), "open network: a port flag kept a data frame back (trust %d, gate %d)", r.trust, r.gate);
	rx_auth(STA_D, 0, 1);
	r = deliver(STA_D, T_IP, _NO_PRIVACY_);
	CHECK(r.lookup == RTW_RX_HANDLED && r.gate == -1, "open network: a data frame of an entry that is not associated taken (lookup %d)", r.lookup);
	table_ok("open network");

	/* WEP with open system authentication: the interface's key is every station's, and there is no port */
	world();
	ad.securitypriv.dot11AuthAlgrthm = dot11AuthAlgrthm_Open;
	ad.securitypriv.dot11PrivacyAlgrthm = _WEP40_;
	rx_auth(STA_C, 0, 1);
	rx_assoc(STA_C, 0);
	c = rtw_get_stainfo(sp, STA_C);
	CHECK(c && rtw_ap_sta_associated(c) && !c->ieee8021x_blocked, "WEP: no associated station with an open port");
	r = deliver(STA_C, T_IP, _WEP40_);
	CHECK(DELIVERED(r, RTW_RX_TRUSTED), "WEP: an associated station's protected data frame not delivered (lookup %d, trust %d, gate %d)", r.lookup, r.trust, r.gate);
	r = deliver(STA_C, T_IP, _NO_PRIVACY_);
	CHECK(r.trust == RTW_RX_UNVOUCHED && REFUSED_AS(r, RTW_RX_DROP_PLAINTEXT),
	      "WEP: an unprotected data frame delivered (trust %d, gate %d, reason %d)", r.trust, r.gate, dropped.reason);
	table_ok("WEP");
}

/*
 * What an AP takes without DS bits. Its stations send to the DS: a frame to
 * a group address arrives with the AP's BSSID as its receiver, under the
 * sender's pairwise key, and the AP sends it on. A frame without DS bits to
 * a group address would be decrypted with the AP's own group key, which
 * every station of the BSS holds and which names no sender: whoever holds
 * it could send in the name of any associated station. An AP takes no such
 * frame, and none whose third address is not its own BSSID. What is left:
 * a frame to the AP's own address with the BSSID as the third address,
 * which is under the sender's pairwise key as a frame to the DS is.
 */
static void test_no_ds_bits_to_an_ap(void)
{
	static const u8 MCAST[ETH_ALEN] = { 0x01, 0x00, 0x5e, 0, 0, 0x01 };
	struct sta_info *c;
	struct rxd_res r;

	world();
	rx_auth(STA_C, 0, 1);
	rx_assoc(STA_C, 0);
	c = rtw_get_stainfo(sp, STA_C);
	CHECK(c && rtw_ap_sta_associated(c), "without DS bits: the station is not associated");
	if (!c)
		return;
	rxd_reset();

	/* to a group address, in an associated station's name: refused, whatever the third address */
	r = rx_data_to(BCAST, STA_C, BCAST, 0x08, 0, 0);
	CHECK(r.ret == _FAIL, "AP, without DS bits: a broadcast frame with a broadcast BSSID taken (%d)", r.ret);
	r = rx_data_to(MCAST, STA_C, MCAST, 0x08, 0, 0);
	CHECK(r.ret == _FAIL, "AP, without DS bits: a multicast frame with a group BSSID taken (%d)", r.ret);
	r = rx_data_to(MCAST, STA_C, BCAST, 0x88, 0, 0);
	CHECK(r.ret == _FAIL, "AP, without DS bits: a multicast QoS frame with a broadcast BSSID taken (%d)", r.ret);
	r = rx_data_to(BCAST, STA_C, AP, 0x08, 0, 0);
	CHECK(r.ret == _FAIL, "AP, without DS bits: a broadcast frame with the AP's BSSID taken (%d)", r.ret);
	r = rx_data_to(BCAST, STA_C, BCAST, 0x48, 0, 1);
	CHECK(r.ret == _FAIL && rxd.counted == 0 && rxd.pwrbit == 0,
	      "AP, without DS bits: a broadcast null frame counted as the station's (%d, %d)", r.ret, rxd.counted);

	/* to one address: only to the AP's own, and only with the AP's BSSID as the third address */
	r = rx_data_to(STA_A, STA_C, STA_A, 0x08, 0, 0);
	CHECK(r.ret == _FAIL, "AP, without DS bits: a frame to another address that names it as the BSSID taken (%d)", r.ret);
	r = rx_data_to(STA_A, STA_C, AP, 0x08, 0, 0);
	CHECK(r.ret == _FAIL, "AP, without DS bits: a frame to another address taken (%d)", r.ret);
	r = rx_data_to(AP, STA_C, STA_A, 0x08, 0, 0);
	CHECK(r.ret == _FAIL, "AP, without DS bits: a frame of another BSSID taken (%d)", r.ret);
	r = rx_data_to(AP, STA_C, BCAST, 0x08, 0, 0);
	CHECK(r.ret == _FAIL, "AP, without DS bits: a frame with a broadcast BSSID taken (%d)", r.ret);
	CHECK(asoc.deauth == 0, "AP, without DS bits: a refused frame answered (%d)", asoc.deauth);

	/* what an AP still takes: its own address, its own BSSID, an associated sender */
	r = rx_data_to(AP, STA_C, AP, 0x08, 0, 0);
	CHECK(r.ret == _SUCCESS && r.sta == c, "AP, without DS bits: a frame to the AP in its own BSS refused (%d)", r.ret);
	r = rx_data_to(AP, STA_C, AP, 0x48, 0, 0);
	CHECK(r.ret == RTW_RX_HANDLED && rxd.counted == 1, "AP, without DS bits: a null frame to the AP not counted (%d)", r.ret);

	/* to the DS nothing changed: a station's broadcast and multicast reach the AP, which sends them on */
	r = rx_data(STA_C, BCAST, 0x08, 1, 0);
	CHECK(r.ret == _SUCCESS && r.sta == c, "AP, to the DS: a station's broadcast refused (%d)", r.ret);
	r = rx_data(STA_C, MCAST, 0x88, 1, 0);
	CHECK(r.ret == _SUCCESS && r.sta == c, "AP, to the DS: a station's multicast refused (%d)", r.ret);
	table_ok("without DS bits to an AP");

	/* a station side takes its AP's group-addressed frame without DS bits as before */
	world();
	ad.mlmepriv.fw_state = WIFI_ASOC_STATE | WIFI_STATION_STATE;
	memcpy(ad.mlmepriv.bssid, STA_A, ETH_ALEN);
	c = rtw_alloc_stainfo(sp, STA_A);
	CHECK(c != NULL, "station side: the AP's entry");
	if (c) {
		c->state = _FW_LINKED;
		r = rx_data_to(BCAST, STA_A, STA_A, 0x08, 0, 0);
		CHECK(r.ret == _SUCCESS && r.sta == c, "station side: a broadcast frame of its AP without DS bits refused (%d)", r.ret);
	}

	/* an IBSS peer's broadcast, and its frame to this adapter: as before */
	world();
	ad.mlmepriv.fw_state = WIFI_ASOC_STATE | WIFI_ADHOC_STATE;
	memcpy(ad.mlmepriv.bssid, STA_B, ETH_ALEN);
	c = rtw_alloc_stainfo(sp, STA_A);
	CHECK(c != NULL, "IBSS: the peer's entry");
	if (c) {
		c->state = _FW_LINKED;
		r = rx_data_to(BCAST, STA_A, STA_B, 0x08, 0, 0);
		CHECK(r.ret == _SUCCESS && r.sta == c, "IBSS: a peer's broadcast refused (%d)", r.ret);
		r = rx_data_to(AP, STA_A, STA_B, 0x08, 0, 0);
		CHECK(r.ret == _SUCCESS && r.sta == c, "IBSS: a peer's frame to this adapter refused (%d)", r.ret);
	}
}

/* the gate alone, for an entry in hand: a link whose frames do not come through sta2ap_data_frame() */
static int gate_of(struct sta_info *sta, u16 ethertype, u8 encrypt)
{
	union recv_frame rf;
	u8 eth[14];

	memset(&rf, 0, sizeof(rf));
	memcpy(rf.u.hdr.attrib.ra, ad.mac_addr, ETH_ALEN);
	rf.u.hdr.attrib.encrypt = encrypt;
	rf.u.hdr.psta = sta;
	memcpy(eth, ad.mac_addr, ETH_ALEN);
	memcpy(eth + 6, sta->cmn.mac_addr, ETH_ALEN);
	eth[12] = ethertype >> 8;
	eth[13] = ethertype & 0xff;
	memset(&dropped, 0, sizeof(dropped));
	return rtw_rx_gate(&ad, &rf, eth);
}

/*
 * An AP that stops. The stop's first step (rtw_ap_close_all_ports(), the
 * module's own) closes the BSS; the security state is cleared after it and
 * the stations are flushed later still, and all the while the interface is
 * an AP and its entries are associated. From that first step the BSS takes
 * nothing: no data frame in a station's name, whatever the cleared settings
 * say about ports and keys; no (re)association, which would open the entry's
 * port again, for the frames the AP sends to it as well; no authentication,
 * which would make an entry on what now reads as an open network. What says
 * so is the AP's: an interface that has left AP state is not held back by it.
 */
static void test_ap_stop_takes_nothing(void)
{
	struct sta_info *c, *s;
	struct dlv r;
	int rsp, upd, added, auth, g;

	/* a BSS with key management, a station with its key and its port open */
	world();
	rx_auth(STA_C, 0, 1);
	rx_assoc(STA_C, 0);
	c = rtw_get_stainfo(sp, STA_C);
	CHECK(c && rtw_ap_sta_associated(c), "AP stop: no associated station to begin with");
	if (!c)
		return;
	c->ieee8021x_blocked = 0;
	c->dot118021XPrivacy = _AES_;
	r = deliver(STA_C, T_IP, _AES_);
	CHECK(DELIVERED(r, RTW_RX_TRUSTED), "running AP: a protected data frame not delivered (lookup %d, trust %d, gate %d)", r.lookup, r.trust, r.gate);

	/* the stop's first step; the security state still whole */
	rtw_ap_close_all_ports(&ad);
	CHECK(c->ieee8021x_blocked && shim_lock_errors == 0, "AP stop: the station's port not closed, or a lock left taken (%d)", shim_lock_errors);
	r = deliver(STA_C, T_IP, _AES_);
	CHECK(REFUSED_AS(r, RTW_RX_DROP_PORT), "AP stop, settings whole: a data frame delivered (gate %d, reason %d)", r.gate, dropped.reason);

	/* the clear: the settings as rtw_zero_keep() leaves them, the entry still associated */
	ad.securitypriv.dot11AuthAlgrthm = dot11AuthAlgrthm_Open;
	ad.securitypriv.dot11PrivacyAlgrthm = _NO_PRIVACY_;
	CHECK(rtw_ap_sta_associated(c), "AP stop: the entry is not associated any more");
	r = deliver(STA_C, T_IP, _NO_PRIVACY_);
	CHECK(REFUSED_AS(r, RTW_RX_DROP_PORT),
	      "AP stop, settings cleared: an unprotected data frame in an associated station's name delivered (gate %d, reason %d)", r.gate, dropped.reason);
	r = deliver(STA_C, T_IP, _AES_);
	CHECK(REFUSED_AS(r, RTW_RX_DROP_PORT), "AP stop, settings cleared: a protected data frame delivered (gate %d, reason %d)", r.gate, dropped.reason);
	/* EAPOL to the AP: as at any closed port (it goes to the authenticator and is never sent on) */
	r = deliver(STA_C, T_EAPOL, _NO_PRIVACY_);
	CHECK(r.lookup == _SUCCESS && r.gate == _SUCCESS && dropped.n == 0, "AP stop: an EAPOL frame to the AP held back (gate %d)", r.gate);
	/* the entry's own flag opened again opens nothing: what is closed is the BSS */
	c->ieee8021x_blocked = 0;
	r = deliver(STA_C, T_IP, _NO_PRIVACY_);
	CHECK(REFUSED_AS(r, RTW_RX_DROP_PORT),
	      "AP stop, settings cleared, the entry's port flag open: an unprotected data frame delivered (gate %d, reason %d)", r.gate, dropped.reason);
	c->ieee8021x_blocked = 1;

	/* a (re)association in the station's name: no answer, the entry not touched */
	rsp = asoc.rsp;
	upd = asoc.updated;
	added = asoc.added;
	rx_assoc(STA_C, 1);
	CHECK(asoc.rsp == rsp && asoc.updated == upd && asoc.added == added,
	      "AP stop: a reassociation request taken (answers %d, updates %d, events %d)", asoc.rsp - rsp, asoc.updated - upd, asoc.added - added);
	rx_assoc(STA_C, 0);
	CHECK(asoc.rsp == rsp && asoc.updated == upd && asoc.added == added,
	      "AP stop: an association request taken (answers %d, updates %d, events %d)", asoc.rsp - rsp, asoc.updated - upd, asoc.added - added);
	CHECK(c->ieee8021x_blocked, "AP stop: a request opened the station's port");

	/* an authentication: no entry, no answer */
	auth = out.auth;
	rx_auth(STA_D, 0, 1);
	CHECK(rtw_get_stainfo(sp, STA_D) == NULL && out.auth == auth,
	      "AP stop: an authentication taken (entry %d, answers %d)", rtw_get_stainfo(sp, STA_D) != NULL, out.auth - auth);
	table_ok("AP stop");

	/* an open BSS that stops: its stations' ports were never a matter, and it takes no data either */
	world();
	ad.securitypriv.dot11AuthAlgrthm = dot11AuthAlgrthm_Open;
	ad.securitypriv.dot11PrivacyAlgrthm = _NO_PRIVACY_;
	rx_auth(STA_C, 0, 1);
	rx_assoc(STA_C, 0);
	r = deliver(STA_C, T_IP, _NO_PRIVACY_);
	CHECK(DELIVERED(r, RTW_RX_TRUSTED), "running open AP: a data frame not delivered (lookup %d, trust %d, gate %d)", r.lookup, r.trust, r.gate);
	rtw_ap_close_all_ports(&ad);
	r = deliver(STA_C, T_IP, _NO_PRIVACY_);
	CHECK(REFUSED_AS(r, RTW_RX_DROP_PORT), "open AP that stops: a data frame delivered (gate %d, reason %d)", r.gate, dropped.reason);
	auth = out.auth;
	rx_auth(STA_D, 0, 1);
	CHECK(rtw_get_stainfo(sp, STA_D) == NULL && out.auth == auth, "open AP that stops: an authentication taken");
	table_ok("open AP stop");

	/*
	 * The stop's end: the interface is a station again, with whatever the
	 * stop left behind, and joins an open network. Its frames from the
	 * AP there pass as any station's do.
	 */
	world();
	rtw_ap_close_all_ports(&ad);
	ad.securitypriv.dot11AuthAlgrthm = dot11AuthAlgrthm_Open;
	ad.securitypriv.dot11PrivacyAlgrthm = _NO_PRIVACY_;
	ad.mlmeextpriv.mlmext_info.state = 0x02 | WIFI_FW_ASSOC_SUCCESS; /* _HW_STATE_STATION_ */
	ad.mlmepriv.fw_state = WIFI_ASOC_STATE | WIFI_STATION_STATE;
	s = rtw_alloc_stainfo(sp, STA_A);
	CHECK(s != NULL, "station after an AP stop: no entry for its AP");
	if (!s)
		return;
	s->state = _FW_LINKED;
	g = gate_of(s, T_IP, _NO_PRIVACY_);
	CHECK(g == _SUCCESS && dropped.n == 0, "station after an AP stop: a data frame of its open link held back (gate %d, reason %d)", g, dropped.reason);
}

/*
 * A request that was in the receive path when the stop began. It passed its
 * handler's test before the stop set the mark, so the rest of it runs beside
 * the stop's first step or behind it, on another CPU: the association's
 * update, which stores the entry's port by the settings
 * (rtw_ap_assoc_port_set(), the module's own). The stop waits for that
 * request before it clears anything, so the settings are still whole when
 * the port is stored, and on a BSS that is keyed without 802.1X (WEP) they
 * say "open": the port the stop has just closed would stand open when the
 * settings go, and the AP would send that station's frames without a cipher
 * until the flush. A caller outside the receive path (the station-add
 * command of the legacy hostapd interface) is not waited for at all and can
 * store behind the clear. An AP that stops opens no port, whoever asks.
 */
static void test_ap_stop_request_in_flight(void)
{
	struct sta_info *c;

	/* a running AP: the association opens the port where there is no 802.1X, and closes it where there is */
	world();
	ad.securitypriv.dot11AuthAlgrthm = dot11AuthAlgrthm_Auto;
	ad.securitypriv.dot11PrivacyAlgrthm = _WEP40_;
	rx_auth(STA_C, 0, 1);
	rx_assoc(STA_C, 0);
	c = rtw_get_stainfo(sp, STA_C);
	CHECK(c && rtw_ap_sta_associated(c), "request in flight: no associated station to begin with");
	if (!c)
		return;
	c->ieee8021x_blocked = 1;
	rtw_ap_assoc_port_set(&ad, c);
	CHECK(!c->ieee8021x_blocked, "running WEP AP: an association left the station's port closed");
	ad.securitypriv.dot11AuthAlgrthm = dot11AuthAlgrthm_8021X;
	rtw_ap_assoc_port_set(&ad, c);
	CHECK(c->ieee8021x_blocked, "running AP with 802.1X: an association opened the station's port");
	ad.securitypriv.dot11AuthAlgrthm = dot11AuthAlgrthm_Auto;
	rtw_ap_assoc_port_set(&ad, c);
	CHECK(!c->ieee8021x_blocked && shim_lock_errors == 0, "running WEP AP: the port not open again, or a lock left taken (%d)", shim_lock_errors);

	/* the stop's first step, then the rest of the request, the settings whole */
	rtw_ap_close_all_ports(&ad);
	CHECK(c->ieee8021x_blocked, "AP stop: the station's port not closed");
	rtw_ap_assoc_port_set(&ad, c);
	CHECK(c->ieee8021x_blocked, "AP stop, settings whole: a request in flight opened the station's port again");

	/* the clear; a store behind it */
	ad.securitypriv.dot11AuthAlgrthm = dot11AuthAlgrthm_Open;
	ad.securitypriv.dot11PrivacyAlgrthm = _NO_PRIVACY_;
	c->ieee8021x_blocked = 1;
	rtw_ap_assoc_port_set(&ad, c);
	CHECK(c->ieee8021x_blocked, "AP stop, settings cleared: an association's update opened the station's port");
	CHECK(shim_lock_errors == 0, "AP stop: a lock taken twice or let go untaken (%d)", shim_lock_errors);

	/* what says so is the AP's: behind the stop, in another state, the mark left set holds no store back */
	ad.mlmepriv.fw_state = WIFI_ASOC_STATE | WIFI_STATION_STATE;
	rtw_ap_assoc_port_set(&ad, c);
	CHECK(!c->ieee8021x_blocked, "after an AP stop, not an AP: the mark left set closed a port");

	/* an AP again: the start takes the mark back (start_ap_mode()), and the port follows the settings */
	ad.mlmepriv.fw_state = WIFI_ASOC_STATE | WIFI_AP_STATE;
	ad.mlmeextpriv.ap_stopping = 0;
	ad.securitypriv.dot11AuthAlgrthm = dot11AuthAlgrthm_Auto;
	ad.securitypriv.dot11PrivacyAlgrthm = _WEP40_;
	c->ieee8021x_blocked = 1;
	rtw_ap_assoc_port_set(&ad, c);
	CHECK(!c->ieee8021x_blocked, "AP started again: an association left the station's port closed");
	table_ok("request in flight");
}

/*
 * A key install that was under way when the stop began. A set-key call
 * comes from outside the receive path, so the stop does not wait for it,
 * and where the stop was asked for under another lock than the one the
 * call holds (the wireless-extensions set-mode beside an nl80211 key
 * install; an nl80211 stop beside the legacy hostapd interface's), the
 * install runs beside the stop's first step or behind it. A pairwise key
 * opens its station's port inside the hand-over, a group key the group
 * entry's, and either would stand open behind the stop's close: once the
 * settings are cleared, that station's frames, or the group-addressed ones,
 * leave without a cipher until the stop is through. The module's own two
 * functions: what a key install ends its hand-over with
 * (rtw_tx_key_handover_end()), and the open of the group entry's port
 * (rtw_ap_group_port_open()).
 */

/* a key install's hand-over as its caller runs it: both locks (rtw_tx_key_handover_begin()), the caller's store of the port, the end */
static void key_handover(struct sta_info *sta, int blocked)
{
	spin_lock_bh(&sp->sta_hash_lock);
	spin_lock(&sta->sta_xmitpriv.tx_key_lock);
	sta->ieee8021x_blocked = blocked;
	rtw_tx_key_handover_end(&ad, sta);
}

static void test_ap_stop_key_install_in_flight(void)
{
	struct sta_info *c, *g;

	world();
	ad.securitypriv.dot11AuthAlgrthm = dot11AuthAlgrthm_Auto;
	ad.securitypriv.dot11PrivacyAlgrthm = _WEP40_;
	rx_auth(STA_C, 0, 1);
	rx_assoc(STA_C, 0);
	c = rtw_get_stainfo(sp, STA_C);
	g = rtw_get_stainfo(sp, BCAST);
	CHECK(c && g && rtw_ap_sta_associated(c), "key install in flight: no associated station or no group entry to begin with");
	if (!c || !g)
		return;
	ad.securitypriv.dot11AuthAlgrthm = dot11AuthAlgrthm_8021X;
	ad.securitypriv.dot11PrivacyAlgrthm = _AES_;

	/* a running AP: the port is as the key install stored it, and a group key opens the group entry's */
	key_handover(c, 1);
	CHECK(c->ieee8021x_blocked, "running AP: the end of a hand-over opened a port its caller stored closed");
	key_handover(c, 0);
	CHECK(!c->ieee8021x_blocked, "running AP: a pairwise key install left the station's port closed");
	g->ieee8021x_blocked = 1;
	rtw_ap_group_port_open(&ad, g);
	CHECK(!g->ieee8021x_blocked, "running AP: a group key install left the group entry's port closed");
	CHECK(shim_lock_errors == 0, "running AP: a lock taken twice or let go untaken (%d)", shim_lock_errors);

	/* the stop's first step, then the rest of each install, the settings whole */
	rtw_ap_close_all_ports(&ad);
	CHECK(c->ieee8021x_blocked && g->ieee8021x_blocked, "AP stop: the station's port or the group entry's not closed");
	key_handover(c, 0);
	CHECK(c->ieee8021x_blocked, "AP stop, settings whole: a pairwise key install in flight opened the station's port again");
	rtw_ap_group_port_open(&ad, g);
	CHECK(g->ieee8021x_blocked, "AP stop, settings whole: a group key install in flight opened the group entry's port again");

	/* the clear; an install behind it */
	ad.securitypriv.dot11AuthAlgrthm = dot11AuthAlgrthm_Open;
	ad.securitypriv.dot11PrivacyAlgrthm = _NO_PRIVACY_;
	c->ieee8021x_blocked = 1;
	g->ieee8021x_blocked = 1;
	key_handover(c, 0);
	CHECK(c->ieee8021x_blocked, "AP stop, settings cleared: a pairwise key install opened the station's port");
	rtw_ap_group_port_open(&ad, g);
	CHECK(g->ieee8021x_blocked, "AP stop, settings cleared: a group key install opened the group entry's port");
	CHECK(shim_lock_errors == 0, "AP stop: a lock taken twice or let go untaken (%d)", shim_lock_errors);

	/* what says so is the AP's: behind the stop, in another state, the mark left set holds no store back */
	ad.mlmepriv.fw_state = WIFI_ASOC_STATE | WIFI_STATION_STATE;
	key_handover(c, 0);
	rtw_ap_group_port_open(&ad, g);
	CHECK(!c->ieee8021x_blocked && !g->ieee8021x_blocked, "after an AP stop, not an AP: the mark left set closed a port");

	/* an AP again: the start takes the mark back (start_ap_mode()) and opens the group entry's port (update_bmc_sta()) */
	ad.mlmepriv.fw_state = WIFI_ASOC_STATE | WIFI_AP_STATE;
	ad.mlmeextpriv.ap_stopping = 0;
	c->ieee8021x_blocked = 1;
	g->ieee8021x_blocked = 1;
	key_handover(c, 0);
	rtw_ap_group_port_open(&ad, g);
	CHECK(!c->ieee8021x_blocked && !g->ieee8021x_blocked, "AP started again: a key install or the start left a port closed");
	CHECK(shim_lock_errors == 0, "AP started again: a lock taken twice or let go untaken (%d)", shim_lock_errors);
	table_ok("key install in flight");
}

/* the free pool: how many entries a walk passes before it is back at its head; -1 if it is not back after more than the pool has */
static int pool_len(void)
{
	_list *head = &sp->free_sta_queue.queue, *p;
	int n = 0;

	for (p = head->next; p != head; p = p->next)
		if (++n > POOL)
			return -1;
	return n;
}

static const u8 STA_E[ETH_ALEN] = { 0x02, 0, 0, 0, 0, 0x15 };

/*
 * A delete event (rtw_stadel_event_callback()): queued when the association
 * ends, for the entry its address has then and the session that entry holds
 * (report_del_sta_event()); its turn comes later, and it frees the entry by
 * that session.
 */
static struct sta_info *ev_sta;
static u32 ev_session;

static void event_queued(struct sta_info *s)
{
	ev_sta = NULL;
	/* a driver that left no entry for the address fails here, not in a sanitizer abort further on */
	CHECK(s != NULL, "delete event: no entry for the address to queue it for");
	if (!s)
		return;
	rtw_list_delete(&s->asoc_list);
	sp->asoc_list_cnt--;
	ev_sta = rtw_get_stainfo_session(sp, s->cmn.mac_addr, &ev_session);
}

static void event_frees(void)
{
	rtw_free_stainfo_session(&ad, ev_sta, ev_session);
	shim_reap();
}

/* a frame out of sequence from the station of the authentication list: refused, its entry freed */
static void refused_frame_from_c(void)
{
	rx_auth(STA_C, 0, 2);
}

/*
 * The entry is free again, at the pool's tail behind the one entry the pool
 * keeps for the group's: a station comes and goes in that one, which puts it
 * behind, and the station that authenticates next is handed the entry.
 */
static void another_station_takes_the_entry(void)
{
	rx_auth(STA_D, 0, 1);
	rtw_free_stainfo(&ad, rtw_get_stainfo(sp, STA_D));
	shim_reap();
	rx_auth(STA_E, 0, 1);
}

static void c_is_refused_and_another_takes_its_entry(void)
{
	refused_frame_from_c();
	another_station_takes_the_entry();
}

static void c_is_freed_and_another_takes_its_entry(void)
{
	rtw_free_stainfo(&ad, rtw_get_stainfo(sp, STA_C));
	shim_reap();
	another_station_takes_the_entry();
}

/* every entry the pool hands out is a station's: the group's, two associated, one on the authentication list */
static struct sta_info *full_table(void)
{
	world();
	CHECK(associated(STA_A, 0, 0) && associated(STA_B, 0, 0), "full table: no entry");
	rx_auth(STA_C, 0, 1);
	CHECK(pool_len() == 1 && sp->asoc_sta_count == POOL - 1, "full table: %d free, %d counted", pool_len(), sp->asoc_sta_count);
	return rtw_get_stainfo(sp, STA_C);
}

/*
 * An entry is given back once. Two holders can come to free one entry: a
 * refused Authentication frame frees its sender's entry by the pointer of its
 * own lookup, while the delete event queued for that entry, or the expiry of
 * the authentication list, is between its look at the entry and its free.
 * The second free must do nothing: the table counts the entry out once, the
 * pool holds it once (linked in twice, its node points at itself and a walk
 * of the pool never comes back to the head). And when the pool handed the
 * entry to another station between the two, the late free is not that
 * station's: its entry stays.
 */
static void test_an_entry_is_given_back_once(void)
{
	struct sta_info *b, *c;

	/* the same pointer twice */
	world();
	b = associated(STA_B, 0, 0);
	rtw_free_stainfo(&ad, b);
	shim_reap();
	rtw_free_stainfo(&ad, b);
	shim_reap();
	CHECK(sp->asoc_sta_count == 1, "freed twice: %d entries counted, the group's is the one left", sp->asoc_sta_count);
	CHECK(pool_len() == POOL - 1, "freed twice: the pool walks %d entries, %d are free", pool_len(), POOL - 1);
	table_ok("an entry freed twice");

	/* the association ended and its event waits; a refused frame of the station frees the entry; the event's turn */
	world();
	b = associated(STA_B, 0, 0);
	event_queued(b);
	rx_auth(STA_B, 0, 2);
	CHECK(rtw_get_stainfo(sp, STA_B) == NULL && out.auth_status == _STATS_OUT_OF_AUTH_SEQ_, "refused frame: the entry is still there");
	event_frees();
	CHECK(sp->asoc_sta_count == 1, "event after the refusal: %d entries counted", sp->asoc_sta_count);
	CHECK(pool_len() == POOL - 1, "event after the refusal: the pool walks %d entries, %d are free", pool_len(), POOL - 1);
	table_ok("a delete event after a refused frame");

	/* the same, and another station has the entry by the event's turn */
	full_table();
	b = rtw_get_stainfo(sp, STA_B);
	event_queued(b);
	rx_auth(STA_B, 0, 2);
	another_station_takes_the_entry();
	CHECK(rtw_get_stainfo(sp, STA_E) == b, "event, entry taken: the pool did not hand the entry out");
	event_frees();
	CHECK(rtw_get_stainfo(sp, STA_E) == b && ON_AUTH(b), "event, entry taken: the event freed another station's entry");
	CHECK(sp->asoc_sta_count == POOL - 1 && pool_len() == 1,"event, entry taken: %d counted, %d free", sp->asoc_sta_count, pool_len());
	table_ok("a delete event for an entry another station holds");

	/* the expiry of the authentication list took the entry off the list; before its free, the refusal and the other station */
	c = full_table();
	expire_auth(ASSOC_TO - 1);
	CHECK(rtw_get_stainfo(sp, STA_C) == c && ON_AUTH(c), "expiry, entry taken: gone a period early");
	enter_hook_at = &sp->sta_hash_lock;
	enter_hook = c_is_refused_and_another_takes_its_entry;
	expire_auth(1);
	CHECK(rtw_get_stainfo(sp, STA_C) == NULL, "expiry, entry taken: the expired station is still there");
	CHECK(rtw_get_stainfo(sp, STA_E) == c && ON_AUTH(c), "expiry, entry taken: the expiry freed another station's entry");
	CHECK(sp->asoc_sta_count == POOL - 1 && pool_len() == 1,"expiry, entry taken: %d counted, %d free", sp->asoc_sta_count, pool_len());
	table_ok("an expiry for an entry another station holds");

	/* the refused frame is the late one: its sender's entry was freed after the frame's lookup, and another station has it */
	c = full_table();
	enter_hook_at = &sp->asoc_list_lock;
	enter_hook = c_is_freed_and_another_takes_its_entry;
	refused_frame_from_c();
	CHECK(rtw_get_stainfo(sp, STA_C) == NULL, "refusal, entry taken: the refused station is still there");
	CHECK(rtw_get_stainfo(sp, STA_E) == c && ON_AUTH(c), "refusal, entry taken: the refusal freed another station's entry");
	CHECK(sp->asoc_sta_count == POOL - 1 && pool_len() == 1,"refusal, entry taken: %d counted, %d free", sp->asoc_sta_count, pool_len());
	table_ok("a refusal for an entry another station holds");

	/*
	 * What a free by pointer still takes: an entry a walk of the table
	 * unhashed for it (rtw_free_all_stainfo()), and one that is hashed
	 * with its session ended for a moment (rtw_sta_pairwise_key_forget()).
	 */
	world();
	b = associated(STA_B, 0, 0);
	rtw_list_delete(&b->hash_list);
	rtw_free_stainfo(&ad, b);
	shim_reap();
	CHECK(sp->asoc_sta_count == 1 && pool_len() == POOL - 1, "unhashed by a walk: not freed (%d counted, %d free)", sp->asoc_sta_count, pool_len());
	b = associated(STA_B, 0, 0);
	b->session = rtw_sta_session_end(b->session);
	rtw_free_stainfo(&ad, b);
	shim_reap();
	CHECK(rtw_get_stainfo(sp, STA_B) == NULL && sp->asoc_sta_count == 1 && pool_len() == POOL - 1,
	      "hashed, session ended: not freed (%d counted, %d free)", sp->asoc_sta_count, pool_len());
	table_ok("the frees by pointer");

	/* by session: the association the holder recorded is ended, once; the next one in the entry is not */
	world();
	b = rtw_alloc_stainfo(sp, STA_B);
	ev_sta = rtw_get_stainfo_session(sp, STA_B, &ev_session);
	CHECK(ev_sta == b && rtw_free_stainfo_session(&ad, b, ev_session) && rtw_get_stainfo(sp, STA_B) == NULL,
	      "by session: the holder's own association was not ended");
	shim_reap();
	CHECK(!rtw_free_stainfo_session(&ad, b, ev_session) && sp->asoc_sta_count == 1 && pool_len() == POOL - 1,
	      "by session: ended twice (%d counted, %d free)", sp->asoc_sta_count, pool_len());
	CHECK(!rtw_free_stainfo_session(&ad, NULL, ev_session), "by session: no entry, and something was freed");
	table_ok("the frees by session");
}

/*
 * The end of B's association from another context (hostapd deletes the
 * station, its SA Query times out): the entry off the association list and
 * its delete event queued, in one hold of the list's lock.
 */
static void b_is_ended(void)
{
	_irqL irqL;

	_enter_critical_bh(&sp->asoc_list_lock, &irqL);
	event_queued(rtw_get_stainfo(sp, STA_B));
	_exit_critical_bh(&sp->asoc_list_lock, &irqL);
}

/*
 * An association request from a station that is associated begins a new
 * association in its entry, and the entry's session moves on. The end of the
 * association before, from another context, can fall anywhere around that
 * request, and its delete event ends the session the entry held when it left
 * the association list. In every order the entry ends freed, or on the
 * association list with the new session: never in the table on no list with
 * a session no event names, where nothing would end it until the AP stops.
 */
static void test_an_association_again_and_the_end_of_the_one_before(void)
{
	struct sta_info *b;
	u32 was;

	/* the end, then the request: the entry is back on the list, and the event of the association before leaves it */
	world();
	b = associated(STA_B, 0, 0);
	rtw_aid_alloc(&ad, b);
	was = b->session;
	enter_hook_at = &sp->asoc_list_lock;
	enter_hook = b_is_ended;
	rx_assoc(STA_B, 1);
	CHECK(asoc.rsp_status == _STATS_SUCCESSFUL_ && ON_ASOC(b) && rtw_sta_session_live(b->session) && b->session != was,
	      "end, then request: status %u, session %u after %u", asoc.rsp_status, b->session, was);
	event_frees();
	CHECK(rtw_get_stainfo(sp, STA_B) == b && ON_ASOC(b) && sp->asoc_sta_count == 2,
	      "end, then request: the event of the association before ended the new one");
	table_ok("the end of an association, then a request");

	/* the end between the request's step on the list and its restart: the event's session is still the entry's, and it frees */
	world();
	b = associated(STA_B, 0, 0);
	rtw_aid_alloc(&ad, b);
	was = b->session;
	assoc_hook = b_is_ended;
	rx_assoc(STA_B, 1);
	CHECK(!ON_ASOC(b) && b->session == was,
	      "end inside the request: the session of an entry on no list moved (%u after %u)", b->session, was);
	event_frees();
	CHECK(rtw_get_stainfo(sp, STA_B) == NULL && sp->asoc_sta_count == 1 && pool_len() == POOL - 1,
	      "end inside the request: the entry stays in the table on no list (%d counted, %d free)", sp->asoc_sta_count, pool_len());
	table_ok("the end of an association inside a request");

	/* the request, then the end: the event carries the new session and frees */
	world();
	b = associated(STA_B, 0, 0);
	rtw_aid_alloc(&ad, b);
	was = b->session;
	rx_assoc(STA_B, 1);
	CHECK(ON_ASOC(b) && rtw_sta_session_live(b->session) && b->session != was,
	      "request, then end: session %u after %u", b->session, was);
	b_is_ended();
	event_frees();
	CHECK(rtw_get_stainfo(sp, STA_B) == NULL && sp->asoc_sta_count == 1 && pool_len() == POOL - 1,
	      "request, then end: the entry is still there (%d counted, %d free)", sp->asoc_sta_count, pool_len());
	table_ok("a request, then the end of the association");
}

/*
 * The expiry of the authentication list reads the list in one hold of its
 * lock. It used to let the lock go around the free of each entry that
 * expired and to walk on from the node it had saved before: a frame handled
 * meanwhile (the receive path of another CPU) that took that node off the
 * list left it pointing at itself, and the walk never came back to the head.
 * The frame comes here at the first lock the free takes.
 */
static void b_is_refused(void)
{
	rx_auth(STA_B, 0, 2);
}

static void b_associates(void)
{
	rx_assoc(STA_B, 0);
}

/* A, B and C authenticated, on the list in that order; A in its last period */
static void three_on_the_list(struct sta_info **a, struct sta_info **b, struct sta_info **c)
{
	world();
	rx_auth(STA_A, 0, 1);
	rx_auth(STA_B, 0, 1);
	rx_auth(STA_C, 0, 1);
	*a = rtw_get_stainfo(sp, STA_A);
	*b = rtw_get_stainfo(sp, STA_B);
	*c = rtw_get_stainfo(sp, STA_C);
	CHECK(*a && *b && *c && sp->auth_list_cnt == 3 && sp->auth_list.next == &(*a)->auth_list
	      && (*a)->auth_list.next == &(*b)->auth_list && (*b)->auth_list.next == &(*c)->auth_list,
	      "expiry walk: the three stations are not on the list in order");
	if (*a)
		(*a)->expire_to = 1;
}

/* the clock of a walk that never ends, which names its case (below, with the removals) */
static const char *clocked;
static void clock_ran_out(int sig);

static void test_the_expiry_walks_in_one_hold(void)
{
	struct sta_info *a, *b, *c;

	/* a walk that never ends is a failed run, not a hung one: the clock names the case */
	clocked = "the expiry of a full list";
	signal(SIGALRM, clock_ran_out);
	alarm(20);

	/* A expires; while it is freed, a frame out of sequence from B, the next on the list, is refused */
	three_on_the_list(&a, &b, &c);
	enter_hook_at = &sp->sta_hash_lock;
	enter_hook = b_is_refused;
	expire_auth(1);
	CHECK(enter_hook == NULL && enter_hook_at == NULL, "expiry, the next refused: the frame did not come at the free");
	CHECK(rtw_get_stainfo(sp, STA_A) == NULL && rtw_get_stainfo(sp, STA_B) == NULL, "expiry, the next refused: A or B is still there");
	CHECK(rtw_get_stainfo(sp, STA_C) == c && ON_AUTH(c) && c->expire_to == ASSOC_TO - 1 && sp->auth_list_cnt == 1,
	      "expiry, the next refused: C at %u of %u periods, %u on the list", c->expire_to, ASSOC_TO, sp->auth_list_cnt);
	CHECK(sp->asoc_sta_count == 2 && pool_len() == POOL - 2, "expiry, the next refused: %d counted, %d free", sp->asoc_sta_count, pool_len());
	table_ok("an expiry, the next entry refused meanwhile");

	/* the same, and B associates meanwhile: off the list, it is not the walk's to count down or to free */
	three_on_the_list(&a, &b, &c);
	enter_hook_at = &sp->sta_hash_lock;
	enter_hook = b_associates;
	expire_auth(1);
	CHECK(enter_hook == NULL && enter_hook_at == NULL, "expiry, the next associates: the frame did not come at the free");
	CHECK(rtw_get_stainfo(sp, STA_A) == NULL, "expiry, the next associates: A is still there");
	CHECK(rtw_get_stainfo(sp, STA_B) == b && ON_ASOC(b) && !ON_AUTH(b) && rtw_sta_session_live(b->session) && b->expire_to == EXPIRE_TO,
	      "expiry, the next associates: B is not associated (%u periods)", b->expire_to);
	CHECK(rtw_get_stainfo(sp, STA_C) == c && ON_AUTH(c) && c->expire_to == ASSOC_TO - 1 && sp->auth_list_cnt == 1 && sp->asoc_list_cnt == 1,
	      "expiry, the next associates: C at %u of %u periods, %u on the list", c->expire_to, ASSOC_TO, sp->auth_list_cnt);
	table_ok("an expiry, the next entry associated meanwhile");

	/* every entry of a full table expires in one pass: each is freed, once */
	three_on_the_list(&a, &b, &c);
	CHECK(pool_len() == 1 && sp->asoc_sta_count == POOL - 1, "expiry of a full list: the table is not full");
	b->expire_to = c->expire_to = 1;
	expire_auth(1);
	CHECK(!rtw_get_stainfo(sp, STA_A) && !rtw_get_stainfo(sp, STA_B) && !rtw_get_stainfo(sp, STA_C),
	      "expiry of a full list: an entry is still there");
	CHECK(sp->auth_list_cnt == 0 && sp->asoc_sta_count == 1 && pool_len() == POOL - 1,
	      "expiry of a full list: %u on the list, %d counted, %d free", sp->auth_list_cnt, sp->asoc_sta_count, pool_len());
	table_ok("the expiry of a full list");

	alarm(0);
	signal(SIGALRM, SIG_DFL);
}

/*
 * Room in a full table. An Authentication frame from an address the table
 * does not hold takes an entry, and a table that handed out its last entry
 * refused every station that came after: entries that never associate, or
 * never get a key, held a real client out. Now an entry that holds no key
 * and has not completed gives way (include/rtw_sta_evict.h has the rule).
 */
static const u8 STA_F[ETH_ALEN] = { 0x02, 0, 0, 0, 0, 0x16 };

/*
 * How long an entry is left alone before it may give way, in the shim's
 * ticks (250 a second), written out here and not read from the module: a
 * station that only authenticated one period of the expiry, 2 s, since its
 * entry was handed out; an association without its key the periods the table
 * gives a station to authenticate and to associate, since it was accepted.
 * LATE is a time by which every entry a case handed out at about 100 is past
 * both.
 */
#define AUTH_FLOOR 500UL
#define NOKEY_FLOOR ((AUTH_TO + ASSOC_TO) * 500UL)
#define LATE NOKEY_FLOOR
/* how long a slot that gave way is kept for the station that made room: the time an authentication may take */
#define OWED (AUTH_TO * 500UL)

static enum rtw_sta_evict_tier tier_of(int own, int group, int on_auth, int on_asoc, int bss_keyed, int key)
{
	struct rtw_sta_evict_facts f = { own, group, on_auth, on_asoc, bss_keyed, key };

	return rtw_sta_evict_tier(&f);
}

/* the rule alone */
static void test_which_entry_gives_way(void)
{
	int i;

	CHECK(tier_of(0, 0, 1, 0, 1, 0) == RTW_STA_EVICT_AUTH && tier_of(0, 0, 1, 0, 0, 0) == RTW_STA_EVICT_AUTH,
	      "an entry on the authentication list is not the first to give way");
	CHECK(tier_of(0, 0, 0, 1, 1, 0) == RTW_STA_EVICT_NOKEY, "an association without its key, in a BSS with key management, is not the second");
	CHECK(tier_of(0, 0, 0, 1, 1, 1) == RTW_STA_EVICT_NEVER, "an association with its key gives way");
	CHECK(tier_of(0, 0, 0, 1, 0, 0) == RTW_STA_EVICT_NEVER, "an association of a BSS without key management gives way");
	CHECK(tier_of(0, 0, 1, 0, 1, 1) == RTW_STA_EVICT_NEVER && tier_of(0, 0, 1, 0, 0, 1) == RTW_STA_EVICT_NEVER,
	      "an entry with its key gives way from the authentication list");
	CHECK(tier_of(0, 0, 0, 0, 1, 0) == RTW_STA_EVICT_NEVER && tier_of(0, 0, 0, 0, 0, 0) == RTW_STA_EVICT_NEVER,
	      "an entry on no list gives way");
	CHECK(tier_of(0, 0, 1, 1, 0, 0) == RTW_STA_EVICT_NEVER && tier_of(0, 0, 1, 1, 1, 0) == RTW_STA_EVICT_NOKEY,
	      "an association that is on the authentication list too is read as not associated");
	CHECK(tier_of(1, 0, 1, 0, 1, 0) == RTW_STA_EVICT_NEVER && tier_of(1, 0, 0, 1, 1, 0) == RTW_STA_EVICT_NEVER,
	      "the AP's own entry gives way");
	CHECK(tier_of(0, 1, 1, 0, 1, 0) == RTW_STA_EVICT_NEVER && tier_of(0, 1, 0, 1, 1, 0) == RTW_STA_EVICT_NEVER,
	      "the entry of the group addresses gives way");

	/* whatever else is true of an entry */
	for (i = 0; i < 64; i++) {
		int own = i & 1, group = (i >> 1) & 1, on_auth = (i >> 2) & 1, on_asoc = (i >> 3) & 1, keyed = (i >> 4) & 1, key = (i >> 5) & 1;
		enum rtw_sta_evict_tier t = tier_of(own, group, on_auth, on_asoc, keyed, key);

		CHECK(!(own || group || key) || t == RTW_STA_EVICT_NEVER, "facts %#x: the AP's own entry, the group's or one with its key gives way", i);
		CHECK(t != RTW_STA_EVICT_AUTH || (on_auth && !on_asoc), "facts %#x: gives way as an entry of the authentication list", i);
		CHECK(t != RTW_STA_EVICT_NOKEY || (on_asoc && keyed), "facts %#x: gives way as an association without its key", i);
		CHECK(t != RTW_STA_EVICT_NEVER || own || group || key || (on_asoc && !keyed) || (!on_asoc && !on_auth),
		      "facts %#x: stays, with no key and not complete", i);
	}

	/* which of two goes first: the turn, then the greater age; the first met of two alike stays chosen */
	CHECK(!rtw_sta_evict_before(RTW_STA_EVICT_NEVER, 100, 0, 0, RTW_STA_EVICT_NEVER, 0)
	      && !rtw_sta_evict_before(RTW_STA_EVICT_NEVER, 100, 0, 0, RTW_STA_EVICT_NOKEY, 0)
	      && !rtw_sta_evict_before(RTW_STA_EVICT_NEVER, 100, 0, 0, RTW_STA_EVICT_AUTH, 0), "an entry that never gives way is chosen");
	CHECK(rtw_sta_evict_before(RTW_STA_EVICT_AUTH, 0, 0, 0, RTW_STA_EVICT_NEVER, 0)
	      && rtw_sta_evict_before(RTW_STA_EVICT_NOKEY, 0, 0, 0, RTW_STA_EVICT_NEVER, 0), "the first entry that may give way is not chosen");
	CHECK(rtw_sta_evict_before(RTW_STA_EVICT_AUTH, 1, 0, 0, RTW_STA_EVICT_NOKEY, 1000)
	      && !rtw_sta_evict_before(RTW_STA_EVICT_NOKEY, 1000, 0, 0, RTW_STA_EVICT_AUTH, 1),
	      "an older association goes before a younger entry of the authentication list");
	CHECK(rtw_sta_evict_before(RTW_STA_EVICT_AUTH, 5, 0, 0, RTW_STA_EVICT_AUTH, 4) && !rtw_sta_evict_before(RTW_STA_EVICT_AUTH, 4, 0, 0, RTW_STA_EVICT_AUTH, 5)
	      && rtw_sta_evict_before(RTW_STA_EVICT_NOKEY, 5, 0, 0, RTW_STA_EVICT_NOKEY, 4) && !rtw_sta_evict_before(RTW_STA_EVICT_NOKEY, 4, 0, 0, RTW_STA_EVICT_NOKEY, 5),
	      "of two alike the younger goes first");
	CHECK(!rtw_sta_evict_before(RTW_STA_EVICT_AUTH, 5, 0, 0, RTW_STA_EVICT_AUTH, 5) && !rtw_sta_evict_before(RTW_STA_EVICT_NOKEY, 5, 0, 0, RTW_STA_EVICT_NOKEY, 5),
	      "of two alike and of one age the later met is chosen");

	/*
	 * ... and none before its floor has elapsed: one tick short of it the
	 * entry is not chosen, with it elapsed the entry is, each turn by its
	 * own floor (7 for a station that only authenticated, 30 for an
	 * association without its key).
	 */
	CHECK(!rtw_sta_evict_before(RTW_STA_EVICT_AUTH, 6, 7, 30, RTW_STA_EVICT_NEVER, 0) && rtw_sta_evict_before(RTW_STA_EVICT_AUTH, 7, 7, 30, RTW_STA_EVICT_NEVER, 0)
	      && rtw_sta_evict_before(RTW_STA_EVICT_AUTH, 8, 7, 30, RTW_STA_EVICT_NEVER, 0), "the floor of a station that only authenticated is not at 7");
	CHECK(!rtw_sta_evict_before(RTW_STA_EVICT_NOKEY, 29, 7, 30, RTW_STA_EVICT_NEVER, 0) && rtw_sta_evict_before(RTW_STA_EVICT_NOKEY, 30, 7, 30, RTW_STA_EVICT_NEVER, 0)
	      && rtw_sta_evict_before(RTW_STA_EVICT_NOKEY, 31, 7, 30, RTW_STA_EVICT_NEVER, 0), "the floor of an association without its key is not at 30");
	/* the floor ahead of the turn: an entry short of it does not go before an association that is chosen, nor before one of its own turn */
	CHECK(!rtw_sta_evict_before(RTW_STA_EVICT_AUTH, 6, 7, 30, RTW_STA_EVICT_NOKEY, 1000) && !rtw_sta_evict_before(RTW_STA_EVICT_AUTH, 6, 7, 30, RTW_STA_EVICT_AUTH, 0),
	      "a station that authenticated a moment ago goes before an entry that is chosen");
	CHECK(!rtw_sta_evict_before(RTW_STA_EVICT_NOKEY, 29, 7, 30, RTW_STA_EVICT_NOKEY, 0) && rtw_sta_evict_before(RTW_STA_EVICT_NOKEY, 30, 7, 30, RTW_STA_EVICT_NOKEY, 29),
	      "an association accepted a moment ago goes before one that is chosen");
	/* no floor makes an entry that never gives way one that does */
	CHECK(!rtw_sta_evict_before(RTW_STA_EVICT_NEVER, 1000, 7, 30, RTW_STA_EVICT_NEVER, 0), "an entry that never gives way is chosen past the floors");

	/* the age is a difference on a clock that wraps */
	CHECK(rtw_sta_evict_age(10, 3) == 7 && rtw_sta_evict_age(3, 3) == 0, "age: %lu, %lu", rtw_sta_evict_age(10, 3), rtw_sta_evict_age(3, 3));
	CHECK(rtw_sta_evict_age(5, ULONG_MAX - 1) == 7, "age across the wrap of the clock: %lu", rtw_sta_evict_age(5, ULONG_MAX - 1));
}

/* a station that authenticated (open system), its entry handed out with the clock at t */
static struct sta_info *authed_at(const u8 *mac, unsigned long t)
{
	shim_now = t;
	rx_auth(mac, 0, 1);
	return rtw_get_stainfo(sp, mac);
}

/* a station as OnAssocReq() and the key install leave it, its entry handed out with the clock at t */
static struct sta_info *associated_at(const u8 *mac, int keyed, unsigned long t)
{
	shim_now = t;
	return associated(mac, 0, keyed);
}

/*
 * The first Authentication frame of a station the table does not hold, with
 * the clock at t. An entry that gave way to it comes back with its free's
 * second half, one grace period later in the command thread (rx_auth() runs
 * it after the frame): that frame has no answer (comes_new_once()), and the
 * station sends it again, which finds the entry back. An association that
 * gives way comes back after its delete event: until then no entry is back,
 * and the station's next frame is a case's own step.
 */
static unsigned int comes_new_once(const u8 *mac, unsigned long t)
{
	memset(&out, 0, sizeof(out));
	shim_now = t;
	return rx_auth(mac, 0, 1);
}

static unsigned int comes_new(const u8 *mac, unsigned long t)
{
	unsigned int r = comes_new_once(mac, t);

	if (!rtw_get_stainfo(sp, mac) && out.auth == 0 && pool_len() > 0)
		r = rx_auth(mac, 0, 1);
	return r;
}

/* what that frame got: an entry and the answer "successful"; or no entry and the answer "unable to handle"; or neither */
static int admitted(const u8 *mac)
{
	struct sta_info *s = rtw_get_stainfo(sp, mac);

	return s && ON_AUTH(s) && out.auth == 1 && out.auth_status == _STATS_SUCCESSFUL_ && !memcmp(out.auth_ra, mac, ETH_ALEN);
}

static int refused(const u8 *mac)
{
	return !rtw_get_stainfo(sp, mac) && out.auth == 1 && out.auth_status == _STATS_UNABLE_HANDLE_STA_ && !memcmp(out.auth_ra, mac, ETH_ALEN);
}

static int unanswered(const u8 *mac)
{
	return !rtw_get_stainfo(sp, mac) && out.auth == 0;
}

/*
 * The room cases' table: the group's entry is taken first, as the init
 * takes it (rtw_init_drv_sw()), and stays the table's; the pool keeps no
 * entry for it.
 */
static void world_with_group(void)
{
	world();
	CHECK(rtw_alloc_stainfo_entry(sp, BCAST, true) == sp->bcmc_entry && sp->bcmc_entry, "room: the group's entry");
}

/* no entry is free for a station */
static int full(void)
{
	return pool_len() == 0 && sp->asoc_sta_count == POOL;
}

/*
 * The command thread's turn: the delete event of the i-th association that
 * ended frees its entry, by the session it carries, and the free's second
 * half gives the slot back after it.
 */
static void left_event_runs(int i)
{
	rtw_free_stainfo_session(&ad, left.sta[i], left.session[i]);
	shim_reap();
}

/* an entry put on the authentication list by hand: no frame does that to the AP's own entry or the group's */
static void on_auth_list_by_hand(struct sta_info *s)
{
	rtw_list_insert_tail(&s->auth_list, &sp->auth_list);
	sp->auth_list_cnt++;
}

static void d_comes_new_late(void)
{
	comes_new(STA_D, LATE + 120);
}

/*
 * What happens to the entry that gives way between the hold of the list's
 * lock that chose it and its free: its station is refused a frame out of
 * sequence, which frees the entry, and another station is handed it. At the
 * first take of the table's lock after the entry left its list.
 */
static struct sta_info *chosen;

/* at the first lock after the list let the chosen entry go, another holder frees it, its second half not run yet */
static void the_chosen_entry_is_freed_first(void)
{
	if (ON_AUTH(chosen)) {
		enter_hook_at = &sp->sta_hash_lock;
		enter_hook = the_chosen_entry_is_freed_first;
		return;
	}
	rtw_free_stainfo(&ad, chosen);
}

static void the_chosen_entry_is_freed_and_taken(void)
{
	if (ON_AUTH(chosen)) {
		enter_hook_at = &sp->sta_hash_lock;
		enter_hook = the_chosen_entry_is_freed_and_taken;
		return;
	}
	rx_auth(STA_A, 0, 2);
	another_station_takes_the_entry();
}

static void test_room_in_a_full_table(void)
{
	struct sta_info *a, *b, *c, *d, *e, *own, *grp;
	unsigned int r;
	u32 sa, sb;

	/* an entry is free: nothing gives way, whatever the table holds */
	world_with_group();
	a = authed_at(STA_A, 101);
	b = associated_at(STA_B, 0, 102);
	sa = a->session;
	sb = b->session;
	CHECK(!full(), "room: the table is full");
	comes_new(STA_D, LATE + 110);
	CHECK(admitted(STA_D), "room: the station that comes new is not taken (answer %u)", out.auth_status);
	CHECK(rtw_get_stainfo(sp, STA_A) == a && ON_AUTH(a) && a->session == sa, "room: the station that authenticated gave way");
	CHECK(rtw_get_stainfo(sp, STA_B) == b && ON_ASOC(b) && b->session == sb && left.n == 0, "room: the association without a key gave way");
	table_ok("a station that comes new while an entry is free");

	/* every station has its key: refused, as before, and nothing of the table moves */
	world_with_group();
	a = associated_at(STA_A, 1, 101);
	b = associated_at(STA_B, 1, 102);
	c = associated_at(STA_C, 1, 103);
	CHECK(full(), "keyed: the table is not full");
	r = comes_new(STA_D, LATE + 110);
	CHECK(refused(STA_D) && r == _FAIL, "keyed: the station that comes new is not refused (%d answers, status %u)", out.auth, out.auth_status);
	CHECK(ON_ASOC(a) && ON_ASOC(b) && ON_ASOC(c) && sp->asoc_list_cnt == 3 && left.n == 0 && asoc.deauth == 0 && full(),
	      "keyed: a station with its key gave way (%d ended)", left.n);
	comes_new(STA_D, LATE + 111);
	CHECK(refused(STA_D) && left.n == 0, "keyed: the second frame of the station is not refused");
	table_ok("a station that comes new to a table of keyed stations");

	/* a BSS without key management: its associations are complete, and stay */
	world_with_group();
	ad.securitypriv.dot11AuthAlgrthm = dot11AuthAlgrthm_Open;
	ad.securitypriv.dot11PrivacyAlgrthm = _NO_PRIVACY_;
	a = associated_at(STA_A, 0, 101);
	b = associated_at(STA_B, 0, 102);
	c = associated_at(STA_C, 0, 103);
	comes_new(STA_D, LATE + 110);
	CHECK(refused(STA_D) && ON_ASOC(a) && ON_ASOC(b) && ON_ASOC(c) && left.n == 0, "open BSS: an associated station gave way (%d ended)", left.n);
	table_ok("a station that comes new to a full open BSS");
	/* ... and a station of it that only authenticated gives way as anywhere */
	world_with_group();
	ad.securitypriv.dot11AuthAlgrthm = dot11AuthAlgrthm_Open;
	ad.securitypriv.dot11PrivacyAlgrthm = _NO_PRIVACY_;
	a = associated_at(STA_A, 0, 101);
	b = authed_at(STA_B, 102);
	c = associated_at(STA_C, 0, 103);
	comes_new(STA_D, LATE + 110);
	CHECK(admitted(STA_D) && !rtw_get_stainfo(sp, STA_B) && ON_ASOC(a) && ON_ASOC(c) && left.n == 0,
	      "open BSS: the station that only authenticated did not give way (answer %u)", out.auth_status);
	table_ok("a station that comes new to an open BSS, one entry authenticating");

	/*
	 * Stations that authenticated and never went on: the oldest gives way
	 * at once, and the station that comes new is taken with this frame. It
	 * associates and gets its key, and stays when the next one comes.
	 */
	world_with_group();
	a = authed_at(STA_A, 101);
	b = authed_at(STA_B, 102);
	c = authed_at(STA_C, 103);
	CHECK(a && b && c && full(), "authenticated only: the table is not full");
	comes_new(STA_D, LATE + 110);
	d = rtw_get_stainfo(sp, STA_D);
	CHECK(admitted(STA_D), "authenticated only: the station that comes new is not taken (%d answers, status %u)", out.auth, out.auth_status);
	CHECK(!rtw_get_stainfo(sp, STA_A) && rtw_get_stainfo(sp, STA_B) == b && rtw_get_stainfo(sp, STA_C) == c && ON_AUTH(b) && ON_AUTH(c),
	      "authenticated only: not the oldest entry gave way");
	CHECK(sp->auth_list_cnt == 3 && left.n == 0 && asoc.deauth == 0 && full(), "authenticated only: %u on the list, %d associations ended",
	      sp->auth_list_cnt, left.n);
	table_ok("a station that comes new to a table of stations that only authenticated");
	rx_assoc(STA_D, 0);
	CHECK(d && ON_ASOC(d) && !ON_AUTH(d), "authenticated only: the station that was taken does not associate");
	if (d)
		d->bpairwise_key_installed = _TRUE;
	comes_new(STA_E, LATE + 120);
	CHECK(admitted(STA_E) && !rtw_get_stainfo(sp, STA_B) && rtw_get_stainfo(sp, STA_D) == d && ON_ASOC(d) && rtw_get_stainfo(sp, STA_C) == c,
	      "authenticated only: the next station is not taken in place of the oldest entry left");
	table_ok("the next station that comes new");

	/* a frame the oldest station repeats does not make its entry younger */
	world_with_group();
	a = authed_at(STA_A, 101);
	b = authed_at(STA_B, 102);
	c = authed_at(STA_C, 103);
	shim_now = 105;
	rx_auth(STA_A, 0, 1);
	comes_new(STA_D, LATE + 110);
	CHECK(admitted(STA_D) && !rtw_get_stainfo(sp, STA_A) && rtw_get_stainfo(sp, STA_B) == b && rtw_get_stainfo(sp, STA_C) == c,
	      "repeated frame: the station that repeated its frame did not give way");
	table_ok("a station that comes new after the oldest repeated its frame");
	/*
	 * An association request it repeats does not either: the time its entry
	 * was handed out stays. But the request begins a session of the entry
	 * and a handshake, and the turn of an association counts from when it
	 * was last accepted. So a station that never had its key and associates
	 * again, in an entry handed out long ago, is left the floor from there:
	 * an association accepted before it gives way first, then nobody does
	 * until that floor has elapsed.
	 */
	world_with_group();
	a = associated_at(STA_A, 0, 101);
	b = associated_at(STA_B, 0, 102);
	c = associated_at(STA_C, 1, 103);
	rtw_aid_alloc(&ad, a);
	sa = a->session;
	shim_now = LATE + 105;
	rx_assoc(STA_A, 1);
	CHECK(ON_ASOC(a) && a->session != sa, "repeated association: the request did not begin a session");
	CHECK(a->first_seen == 101 && a->asoc_seen == LATE + 105, "repeated association: the entry handed out at %lu, its association accepted at %lu",
	      a->first_seen, a->asoc_seen);
	comes_new(STA_D, LATE + 110);
	CHECK(unanswered(STA_D) && left.n == 1 && left.sta[0] == b && ON_ASOC(a) && ON_ASOC(c),
	      "repeated association: not the association accepted longest ago gave way (%d ended)", left.n);
	r = comes_new(STA_E, LATE + 111);
	CHECK(refused(STA_E) && r == _FAIL && ON_ASOC(a) && left.n == 1, "repeated association: the station that associated again gave way in its handshake (%d ended)", left.n);
	comes_new(STA_E, LATE + 105 + NOKEY_FLOOR - 1);
	CHECK(refused(STA_E) && ON_ASOC(a) && left.n == 1, "repeated association: the station gave way one tick before its floor");
	comes_new(STA_E, LATE + 105 + NOKEY_FLOOR);
	CHECK(unanswered(STA_E) && left.n == 2 && left.sta[1] == a, "repeated association: the station stays with its floor elapsed (%d ended)", left.n);
	table_ok("a station that comes new after the oldest associated again");
	/*
	 * ... and a station that had its key and associates again gives way to
	 * nobody. The daemon takes the old key away for the handshake that
	 * begins: on an AP that names the entry's cipher as none and leaves the
	 * mark of its key (rtw_cfg80211_ap_set_encryption()), which is what a
	 * full table reads.
	 */
	world_with_group();
	a = associated_at(STA_A, 1, 101);
	b = associated_at(STA_B, 0, 102);
	c = associated_at(STA_C, 0, 103);
	rtw_aid_alloc(&ad, a);
	shim_now = LATE + 105;
	rx_assoc(STA_A, 1);
	a->dot118021XPrivacy = _NO_PRIVACY_;
	CHECK(ON_ASOC(a) && a->bpairwise_key_installed == _TRUE, "keyed, associated again: the request took the mark of the key");
	comes_new(STA_D, LATE + 110);
	comes_new(STA_E, LATE + 111);
	CHECK(unanswered(STA_E) && left.n == 2 && left.sta[0] == b && left.sta[1] == c, "keyed, associated again: %d associations ended", left.n);
	r = comes_new(STA_F, LATE + 105 + NOKEY_FLOOR);
	CHECK(refused(STA_F) && r == _FAIL && ON_ASOC(a) && left.n == 2, "keyed, associated again: the station that had its key gave way (%d ended)", left.n);
	table_ok("a station that comes new after a keyed station associated again");

	/* the oldest by the time its entry was handed out, wherever it stands on the list */
	world_with_group();
	a = authed_at(STA_A, 101);
	b = authed_at(STA_B, 102);
	c = authed_at(STA_C, 103);
	a->first_seen = 103;
	c->first_seen = 101;
	comes_new(STA_D, LATE + 110);
	CHECK(admitted(STA_D) && !rtw_get_stainfo(sp, STA_C) && rtw_get_stainfo(sp, STA_A) == a && rtw_get_stainfo(sp, STA_B) == b,
	      "order of the list: not the oldest entry gave way");
	table_ok("a station that comes new, the oldest entry last on the list");
	/* ... and across the wrap of the clock */
	world_with_group();
	a = authed_at(STA_A, ULONG_MAX - 1);
	b = authed_at(STA_B, 2);
	c = authed_at(STA_C, 3);
	comes_new(STA_D, LATE + 10);
	CHECK(admitted(STA_D) && !rtw_get_stainfo(sp, STA_A) && rtw_get_stainfo(sp, STA_B) == b && rtw_get_stainfo(sp, STA_C) == c,
	      "wrap of the clock: not the oldest entry gave way");
	table_ok("a station that comes new after the clock wrapped");

	/* a station that only authenticated goes before an association without its key, however old that one is */
	world_with_group();
	a = associated_at(STA_A, 0, 101);
	b = authed_at(STA_B, 102);
	c = authed_at(STA_C, 103);
	comes_new(STA_D, LATE + 110);
	CHECK(admitted(STA_D) && !rtw_get_stainfo(sp, STA_B) && rtw_get_stainfo(sp, STA_A) == a && ON_ASOC(a) && rtw_get_stainfo(sp, STA_C) == c && left.n == 0,
	      "turn: the association went before the station that only authenticated (%d ended)", left.n);
	table_ok("a station that comes new, an association without its key older than the rest");

	/*
	 * Associations of a BSS with key management, none with its key: the
	 * oldest is ended through the driver's teardown, deauthentication
	 * sent, under the association list's lock and off the list by then.
	 * Its entry comes back with its delete event, so this frame gets no
	 * answer (a refusal would send the station away), and the frame the
	 * station sends next is taken.
	 */
	world_with_group();
	a = associated_at(STA_A, 0, 101);
	b = associated_at(STA_B, 0, 102);
	c = associated_at(STA_C, 0, 103);
	/* one of them named a pre-shared key in its request, the others no cipher: no key is no key */
	b->dot8021xalg = 1;
	r = comes_new(STA_D, LATE + 110);
	CHECK(unanswered(STA_D) && r == _FAIL, "no key: the frame is answered (%d answers, status %u)", out.auth, out.auth_status);
	CHECK(left.n == 1 && left.sta[0] == a, "no key: %d associations ended, the oldest is%s the one", left.n, left.sta[0] == a ? "" : " not");
	CHECK(left.active && left.enqueue && left.rx_end && left.reason == WLAN_REASON_DEAUTH_LEAVING,
	      "no key: the teardown sends %s deauthentication, %s, reason %u", left.active ? "a" : "no", left.enqueue ? "queued" : "at once", left.reason);
	CHECK(left.locked == 1 && !left.linked, "no key: the teardown ran %s the list's lock, the entry %s the list", left.locked ? "under" : "outside",
	      left.linked ? "on" : "off");
	CHECK(left.rx_ends == 1 && !left.rx_end_locked && left.updates == 1 && !left.update_locked && left.update_type == STA_INFO_UPDATE_ALL,
	      "no key: what follows the lock ran %d and %d times", left.rx_ends, left.updates);
	CHECK(rtw_get_stainfo(sp, STA_A) == a && !ON_ASOC(a) && sp->asoc_list_cnt == 2 && ON_ASOC(b) && ON_ASOC(c),
	      "no key: the entry left the table ahead of its delete event, or another association moved");
	table_ok("a station that comes new to a table of associations without a key");
	left_event_runs(0);
	CHECK(!rtw_get_stainfo(sp, STA_A) && !full(), "no key: the delete event did not free the entry");
	comes_new(STA_D, LATE + 111);
	d = rtw_get_stainfo(sp, STA_D);
	CHECK(admitted(STA_D) && left.n == 1, "no key: the station's next frame is not taken (%d answers, status %u)", out.auth, out.auth_status);
	rx_assoc(STA_D, 0);
	CHECK(d && ON_ASOC(d) && sp->asoc_list_cnt == 3, "no key: the station that was taken does not associate");
	table_ok("the next frame of that station");
	/* B, which named a pre-shared key, is the oldest now and gives way like the first */
	comes_new(STA_E, LATE + 120);
	CHECK(unanswered(STA_E) && left.n == 2 && left.sta[1] == b, "no key: the association that named a pre-shared key did not give way (%d ended)", left.n);
	table_ok("the station after it");

	/* an association in the middle of its handshake stays while an older one without a key is there, and one with its key always */
	world_with_group();
	a = associated_at(STA_A, 1, 101);
	c = associated_at(STA_C, 0, 103);
	b = associated_at(STA_B, 0, 102);
	comes_new(STA_D, LATE + 110);
	CHECK(unanswered(STA_D) && left.n == 1 && left.sta[0] == b, "handshake: not the oldest association without a key gave way (%d ended)", left.n);
	CHECK(ON_ASOC(a) && ON_ASOC(c) && !ON_ASOC(b), "handshake: the keyed station or the younger association left the list");
	table_ok("a station that comes new, one association keyed and two not");

	/* each frame that finds no entry ends one: a second station that comes before the delete event's turn ends the next */
	world_with_group();
	a = associated_at(STA_A, 0, 101);
	b = associated_at(STA_B, 0, 102);
	c = associated_at(STA_C, 1, 103);
	comes_new(STA_D, LATE + 110);
	comes_new(STA_E, LATE + 110);
	CHECK(unanswered(STA_E) && left.n == 2 && left.sta[0] == a && left.sta[1] == b, "two frames: %d associations ended", left.n);
	comes_new(STA_F, LATE + 110);
	CHECK(refused(STA_F) && left.n == 2 && ON_ASOC(c), "two frames: the third is not refused, with the keyed station alone on the list");
	left_event_runs(0);
	left_event_runs(1);
	CHECK(!rtw_get_stainfo(sp, STA_A) && !rtw_get_stainfo(sp, STA_B) && pool_len() == 2, "two frames: the delete events left %d entries free", pool_len());
	table_ok("two stations that come new before a delete event's turn");

	/* an entry with its key stays, on the authentication list too */
	world_with_group();
	a = authed_at(STA_A, 101);
	b = authed_at(STA_B, 102);
	c = authed_at(STA_C, 103);
	a->bpairwise_key_installed = _TRUE;
	comes_new(STA_D, LATE + 110);
	CHECK(admitted(STA_D) && rtw_get_stainfo(sp, STA_A) == a && !rtw_get_stainfo(sp, STA_B), "key: the entry with a key gave way");
	table_ok("a station that comes new, the oldest authenticating entry keyed");

	/* the AP's own entry and the group's stay, were they on a list */
	world_with_group();
	shim_now = 90;
	own = rtw_alloc_stainfo(sp, AP);
	on_auth_list_by_hand(own);
	a = authed_at(STA_A, 101);
	b = authed_at(STA_B, 102);
	CHECK(own && a && b && full(), "own entry: the table is not full");
	comes_new(STA_D, LATE + 110);
	CHECK(admitted(STA_D) && rtw_get_stainfo(sp, AP) == own && !rtw_get_stainfo(sp, STA_A) && rtw_get_stainfo(sp, STA_B) == b,
	      "own entry: the AP's own entry gave way");
	rtw_list_delete(&own->auth_list);
	sp->auth_list_cnt--;
	table_ok("a station that comes new, the AP's own entry the oldest on the list");
	world_with_group();
	grp = rtw_get_stainfo(sp, BCAST);
	on_auth_list_by_hand(grp);
	a = authed_at(STA_A, 101);
	b = authed_at(STA_B, 102);
	c = authed_at(STA_C, 103);
	comes_new(STA_D, LATE + 110);
	CHECK(admitted(STA_D) && rtw_get_stainfo(sp, BCAST) == grp && !rtw_get_stainfo(sp, STA_A), "group entry: the group's entry gave way");
	rtw_list_delete(&grp->auth_list);
	sp->auth_list_cnt--;
	table_ok("a station that comes new, the group's entry the oldest on the list");

	/*
	 * An entry that another holder is freeing (claimed, still on the list
	 * until that free takes it off) is no entry to choose: it comes back
	 * by itself, and choosing it would leave the station that comes new
	 * with nothing. The frame comes at the first lock that free takes
	 * after its claim.
	 */
	world_with_group();
	a = authed_at(STA_A, 101);
	b = authed_at(STA_B, 102);
	c = authed_at(STA_C, 103);
	enter_hook_at = &sp->asoc_list_lock;
	enter_hook = d_comes_new_late;
	rtw_free_stainfo(&ad, a);
	shim_reap();
	CHECK(enter_hook == NULL && enter_hook_at == NULL, "entry being freed: the frame did not come at the free");
	CHECK(admitted(STA_D) && !rtw_get_stainfo(sp, STA_B) && rtw_get_stainfo(sp, STA_C) == c,
	      "entry being freed: the station that comes new is not taken in place of the oldest live entry (%d answers, status %u)", out.auth, out.auth_status);
	CHECK(!rtw_get_stainfo(sp, STA_A) && sp->auth_list_cnt == 2 && sp->asoc_sta_count == POOL - 1 && pool_len() == 1,
	      "entry being freed: %u on the list, %d counted, %d free", sp->auth_list_cnt, sp->asoc_sta_count, pool_len());
	table_ok("a station that comes new while the oldest entry is being freed");
	/* ... and so is an association that is being freed: the next oldest ends in its place */
	world_with_group();
	a = associated_at(STA_A, 0, 101);
	b = associated_at(STA_B, 0, 102);
	c = associated_at(STA_C, 0, 103);
	enter_hook_at = &sp->asoc_list_lock;
	enter_hook = d_comes_new_late;
	rtw_free_stainfo(&ad, a);
	shim_reap();
	CHECK(enter_hook == NULL && enter_hook_at == NULL, "association being freed: the frame did not come at the free");
	CHECK(unanswered(STA_D) && left.n == 1 && left.sta[0] == b && !ON_ASOC(b) && ON_ASOC(c),
	      "association being freed: not the oldest live association ended (%d ended)", left.n);
	CHECK(!rtw_get_stainfo(sp, STA_A) && sp->asoc_list_cnt == 1 && pool_len() == 1,
	      "association being freed: %u on the list, %d free", sp->asoc_list_cnt, pool_len());
	table_ok("a station that comes new while the oldest association is being freed");

	/*
	 * The entry that gives way is freed by the session it held on the
	 * list, as the expiry frees one: between the list's lock and the free
	 * a refused frame of its station frees it first, and another station
	 * is handed the entry. That station's entry stays; no room came of it,
	 * so the station that came new is refused.
	 */
	world_with_group();
	a = authed_at(STA_A, 101);
	b = authed_at(STA_B, 102);
	c = authed_at(STA_C, 103);
	chosen = a;
	enter_hook_at = &sp->sta_hash_lock;
	enter_hook = the_chosen_entry_is_freed_and_taken;
	comes_new(STA_F, LATE + 110);
	CHECK(enter_hook == NULL && enter_hook_at == NULL, "entry taken: the frames did not come at the free");
	CHECK(rtw_get_stainfo(sp, STA_E) == a && ON_AUTH(a), "entry taken: the entry of the station that took it was freed");
	CHECK(!rtw_get_stainfo(sp, STA_A) && rtw_get_stainfo(sp, STA_B) == b && rtw_get_stainfo(sp, STA_C) == c && sp->auth_list_cnt == 3,
	      "entry taken: %u on the list", sp->auth_list_cnt);
	CHECK(!rtw_get_stainfo(sp, STA_F) && out.auth_status == _STATS_UNABLE_HANDLE_STA_ && !memcmp(out.auth_ra, STA_F, ETH_ALEN),
	      "entry taken: the station that came new is not refused (status %u)", out.auth_status);
	table_ok("a station that comes new, the entry that gives way freed and taken meanwhile");

	/*
	 * The entry that gives way is freed first by another holder, between
	 * the list's lock and the free by session: its slot comes back all the
	 * same, one grace period later, so the frame has no answer, as when the
	 * free is this one's, and the station's next frame takes the slot.
	 */
	world_with_group();
	a = authed_at(STA_A, 101);
	b = authed_at(STA_B, 102);
	c = authed_at(STA_C, 103);
	chosen = a;
	enter_hook_at = &sp->sta_hash_lock;
	enter_hook = the_chosen_entry_is_freed_first;
	reap_held = 1;
	comes_new_once(STA_F, LATE + 110);
	reap_held = 0;
	CHECK(enter_hook == NULL && enter_hook_at == NULL, "freed first: the free did not come at the lock");
	CHECK(unanswered(STA_F) && rtw_get_stainfo(sp, STA_B) == b && rtw_get_stainfo(sp, STA_C) == c,
	      "freed first: the station that came new is answered (%d answers, status %u), or another entry gave way", out.auth, out.auth_status);
	shim_reap();
	comes_new_once(STA_F, LATE + 111);
	CHECK(admitted(STA_F) && rtw_get_stainfo(sp, STA_F) == a, "freed first: the station's next frame does not take the slot that came back");
	table_ok("a station that comes new, the entry that gives way freed first by another holder");

	/*
	 * One sender makes room once: while the slot that gave way to it is on
	 * its way back, its next frames have no answer and make no more room,
	 * however many come; then its frame takes that slot.
	 */
	world_with_group();
	a = authed_at(STA_A, 101);
	b = authed_at(STA_B, 102);
	c = authed_at(STA_C, 103);
	CHECK(full(), "burst: the table is not full");
	reap_held = 1;
	comes_new_once(STA_D, LATE + 110);
	CHECK(unanswered(STA_D) && !rtw_get_stainfo(sp, STA_A), "burst: the oldest entry did not give way");
	comes_new_once(STA_D, LATE + 111);
	comes_new_once(STA_D, LATE + 112);
	comes_new_once(STA_D, LATE + 113);
	reap_held = 0;
	CHECK(unanswered(STA_D) && rtw_get_stainfo(sp, STA_B) == b && rtw_get_stainfo(sp, STA_C) == c
	      && sp->auth_list_cnt == 2, "burst: the sender's repeated frames made more room (%u left on the list)", sp->auth_list_cnt);
	shim_reap();
	comes_new_once(STA_D, LATE + 114);
	CHECK(admitted(STA_D) && rtw_get_stainfo(sp, STA_D) == a && rtw_get_stainfo(sp, STA_B) == b && rtw_get_stainfo(sp, STA_C) == c,
	      "burst: the sender does not take the slot that gave way to it, or another entry went");
	table_ok("one sender's frames while the slot that gave way to it is on its way back");

	/*
	 * The slot that gave way is kept for the station that made room: back
	 * in the pool, it is not another sender's until the time an
	 * authentication may take has passed (OWED), and that sender, with no
	 * entry that may give way (the others hold their keys), is refused. The
	 * station that made room takes it with its next frame.
	 */
	world_with_group();
	a = authed_at(STA_A, 101);
	b = associated_at(STA_B, 1, 102);
	c = associated_at(STA_C, 1, 103);
	comes_new_once(STA_D, LATE + 110);
	CHECK(unanswered(STA_D) && !rtw_get_stainfo(sp, STA_A) && pool_len() == 1, "kept: the slot did not give way and come back (%d free)", pool_len());
	comes_new_once(STA_F, LATE + 111);
	CHECK(refused(STA_F) && pool_len() == 1, "kept: another sender took the slot kept for the station that made room (%d answers, status %u)",
	      out.auth, out.auth_status);
	comes_new_once(STA_F, LATE + 110 + OWED - 1);
	CHECK(refused(STA_F) && pool_len() == 1, "kept: another sender took the kept slot one tick before its time ran out");
	comes_new_once(STA_D, LATE + 110 + OWED - 1);
	CHECK(admitted(STA_D) && rtw_get_stainfo(sp, STA_D) == a && pool_len() == 0, "kept: the station that made room does not take the slot kept for it");
	table_ok("a slot kept for the station that made room");
	/* ... and once the time an authentication may take has passed, the slot is anyone's */
	world_with_group();
	a = authed_at(STA_A, 101);
	b = associated_at(STA_B, 1, 102);
	c = associated_at(STA_C, 1, 103);
	comes_new_once(STA_D, LATE + 110);
	comes_new_once(STA_F, LATE + 110 + OWED);
	CHECK(admitted(STA_F) && rtw_get_stainfo(sp, STA_F) == a, "kept: the slot is still kept once its time has run out (%d answers, status %u)",
	      out.auth, out.auth_status);
	table_ok("a slot kept for the station that made room, its time run out");

	/*
	 * An association that gives way is kept the same way: while its delete
	 * event has not run it is still in the table, and the station's next
	 * frame makes no more room; once it is back, another sender is refused
	 * and the station that made room takes it.
	 */
	world_with_group();
	a = associated_at(STA_A, 0, 101);
	b = associated_at(STA_B, 1, 102);
	c = associated_at(STA_C, 1, 103);
	comes_new_once(STA_D, LATE + 110);
	CHECK(unanswered(STA_D) && left.n == 1 && left.sta[0] == a, "kept, association: the association did not give way (%d ended)", left.n);
	comes_new_once(STA_D, LATE + 111);
	CHECK(unanswered(STA_D) && left.n == 1, "kept, association: the station's next frame ahead of the delete event made more room or was answered (%d ended, %d answers, status %u)",
	      left.n, out.auth, out.auth_status);
	left_event_runs(0);
	CHECK(!rtw_get_stainfo(sp, STA_A) && pool_len() == 1, "kept, association: the delete event did not give the slot back");
	comes_new_once(STA_F, LATE + 112);
	CHECK(refused(STA_F) && pool_len() == 1, "kept, association: another sender took the slot kept for the station that made room");
	comes_new_once(STA_D, LATE + 113);
	CHECK(admitted(STA_D) && rtw_get_stainfo(sp, STA_D) == a && ON_ASOC(b) && ON_ASOC(c),
	      "kept, association: the station that made room does not take the slot kept for it");
	table_ok("a slot an association gave up, kept for the station that made room");

	/*
	 * No entry gives way before its floor has elapsed. A station that
	 * authenticated a moment ago is in the middle of joining: between its
	 * authentication and its association request no station that comes new
	 * takes its entry, whoever sends that frame. That one is refused, as a
	 * full table refused it before, and the station associates.
	 */
	world_with_group();
	a = associated_at(STA_A, 1, 101);
	b = associated_at(STA_B, 1, 102);
	c = authed_at(STA_C, 1000);
	CHECK(c && full() && c->first_seen == 1000 && c->asoc_seen == c->first_seen, "window: the entry handed out at %lu, its association counted from %lu",
	      c ? c->first_seen : 0, c ? c->asoc_seen : 0);
	r = comes_new(STA_D, 1001);
	CHECK(refused(STA_D) && r == _FAIL && rtw_get_stainfo(sp, STA_C) == c && ON_AUTH(c),
	      "window: the station that authenticated a moment ago gave way (%d answers, status %u)", out.auth, out.auth_status);
	comes_new(STA_E, 1000 + AUTH_FLOOR - 1);
	CHECK(refused(STA_E) && rtw_get_stainfo(sp, STA_C) == c && ON_AUTH(c), "window: the station gave way one tick before its floor");
	shim_now = 1000 + AUTH_FLOOR - 1;
	rx_assoc(STA_C, 0);
	CHECK(ON_ASOC(c) && !ON_AUTH(c) && left.n == 0, "window: the station does not associate");
	table_ok("a station that comes new between another's authentication and its association request");

	/* the floor at its edge: with it elapsed the entry gives way, to the tick */
	world_with_group();
	a = associated_at(STA_A, 1, 101);
	b = associated_at(STA_B, 1, 102);
	c = authed_at(STA_C, 1000);
	comes_new(STA_D, 1000 + AUTH_FLOOR - 1);
	CHECK(refused(STA_D) && rtw_get_stainfo(sp, STA_C) == c, "edge: the entry gave way one tick before its floor");
	comes_new(STA_D, 1000 + AUTH_FLOOR);
	CHECK(admitted(STA_D) && !rtw_get_stainfo(sp, STA_C), "edge: the entry stays with its floor elapsed (%d answers, status %u)", out.auth, out.auth_status);
	table_ok("a station that comes new as the floor of an entry elapses");
	world_with_group();
	a = associated_at(STA_A, 1, 101);
	b = associated_at(STA_B, 1, 102);
	c = authed_at(STA_C, 1000);
	comes_new(STA_D, 1000 + AUTH_FLOOR + 1);
	CHECK(admitted(STA_D) && !rtw_get_stainfo(sp, STA_C), "edge: the entry stays one tick past its floor");
	table_ok("a station that comes new one tick past the floor of an entry");

	/*
	 * The floor is time on the clock, not passes of the expiry: an entry
	 * handed out right before a pass is no older for it, and one whose
	 * floor elapsed with no pass in it gave way above.
	 */
	world_with_group();
	a = associated_at(STA_A, 1, 101);
	b = associated_at(STA_B, 1, 102);
	c = authed_at(STA_C, 1000);
	shim_now = 1001;
	expire_auth(1);
	CHECK(rtw_get_stainfo(sp, STA_C) == c && ON_AUTH(c), "pass: the first pass of the expiry freed the entry");
	comes_new(STA_D, 1002);
	CHECK(refused(STA_D) && rtw_get_stainfo(sp, STA_C) == c && ON_AUTH(c), "pass: an entry that a pass of the expiry saw gave way before its floor");
	comes_new(STA_D, 1000 + AUTH_FLOOR - 1);
	CHECK(refused(STA_D) && rtw_get_stainfo(sp, STA_C) == c, "pass: the entry gave way one tick before its floor");
	comes_new(STA_D, 1000 + AUTH_FLOOR);
	CHECK(admitted(STA_D) && !rtw_get_stainfo(sp, STA_C), "pass: the entry stays with its floor elapsed");
	table_ok("a station that comes new after a pass of the expiry");

	/*
	 * An association without its key is left the floor of its turn, from
	 * when it was accepted (not from when its entry was handed out, which
	 * is past that floor here): to the tick as well. The floor of a station
	 * that only authenticated is not its floor.
	 */
	world_with_group();
	a = associated_at(STA_A, 1, 101);
	b = associated_at(STA_B, 1, 102);
	c = authed_at(STA_C, 1000);
	shim_now = 1100;
	rx_assoc(STA_C, 0);
	CHECK(c && ON_ASOC(c) && c->first_seen == 1000 && c->asoc_seen == 1100, "no key, edge: the entry handed out at %lu, its association accepted at %lu",
	      c ? c->first_seen : 0, c ? c->asoc_seen : 0);
	comes_new(STA_D, 1100 + AUTH_FLOOR);
	CHECK(refused(STA_D) && ON_ASOC(c) && left.n == 0, "no key, edge: the association gave way at the floor of a station that only authenticated");
	r = comes_new(STA_D, 1100 + NOKEY_FLOOR - 1);
	CHECK(refused(STA_D) && r == _FAIL && ON_ASOC(c) && left.n == 0 && asoc.deauth == 0, "no key, edge: the association gave way one tick before its floor (%d ended)", left.n);
	comes_new(STA_D, 1100 + NOKEY_FLOOR);
	CHECK(unanswered(STA_D) && left.n == 1 && left.sta[0] == c, "no key, edge: the association stays with its floor elapsed (%d ended)", left.n);
	table_ok("a station that comes new as the floor of an association elapses");
	/* ... and an association the list holds before its acceptance was written counts from when its entry was handed out */
	world_with_group();
	a = associated_at(STA_A, 1, 101);
	b = associated_at(STA_B, 1, 102);
	c = associated_at(STA_C, 0, 1000);
	comes_new(STA_D, 1000 + NOKEY_FLOOR - 1);
	CHECK(refused(STA_D) && ON_ASOC(c) && left.n == 0, "no key, edge: an association not yet marked as accepted gave way before its floor");
	comes_new(STA_D, 1000 + NOKEY_FLOOR);
	CHECK(unanswered(STA_D) && left.n == 1 && left.sta[0] == c, "no key, edge: that association stays with its floor elapsed");
	table_ok("a station that comes new to an association not yet marked as accepted");

	/*
	 * Two stations that join a table held by entries past their floor, one
	 * after the other: each takes the oldest of those, at once, and neither
	 * takes the other's entry, at its authentication or in its handshake.
	 * Both complete; the station that comes after them finds no entry past
	 * its floor, and is refused.
	 */
	world_with_group();
	a = authed_at(STA_A, 101);
	b = authed_at(STA_B, 102);
	c = authed_at(STA_C, 103);
	comes_new(STA_D, LATE + 110);
	d = rtw_get_stainfo(sp, STA_D);
	CHECK(admitted(STA_D) && !rtw_get_stainfo(sp, STA_A), "two join: the first is not taken in place of the oldest entry");
	comes_new(STA_E, LATE + 111);
	e = rtw_get_stainfo(sp, STA_E);
	CHECK(admitted(STA_E) && !rtw_get_stainfo(sp, STA_B) && rtw_get_stainfo(sp, STA_D) == d && d && ON_AUTH(d),
	      "two join: the second is not taken in place of the oldest entry left (%d answers, status %u)", out.auth, out.auth_status);
	shim_now = LATE + 112;
	rx_assoc(STA_D, 0);
	shim_now = LATE + 113;
	rx_assoc(STA_E, 0);
	CHECK(d && e && ON_ASOC(d) && ON_ASOC(e), "two join: one of the two does not associate");
	/* a third comes while both are in their handshakes: the entry that is past its floor gives way, not theirs */
	comes_new(STA_F, LATE + 114);
	CHECK(admitted(STA_F) && !rtw_get_stainfo(sp, STA_C) && d && e && ON_ASOC(d) && ON_ASOC(e) && left.n == 0,
	      "two join: a station in its handshake gave way to the third (%d ended)", left.n);
	if (d && e)
		d->bpairwise_key_installed = e->bpairwise_key_installed = _TRUE;
	r = comes_new(STA_A, LATE + 115);
	CHECK(refused(STA_A) && r == _FAIL && d && e && ON_ASOC(d) && ON_ASOC(e) && rtw_get_stainfo(sp, STA_F) && left.n == 0,
	      "two join: the station that comes after them is not refused (%d answers, status %u)", out.auth, out.auth_status);
	table_ok("two stations that join a full table one after the other");
}

/*
 * The daemon ends a station by its address: the del_station operation of
 * cfg80211, which hostapd uses for a deauthentication or a disassociation it
 * decides on, for an operator's kick and for its timers. The handler looked
 * at what the entry held first. A station of a network with WPA, WPA2 or WPA3
 * whose pairwise key was not installed yet was left where it was, with a line
 * in the log, and the daemon was told the removal was done: the daemon could
 * not end a station in its handshake, and one that failed the handshake, or
 * never finished it, kept its association and its place in the table. Now
 * the address alone decides, and every removal takes the same teardown.
 */
static int daemon_removes(const u8 *mac)
{
	struct net_device ndev = { &ad };
	struct station_del_parameters p;

	memset(&p, 0, sizeof(p));
	p.mac = mac;
	memset(&left, 0, sizeof(left));
	memset(&flushed, 0, sizeof(flushed));
	return cfg80211_rtw_del_station(&wiphy_world, &ndev, &p);
}

/*
 * A removal under a clock. A walk that never leaves an entry would hang the
 * run, in the hold of the list's lock: the clock ends the run and says which
 * case it was.
 */
static const char *clocked;

static void clock_ran_out(int sig)
{
	static const char head[] = "ap-auth-test: no end within the clock: ";

	(void)sig;
	if (write(2, head, sizeof(head) - 1) < 0 || (clocked && write(2, clocked, strlen(clocked)) < 0) || write(2, "\n", 1) < 0)
		_exit(2);
	_exit(1);
}

static int daemon_removes_clocked(const u8 *mac, const char *what)
{
	int r;

	clocked = what;
	signal(SIGALRM, clock_ran_out);
	alarm(20);
	r = daemon_removes(mac);
	alarm(0);
	signal(SIGALRM, SIG_DFL);
	return r;
}

static void test_the_daemon_removes_a_station(void)
{
	struct sta_info *a, *b, *c, *d, *e;
	u32 sb;
	int r, free_before, counted;

	/*
	 * Three stations of a network with key management. A and C have their
	 * keys; B is in its handshake: associated, no pairwise key yet.
	 */
	world();
	a = associated(STA_A, 0, 1);
	b = associated(STA_B, 0, 0);
	c = associated(STA_C, 0, 1);
	a->dot8021xalg = b->dot8021xalg = c->dot8021xalg = 1;
	/* as update_sta_info_apmode() leaves it: the port of a station without its key is closed */
	b->ieee8021x_blocked = _TRUE;
	sb = b->session;
	r = daemon_removes(STA_B);
	CHECK(r == 0 && left.n == 1 && left.sta[0] == b && left.session[0] == sb,
	      "handshake: the removal of the station without its key ended %d associations (returned %d)", left.n, r);
	CHECK(left.active && left.enqueue && left.rx_end && left.reason == WLAN_REASON_PREV_AUTH_NOT_VALID,
	      "handshake: the teardown sends %s deauthentication, %s, reason %u", left.active ? "a" : "no", left.enqueue ? "queued" : "at once", left.reason);
	CHECK(left.locked == 1 && !left.linked, "handshake: the teardown ran %s the list's lock, the entry %s the list", left.locked ? "under" : "outside",
	      left.linked ? "on" : "off");
	CHECK(left.rx_ends == 1 && !left.rx_end_locked && left.updates == 1 && !left.update_locked && left.update_type == STA_INFO_UPDATE_ALL,
	      "handshake: what follows the lock ran %d and %d times", left.rx_ends, left.updates);
	CHECK(rtw_get_stainfo(sp, STA_B) == b && !ON_ASOC(b) && sp->asoc_list_cnt == 2 && ON_ASOC(a) && ON_ASOC(c),
	      "handshake: the station is still associated, or another association moved (%u on the list)", sp->asoc_list_cnt);
	CHECK(flushed.cam == 0 && flushed.sta == 0, "handshake: the removal of one station flushed the table");
	table_ok("the daemon's removal of a station in its handshake");
	/* the command thread's turn: the delete event frees the entry, by the session the teardown read */
	if (left.n == 1)
		left_event_runs(0);
	CHECK(!rtw_get_stainfo(sp, STA_B), "handshake: the entry is still in the table after its delete event");
	/* asked again, the table holds no entry of that address: nothing ends twice, and the daemon is told so */
	r = daemon_removes(STA_B);
	CHECK(r == -ENOENT && left.n == 0 && sp->asoc_list_cnt == 2 && ON_ASOC(a) && ON_ASOC(c),
	      "handshake: a second removal returned %d and ended %d associations, %u on the list", r, left.n, sp->asoc_list_cnt);
	table_ok("a second removal of that station");

	/* a station with its key is removed as before, by the same teardown */
	r = daemon_removes(STA_C);
	CHECK(r == 0 && left.n == 1 && left.sta[0] == c && left.active && left.enqueue && left.rx_end && left.reason == WLAN_REASON_PREV_AUTH_NOT_VALID,
	      "keyed: the removal ended %d associations (returned %d)", left.n, r);
	CHECK(left.locked == 1 && !left.linked && !ON_ASOC(c) && ON_ASOC(a), "keyed: the entry is %s the list at its teardown", left.linked ? "on" : "off");
	/*
	 * Asked again while that teardown is under way (the entry off the list
	 * and in the table, its delete event not run): the removal is being
	 * done. Nothing ends twice, and that is no error.
	 */
	r = daemon_removes(STA_C);
	CHECK(r == 0 && left.n == 0 && rtw_get_stainfo(sp, STA_C) == c && ON_ASOC(a) && sp->asoc_list_cnt == 1,
	      "keyed: a second removal ahead of the delete event returned %d and ended %d associations", r, left.n);

	/* a station that named no key management (an open network): no pairwise key either, and removed as before */
	world();
	a = associated(STA_A, 0, 0);
	b = associated(STA_B, 0, 0);
	r = daemon_removes(STA_A);
	CHECK(r == 0 && left.n == 1 && left.sta[0] == a && !ON_ASOC(a) && ON_ASOC(b) && sp->asoc_list_cnt == 1,
	      "open: the removal ended %d associations, %u on the list", left.n, sp->asoc_list_cnt);
	table_ok("the daemon's removal of a station of an open network");

	/*
	 * An entry on its way out: rtw_free_stainfo() unhashed it and ended its
	 * session, and it is on the association list until that free takes it
	 * off. The removal leaves it to the free. The walk has stepped to the
	 * next entry before it passes over this one; a walk that had not would
	 * never leave it, so the removal runs under a clock that ends the run.
	 */
	world();
	a = associated(STA_A, 0, 1);
	b = associated(STA_B, 0, 1);
	rtw_list_delete(&b->hash_list);
	b->session = rtw_sta_session_end(b->session);
	r = daemon_removes_clocked(STA_B, "an entry on its way out of the association list");
	CHECK(r == -ENOENT && left.n == 0 && ON_ASOC(b) && ON_ASOC(a) && sp->asoc_list_cnt == 2,
	      "on its way out: the removal returned %d and ended %d associations, %u on the list", r, left.n, sp->asoc_list_cnt);

	/*
	 * The same entry, and the station back in another one behind it on the
	 * list by then: that association is the one that ends, not the entry
	 * on its way out that the walk meets first.
	 */
	world();
	a = associated(STA_A, 0, 1);
	b = associated(STA_B, 0, 1);
	rtw_list_delete(&b->hash_list);
	b->session = rtw_sta_session_end(b->session);
	c = associated(STA_B, 0, 1);
	sb = c ? c->session : 0;
	r = daemon_removes_clocked(STA_B, "an entry on its way out of the association list, the station back");
	CHECK(r == 0 && c && c != b && left.n == 1 && left.sta[0] == c && left.session[0] == sb && ON_ASOC(b) && !ON_ASOC(c) && ON_ASOC(a),
	      "on its way out, the station back: the removal ended %d associations, the new entry is %s the list", left.n, c && ON_ASOC(c) ? "on" : "off");

	/*
	 * A station that authenticated and has not associated: its entry is on
	 * the authentication list alone. The removal takes the one named off
	 * that list and frees it, as the list's expiry would have: no
	 * association ends, and the entry is back in the pool.
	 */
	world();
	rx_auth(STA_B, 0, 1);
	rx_auth(STA_C, 0, 1);
	rx_auth(STA_D, 0, 1);
	b = rtw_get_stainfo(sp, STA_B);
	c = rtw_get_stainfo(sp, STA_C);
	d = rtw_get_stainfo(sp, STA_D);
	CHECK(b && c && d && ON_AUTH(b) && ON_AUTH(c) && ON_AUTH(d) && sp->auth_list_cnt == 3 && sp->auth_list.next == &b->auth_list,
	      "authenticated only: the three stations are not on the authentication list in order");
	free_before = pool_len();
	counted = sp->asoc_sta_count;
	r = daemon_removes(STA_C);
	/* the free's second half, in the command thread */
	shim_reap();
	CHECK(r == 0 && left.n == 0 && !rtw_get_stainfo(sp, STA_C) && !ON_AUTH(c) && sp->auth_list_cnt == 2 && ON_AUTH(b) && ON_AUTH(d),
	      "authenticated only: the removal returned %d, %u on the authentication list, the entry %s the table", r, sp->auth_list_cnt,
	      rtw_get_stainfo(sp, STA_C) ? "in" : "out of");
	CHECK(pool_len() == free_before + 1 && sp->asoc_sta_count == counted - 1 && c && !rtw_sta_session_live(c->session)
	      && sp->asoc_list_cnt == 0,
	      "authenticated only: %d entries free (%d before), %d counted (%d before)", pool_len(), free_before, sp->asoc_sta_count, counted);
	table_ok("the daemon's removal of a station that only authenticated");
	/* asked again: the table holds no entry of that address */
	r = daemon_removes(STA_C);
	CHECK(r == -ENOENT && left.n == 0 && sp->auth_list_cnt == 2 && pool_len() == free_before + 1,
	      "authenticated only, asked again: returned %d, %u on the authentication list", r, sp->auth_list_cnt);
	table_ok("a second removal of a station that only authenticated");

	/*
	 * An entry on its way out of the authentication list (unhashed, its
	 * session over, on the list until its free takes it off) is left to
	 * that free; the walk has stepped on before it passes over it. And
	 * when the station is back in another entry by then, behind that one
	 * on the list, the new entry is the one that goes.
	 */
	if (d) {
		rtw_list_delete(&d->hash_list);
		d->session = rtw_sta_session_end(d->session);
	}
	r = daemon_removes_clocked(STA_D, "an entry on its way out of the authentication list");
	CHECK(r == -ENOENT && ON_AUTH(d) && ON_AUTH(b) && sp->auth_list_cnt == 2 && pool_len() == free_before + 1,
	      "authenticated only, on its way out: returned %d, %u on the authentication list, %d entries free", r, sp->auth_list_cnt, pool_len());
	rx_auth(STA_D, 0, 1);
	e = rtw_get_stainfo(sp, STA_D);
	r = daemon_removes_clocked(STA_D, "an entry on its way out of the authentication list, the station back");
	CHECK(r == 0 && e && e != d && !rtw_get_stainfo(sp, STA_D) && ON_AUTH(d) && !ON_AUTH(e) && ON_AUTH(b) && sp->auth_list_cnt == 2,
	      "authenticated only, on its way out, the station back: returned %d, %u on the authentication list", r, sp->auth_list_cnt);

	/* what a removal leaves alone: an address the table does not hold (the daemon is told so), the group's (refused) */
	world();
	a = associated(STA_A, 0, 1);
	b = associated(STA_B, 0, 1);
	a->dot8021xalg = b->dot8021xalg = 1;
	rx_auth(STA_D, 0, 1);
	d = rtw_get_stainfo(sp, STA_D);
	r = daemon_removes(STA_C);
	CHECK(r == -ENOENT && left.n == 0 && ON_ASOC(a) && ON_ASOC(b) && sp->asoc_list_cnt == 2 && d && ON_AUTH(d) && sp->auth_list_cnt == 1,
	      "another address: returned %d, %d associations ended, %u on the authentication list", r, left.n, sp->auth_list_cnt);
	r = daemon_removes(BCAST);
	CHECK(r == -EINVAL && left.n == 0 && left.rx_ends == 0 && sp->asoc_list_cnt == 2, "group address: returned %d, %d associations ended", r, left.n);
	table_ok("removals that name no association");

	/* not an AP: refused */
	ad.mlmepriv.fw_state = 0;
	r = daemon_removes(STA_A);
	CHECK(r == -EINVAL && left.n == 0 && ON_ASOC(a), "not an AP: returned %d, %d associations ended", r, left.n);

	/*
	 * The role decides, not the link. A station interface and an IBSS one
	 * are refused when they are linked too, with an address and without
	 * one: the test used to name the link bit beside the two roles, and
	 * was true for any of the three.
	 */
	ad.mlmepriv.fw_state = WIFI_STATION_STATE | WIFI_ASOC_STATE;
	r = daemon_removes(STA_A);
	CHECK(r == -EINVAL && left.n == 0 && left.rx_ends == 0 && left.updates == 0 && ON_ASOC(a) && sp->asoc_list_cnt == 2,
	      "linked station: returned %d, %d associations ended, %u on the list", r, left.n, sp->asoc_list_cnt);
	r = daemon_removes(NULL);
	CHECK(r == -EINVAL && flushed.cam == 0 && flushed.sta == 0, "linked station, no address: returned %d, %d and %d flushes", r, flushed.cam,
	      flushed.sta);
	ad.mlmepriv.fw_state = WIFI_ADHOC_STATE | WIFI_ASOC_STATE;
	r = daemon_removes(STA_A);
	CHECK(r == -EINVAL && left.n == 0 && ON_ASOC(a), "linked IBSS: returned %d, %d associations ended", r, left.n);
	ad.mlmepriv.fw_state = WIFI_ADHOC_MASTER_STATE | WIFI_ASOC_STATE;
	r = daemon_removes(NULL);
	CHECK(r == -EINVAL && flushed.cam == 0 && flushed.sta == 0, "linked IBSS that started the network, no address: returned %d, %d flushes", r,
	      flushed.cam + flushed.sta);
	table_ok("removals asked of an interface that is no AP");

	/* an AP passes by its role alone, whether or not its BSS runs yet; so does a mesh, with the reason of a station that leaves */
	world();
	a = associated(STA_A, 0, 1);
	b = associated(STA_B, 0, 1);
	ad.mlmepriv.fw_state = WIFI_AP_STATE;
	r = daemon_removes(STA_B);
	CHECK(r == 0 && left.n == 1 && left.sta[0] == b && left.reason == WLAN_REASON_PREV_AUTH_NOT_VALID && !ON_ASOC(b) && ON_ASOC(a),
	      "AP, BSS not up: returned %d, %d associations ended", r, left.n);
	r = daemon_removes(STA_C);
	CHECK(r == -ENOENT && left.n == 0 && ON_ASOC(a), "AP, BSS not up, another address: returned %d, %d associations ended", r, left.n);
	ad.mlmepriv.fw_state = WIFI_MESH_STATE;
	r = daemon_removes(STA_A);
	CHECK(r == 0 && left.n == 1 && left.sta[0] == a && left.active && left.reason == WLAN_REASON_DEAUTH_LEAVING && !ON_ASOC(a) && sp->asoc_list_cnt == 0,
	      "mesh: returned %d, %d associations ended, reason %u", r, left.n, left.reason);
	/* a mesh keeps its answer for an address neither list holds: its peers are held in the peer link table too */
	r = daemon_removes(STA_C);
	CHECK(r == 0 && left.n == 0, "mesh, another address: returned %d, %d associations ended", r, left.n);
	table_ok("removals by the role alone");
	ad.mlmepriv.fw_state = WIFI_ASOC_STATE | WIFI_AP_STATE;

	/* no address: every station, by the flush of the key table and of the station table */
	r = daemon_removes(NULL);
	CHECK(r == 0 && flushed.cam == 1 && flushed.cam_flags == RTW_CMDF_WAIT_ACK && flushed.sta == 1 && flushed.enqueue && left.n == 0,
	      "no address: %d and %d flushes (returned %d)", flushed.cam, flushed.sta, r);
}

/*
 * The count of associated stations without HT: a leave gives back the
 * station's mark once, and never takes the count below zero, which the
 * operation mode would read as a non-HT station present for good.
 */
static void test_no_ht_count_give_back(void)
{
	struct mlme_priv *m = &ad.mlmepriv;
	struct sta_info *s;

	world();
	s = associated(STA_D, 0, 0);
	if (!s)
		return;
	memset(&act, 0, sizeof(act));
	s->no_ht_set = 1;		/* as the join of a non-HT station leaves it */
	m->num_sta_no_ht = 2;		/* and a second non-HT station's mark */
	bss_cap_update_on_sta_leave(&ad, s);
	CHECK(!s->no_ht_set && m->num_sta_no_ht == 1, "non-HT station left: mark %d, count %d", s->no_ht_set, m->num_sta_no_ht);
	bss_cap_update_on_sta_leave(&ad, s);
	CHECK(m->num_sta_no_ht == 1, "a second leave took the other station's mark (%d)", m->num_sta_no_ht);

	/* a mark the count no longer holds (as a reset of the count left it): the count stays at zero */
	s->no_ht_set = 1;
	m->num_sta_no_ht = 0;
	bss_cap_update_on_sta_leave(&ad, s);
	CHECK(!s->no_ht_set && m->num_sta_no_ht == 0, "a leave took the count below zero (%d)", m->num_sta_no_ht);
}

int main(void)
{
	test_ap_stop_request_in_flight();
	test_no_ht_count_give_back();
	test_ap_stop_key_install_in_flight();
	test_ap_stop_takes_nothing();
	test_no_ds_bits_to_an_ap();
	test_action_needs_an_association();
	test_addba_response_answers_a_request();
	test_addba_data_path_request();
	test_addba_request_one_answer_pending();
	test_addba_answer_away_from_the_channel();
	test_addba_own_request_away_from_the_channel();
	test_coexistence_report_of_associated_stations();
	test_handshake_before_the_key();
	test_port_at_authentication();
	test_data_needs_an_association();
	test_pmf_forged_seq2();
	test_pmf_seq1();
	test_pmf_alg_and_sae();
	test_pmf_unkeyed();
	test_open_station();
	test_shared_key();
	test_answer_names_the_exchange();
	test_frames_go_with_the_entry();
	test_confirm_for_a_station_that_left();
	test_ext_auth_status_ap();
	test_ext_auth_status_stale();
	test_ext_auth_status_sta();
	test_refused_assoc_request();
	test_new_station();
	test_free_unlinks();
	test_an_entry_is_given_back_once();
	test_the_expiry_walks_in_one_hold();
	test_which_entry_gives_way();
	test_room_in_a_full_table();
	test_the_daemon_removes_a_station();
	test_an_association_again_and_the_end_of_the_one_before();
	test_free_and_the_power_save_maps();
	test_sa_query_request();
	test_auth_away_from_the_channel();
	test_assoc_away_from_the_channel();
	test_class2_answer_limited();
	test_pmf_assoc_request();
	test_refused_assoc_keeps_state();
	test_unprotected_keyed_reassoc();
	world();
	printf("ap-auth-test: %lu checks, %lu failures\n", checks, failures);
	return failures ? 1 : 0;
}
