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
	u8 sa_ra[ETH_ALEN];
	unsigned char sa_action;
} out;

void issue_auth(_adapter *padapter, struct sta_info *psta, unsigned short status)
{
	out.auth++;
	out.auth_sta = psta;
	memcpy(out.auth_ra, psta->cmn.mac_addr, ETH_ALEN);
	out.auth_status = status;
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
int rtw_wep_decrypt(_adapter *padapter, u8 *precvframe) { return _FAIL; }
u8 rtw_access_ctrl(_adapter *adapter, const u8 *mac_addr) { return _TRUE; }
u16 rtw_ap_linking_test_force_auth_fail(void) { return 0; }
void get_random_bytes(void *buf, int n) { memset(buf, 0x5a, n); }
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
static void world(void)
{
	int i;

	memset(&ad, 0, sizeof(ad));
	memset(pool, 0, sizeof(pool));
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
 * A station without management frame protection: a frame out of sequence is
 * refused and leaves the association alone (taking the entry off the list
 * and freeing it told neither hostapd nor the key table). The first frame of
 * an exchange starts it over, as it did.
 */
static void test_open_station(void)
{
	struct sta_info *b;
	struct snap before;

	world();
	b = associated(STA_B, 0, 0);
	before = snap(b);
	rx_auth(STA_B, 0, 2);
	CHECK(rtw_get_stainfo(sp, STA_B) == b && same(before, snap(b)), "station: association ended by a frame out of sequence");
	CHECK(out.auth == 1 && out.auth_status == _STATS_OUT_OF_AUTH_SEQ_ && out.auth_sta != b, "station: refusal");
	CHECK(out.sa_query_start == 0, "station without PMF: SA Query");
	table_ok("station, sequence 2");

	rx_auth(STA_B, 0, 1);
	CHECK(rtw_get_stainfo(sp, STA_B) == b && !ON_ASOC(b) && ON_AUTH(b) && sp->asoc_list_cnt == 0,
	      "station: sequence 1 did not start the exchange over");
	CHECK((b->state & WIFI_FW_AUTH_SUCCESS) && b->expire_to == ASSOC_TO && b->auth_seq == 0,
	      "station: sequence 1 state %x expire %d", b->state, b->expire_to);
	CHECK(out.auth == 2 && out.auth_status == _STATS_SUCCESSFUL_ && out.auth_sta == b, "station: sequence 1 answered");
	table_ok("station, sequence 1");
}

/*
 * A station that asked for PMF but has no pairwise key yet (its handshake
 * did not finish): nothing protects its association, so it is a station
 * like any other one. No SA Query; sequence 1 starts the exchange over.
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
	CHECK(rtw_get_stainfo(sp, STA_A) == a && !ON_ASOC(a) && ON_AUTH(a) && (a->state & WIFI_FW_AUTH_SUCCESS),
	      "unkeyed PMF station: sequence 1 did not start the exchange over");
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

int main(void)
{
	test_pmf_forged_seq2();
	test_pmf_seq1();
	test_pmf_alg_and_sae();
	test_pmf_unkeyed();
	test_open_station();
	test_refused_assoc_request();
	test_new_station();
	test_free_unlinks();
	test_sa_query_request();
	printf("ap-auth-test: %lu checks, %lu failures\n", checks, failures);
	return failures ? 1 : 0;
}
