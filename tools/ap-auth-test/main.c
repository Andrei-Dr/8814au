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
#include "shim.h"
#include "rtw_rx_ie.h"

int shim_lock_errors;
struct shim_verdict shim_verdicts[16];
int shim_verdict_n;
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
/* whether a frame under WEP decrypts: only the answer to a challenge a case sends (rx_auth_answer()) */
static int wep_ok;
int rtw_wep_decrypt(_adapter *padapter, u8 *precvframe) { return wep_ok ? _SUCCESS : _FAIL; }
u8 rtw_access_ctrl(_adapter *adapter, const u8 *mac_addr) { return _TRUE; }
u16 rtw_ap_linking_test_force_auth_fail(void) { return 0; }
/* a challenge of its own for each attempt */
static u8 chg_byte = 0x5a;
void get_random_bytes(void *buf, int n) { memset(buf, chg_byte++, n); }
void rtw_rx_drop(void *recvpriv, int reason) { }
u8 rtw_is_pre_link_sta(struct sta_priv *stapriv, u8 *addr) { return _FALSE; }

#define POOL 5

static _adapter ad;
static struct sta_info pool[POOL];
static struct sta_priv *sp = &ad.stapriv;

static const u8 AP[ETH_ALEN] = { 0x02, 0, 0, 0, 0, 0xa1 };
static const u8 STA_A[ETH_ALEN] = { 0x02, 0, 0, 0, 0, 0x11 };
static const u8 STA_B[ETH_ALEN] = { 0x02, 0, 0, 0, 0, 0x12 };
static const u8 STA_C[ETH_ALEN] = { 0x02, 0, 0, 0, 0, 0x13 };
static const u8 STA_D[ETH_ALEN] = { 0x02, 0, 0, 0, 0, 0x14 };
static const u8 BCAST[ETH_ALEN] = { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff };

#define AUTH_TO 3
#define ASSOC_TO 5
#define EXPIRE_TO 60

/* an AP of a WPA2/WPA3 network, with its broadcast entry */
/* what OnAssocReq() sent and called; what the element parsers of rtw_ap.c answer */
static struct {
	int rsp, rsp_type, deauth, parsed, added, updated;
	unsigned short rsp_status;
	u16 sec_status;
	int sec_sets_mfp;
} asoc;

void issue_asocrsp(_adapter *padapter, unsigned short status, struct sta_info *pstat, int pkt_type)
{
	asoc.rsp++;
	asoc.rsp_status = status;
	asoc.rsp_type = pkt_type;
}
int issue_deauth(_adapter *padapter, unsigned char *da, unsigned short reason) { asoc.deauth++; return _SUCCESS; }
void report_add_sta_event(_adapter *padapter, unsigned char *MacAddr) { asoc.added++; }
void bss_cap_update_on_sta_join(_adapter *padapter, struct sta_info *psta) { }
void sta_info_update(_adapter *padapter, struct sta_info *psta) { asoc.updated++; }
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

/* the parsers write the request's elements into the entry, as rtw_ap.c's do */
void rtw_ap_parse_sta_capability(_adapter *adapter, struct sta_info *sta, u8 *cap)
{
	asoc.parsed++;
	sta->capability = RTW_GET_LE16(cap);
}
u16 rtw_ap_parse_sta_supported_rates(_adapter *adapter, struct sta_info *sta, u8 *tlv_ies, u16 tlv_ies_len)
{
	asoc.parsed++;
	return _STATS_SUCCESSFUL_;
}
u16 rtw_ap_parse_sta_security_ie(_adapter *adapter, struct sta_info *sta, struct rtw_ieee802_11_elems *elems)
{
	asoc.parsed++;
	sta->wpa_pairwise_cipher = 0;
	sta->wpa2_pairwise_cipher = 0;
	if (asoc.sec_sets_mfp)
		sta->flags |= WLAN_STA_MFP;
	return asoc.sec_status;
}
void rtw_ap_parse_sta_wmm_ie(_adapter *adapter, struct sta_info *sta, u8 *tlv_ies, u16 tlv_ies_len) { asoc.parsed++; }
void rtw_ap_parse_sta_ht_ie(_adapter *adapter, struct sta_info *sta, struct rtw_ieee802_11_elems *elems) { asoc.parsed++; }
void rtw_ap_parse_sta_vht_ie(_adapter *adapter, struct sta_info *sta, struct rtw_ieee802_11_elems *elems) { asoc.parsed++; }

u16 rtw_aid_alloc(_adapter *adapter, struct sta_info *sta)
{
	int i;

	for (i = 0; i < NUM_STA; i++)
		if (!sp->sta_aid[i]) {
			sp->sta_aid[i] = sta;
			sta->cmn.aid = i + 1;
			return 1;
		}
	return 0;
}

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
	sp->padapter = &ad;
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
	ad.securitypriv.dot11AuthAlgrthm = dot11AuthAlgrthm_8021X;
	ad.securitypriv.dot11PrivacyAlgrthm = _AES_;
	ad.mlmeextpriv.mlmext_info.state = WIFI_FW_AP_STATE;
	ad.mlmepriv.fw_state = WIFI_ASOC_STATE | WIFI_AP_STATE;
	shim_lock_errors = 0;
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
}

/* the expiry walk of the authentication list, run n times (expire_timeout_chk() runs it every 2 s) */
static void expire_auth(int n)
{
	while (n-- > 0)
		expire_auth_list(&ad);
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
		CHECK(live == 0, "round %d: %ld allocations held after the associated entry was freed", round, live);
	}
	table_ok("associations freed before their add event");
}

static const u8 *leaving_mac;
static struct sta_info *leaving_entry;

/* the station's entry is freed: a refused frame, the expiry of the authentication list */
static void station_leaves(void)
{
	rtw_free_stainfo(&ad, rtw_get_stainfo(sp, leaving_mac));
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
			CHECK(live == 0 && shim_verdict_n == 1, "round %d: the next exchange's Confirm not reported with its entry", round);
		}
	}
	table_ok("Confirms for stations that left");
	CHECK(shim_lock_errors == 0, "%d lock errors", shim_lock_errors);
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
	CHECK(sp->asoc_list_cnt == 0, "free: association count %d", sp->asoc_list_cnt);
	table_ok("free of an associated entry");
	CHECK(rtw_alloc_stainfo(sp, STA_C) && rtw_alloc_stainfo(sp, STA_D) && rtw_alloc_stainfo(sp, STA_A),
	      "free: the pool lost entries");
	table_ok("free of an associated entry, the pool handed out again");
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
	table_ok("SA Query requests");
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

	world();
	b = associated(STA_B, 0, 0);
	rtw_aid_alloc(&ad, b);
	asoc.sec_status = 40;
	rx_assoc(STA_B, 1);
	CHECK(rtw_get_stainfo(sp, STA_B) == b && b->state == (WIFI_FW_ASSOC_SUCCESS | _FW_LINKED) && ON_ASOC(b),
	      "associated station, refused request: state %x", b->state);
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

int main(void)
{
	test_pmf_forged_seq2();
	test_pmf_seq1();
	test_pmf_alg_and_sae();
	test_pmf_unkeyed();
	test_open_station();
	test_shared_key();
	test_answer_names_the_exchange();
	test_frames_go_with_the_entry();
	test_confirm_for_a_station_that_left();
	test_refused_assoc_request();
	test_new_station();
	test_free_unlinks();
	test_sa_query_request();
	test_pmf_assoc_request();
	test_refused_assoc_keeps_state();
	test_unprotected_keyed_reassoc();
	world();
	printf("ap-auth-test: %lu checks, %lu failures\n", checks, failures);
	return failures ? 1 : 0;
}
